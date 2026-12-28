#include "pack_stream.hpp"

#include "../internal.hpp"
#include "../webgpu/gpu.hpp"
#include "common.hpp"

#include <absl/container/flat_hash_map.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <mutex>
#include <thread>

#ifdef _WIN32
extern "C" __declspec(dllimport) void* __stdcall GetCurrentThread();
extern "C" __declspec(dllimport) int __stdcall SetThreadPriority(void*, int);
#else
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace aurora::gfx::pack_stream {
namespace {
Module Log("aurora::texture");
using webgpu::g_device;
using webgpu::g_instance;
using webgpu::g_queue;

constexpr uint64_t kSlotBytes = 8u << 20;          // staging of one submit; two in flight at most
constexpr uint64_t kDecodedLimit = 96u << 20;      // decoded images waiting for the GPU
constexpr uint64_t kInUseFrames = 120;             // drawn within ~2 s: never evicted
constexpr uint64_t kRecentFrames = 600;            // drawn or loaded within ~10 s: the stage's working set
constexpr uint64_t kRetryFrames = 300;             // after the GPU had no memory: next try, and the budget grows

struct Item {
  State state = State::Loading;
  bool drawn = false;    // requested by a draw: frame() reports it
  bool started = false;  // a worker has it
  uint8_t halved = 0;    // times `handle` was halved: the whole image takes its place when there is room
  uint8_t tries = 0;     // times in a row the GPU had no memory for it: after the third, each wait doubles
  uint64_t retry = 0;    // frame of the next try (0: none pending)
  FilePtr file;
  TextureHandle handle;
  uint64_t bytes = 0;
};

struct Upload {
  uint64_t id = 0;
  ConvertedTexture image;
  uint8_t halved = 0;
  TextureHandle handle;
  uint32_t mip = 0, row = 0;  // next block row to copy
  uint64_t offset = 0;        // of `mip` in the image
};

LoadFn s_load = nullptr;
std::mutex s_mutex;
std::condition_variable s_workCv, s_uploadCv;
absl::flat_hash_map<uint64_t, Item> s_items;
// The files behind the textures the game has loaded: how many of those it still holds. At 0 the file was of the
// stage or menu before and leaves. (Files drawn without having been loaded through a dictionary are not here.)
struct Use {
  uint32_t held = 0;
  uint64_t left = 0;  // frame the last one was destroyed
};
absl::flat_hash_map<uint64_t, Use> s_use;
std::vector<TextureHandle> s_replaced;  // halved images whose full one has arrived
std::deque<uint64_t> s_drawn, s_ahead;  // to load: wanted by a draw / loaded by the game
std::deque<Upload> s_decoded;
uint64_t s_decodedBytes = 0;
uint64_t s_residentBytes = 0;
uint64_t s_recentBytes = 0;  // working set at the last check, with what was loaded and left since
uint64_t s_budget = 0, s_fullBudget = 0;  // now / before the GPU ever ran out of memory
uint64_t s_budgetGrows = 0;  // frame of its next step back up
uint64_t s_seq = 0;
bool s_pressure = false;  // the working set alone fills the budget: new images at half size
bool s_stop = false;
std::vector<uint64_t> s_finished;
std::vector<std::thread> s_threads;
// One log line per burst of loads.
struct Burst {
  std::chrono::steady_clock::time_point start;
  uint32_t files = 0, drawn = 0, halved = 0;
  uint64_t bytes = 0;
};
Burst s_burst;
uint32_t s_busy = 0;  // images between the queue and the GPU

void lower_priority() {
#ifdef _WIN32
  SetThreadPriority(GetCurrentThread(), -1 /* THREAD_PRIORITY_BELOW_NORMAL */);
#else
  setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), 5);  // per thread on Linux
#endif
}

uint64_t video_memory_budget() {
  constexpr uint64_t MB = 1u << 20;
  if (const char* e = std::getenv("SH_PACK_VRAM_MB"); e != nullptr && std::atoi(e) > 0)
    return uint64_t(std::atoi(e)) * MB;
  const uint64_t memory = webgpu::g_deviceMemoryBytes;
  if (memory == 0)
    return 1536 * MB;
  // The rest is for the game's own buffers, the desktop and other programs.
  const uint64_t share = webgpu::g_deviceMemoryShared ? std::min(memory / 4, 2048 * MB)
                                                      : std::min(memory / 100 * 45, 4096 * MB);
  return std::max(share, 384 * MB);
}

// Half size: the next level when the image has one, a 2x2 average of 32-bit colour otherwise. Other
// images (BC without mips) stay as they are.
bool halve(ConvertedTexture& image) {
  if (image.width < 128 || image.height < 128 || image.width % 8 != 0 || image.height % 8 != 0 ||
      !is_block_aligned(image.format, image.width / 2, image.height / 2))
    return false;
  const uint64_t top = calc_texture_size(image.format, image.width, image.height, 1);
  if (image.mips > 1) {
    ByteBuffer rest{image.data.size() - static_cast<size_t>(top)};
    if (rest.data() == nullptr)
      return false;
    std::memcpy(rest.data(), image.data.data() + top, rest.size());
    image.data = std::move(rest);
    --image.mips;
  } else if (image.format == wgpu::TextureFormat::RGBA8Unorm || image.format == wgpu::TextureFormat::BGRA8Unorm) {
    const uint32_t w = image.width / 2, h = image.height / 2;
    ByteBuffer half{size_t(w) * h * 4};
    if (half.data() == nullptr)
      return false;
    const uint8_t* src = image.data.data();
    uint8_t* dst = half.data();
    const size_t pitch = size_t(image.width) * 4;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x) {
        const uint8_t* p = src + size_t(y) * 2 * pitch + size_t(x) * 8;
        for (uint32_t c = 0; c < 4; ++c)
          *dst++ = static_cast<uint8_t>((p[c] + p[c + 4] + p[c + pitch] + p[c + pitch + 4] + 2) / 4);
      }
    image.data = std::move(half);
  } else {
    return false;
  }
  image.width /= 2;
  image.height /= 2;
  return true;
}

// Debug: SH_PACK_LOG=1 writes a line per burst of loads (pack_stream.txt).
void end_one_locked() {
  if (--s_busy != 0 || s_burst.files == 0)
    return;
  static std::FILE* f = std::getenv("SH_PACK_LOG") != nullptr ? std::fopen("pack_stream.txt", "w") : nullptr;
  if (f != nullptr) {
    using std::chrono::steady_clock;
    static const auto t0 = steady_clock::now();
    const auto ms = [](steady_clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    std::fprintf(f, "%.2f s: %u files (%u already drawn, %u at half size), %llu MB in %.0f ms; %llu of %llu MB used\n",
                 ms(steady_clock::now() - t0) / 1000.0, s_burst.files, s_burst.drawn, s_burst.halved,
                 (unsigned long long)(s_burst.bytes >> 20), ms(steady_clock::now() - s_burst.start),
                 (unsigned long long)(s_residentBytes >> 20), (unsigned long long)(s_budget >> 20));
    std::fflush(f);
  }
  s_burst = {};
}

// The game has destroyed every texture of this file.
bool left_locked(uint64_t id) {
  const auto it = s_use.find(id);
  return it != s_use.end() && it->second.held == 0;
}

bool ahead_allowed_locked() { return s_residentBytes + s_decodedBytes < s_budget; }

void worker() {
  lower_priority();
  std::unique_lock lk{s_mutex};
  for (;;) {
    s_workCv.wait(lk, [] {
      return s_stop || (s_decodedBytes < kDecodedLimit &&
                        (!s_drawn.empty() || (!s_ahead.empty() && ahead_allowed_locked())));
    });
    if (s_stop)
      return;
    const bool ahead = s_drawn.empty();
    auto& queue = ahead ? s_ahead : s_drawn;
    const uint64_t id = queue.front();
    queue.pop_front();
    auto it = s_items.find(id);
    if (it == s_items.end() || it->second.started)
      continue;
    const bool whole = it->second.handle != nullptr;  // to take the place of its half
    if (ahead && (s_recentBytes + s_decodedBytes > s_budget / 100 * 80 || (whole && s_pressure))) {
      if (whole)
        it->second.started = true;  // the half stays for now
      else
        s_items.erase(it);  // no room to load ahead: only if it gets drawn
      continue;
    }
    it->second.started = true;
    const FilePtr file = it->second.file;
    const int halvings = whole ? 0 : std::max(std::min<int>(it->second.tries, 2), s_pressure ? 1 : 0);
    if (s_busy++ == 0)
      s_burst = {.start = std::chrono::steady_clock::now()};
    lk.unlock();
    auto image = s_load(*file);
    uint8_t halved = 0;
    while (image.has_value() && halved < halvings && halve(*image))
      ++halved;
    lk.lock();
    it = s_items.find(id);
    if (it == s_items.end() || !image.has_value()) {
      if (it != s_items.end() && !it->second.handle) {
        it->second.state = State::Failed;
        if (it->second.drawn)
          s_finished.push_back(id);
      }
      end_one_locked();
      continue;
    }
    s_burst.halved += halved != 0 ? 1 : 0;
    s_decodedBytes += image->data.size();
    Upload up{.id = id, .image = std::move(*image), .halved = halved};
    if (it->second.drawn)
      s_decoded.push_front(std::move(up));
    else
      s_decoded.push_back(std::move(up));
    s_uploadCv.notify_one();
  }
}

// Whether what was created since PushErrorScope(OutOfMemory) failed. Outside of a scope that failure would end the game.
bool out_of_memory() {
  bool oom = false;
  const wgpu::Future future =
      g_device.PopErrorScope(wgpu::CallbackMode::WaitAnyOnly,
                             [&](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type, wgpu::StringView) {
                               oom = status == wgpu::PopErrorScopeStatus::Success && type != wgpu::ErrorType::NoError;
                             });
  g_instance.WaitAny(future, UINT64_MAX);
  return oom;
}

// Debug: SH_PACK_OOM=<from>,<to>: between those game frames the GPU has no memory for any pack image.
bool simulated_shortage(uint64_t seq) {
  static const char* e = std::getenv("SH_PACK_OOM");
  if (e == nullptr)
    return false;
  static const char* to = std::strchr(e, ',');
  static const uint64_t first = std::strtoull(e, nullptr, 10), last = to ? std::strtoull(to + 1, nullptr, 10) : ~0ull;
  return seq >= first && seq <= last;
}

// The texture, or null when the GPU has no memory for it.
TextureHandle create_texture(const ConvertedTexture& image, const std::string& label) {
  const wgpu::Extent3D size{image.width, image.height, 1};
  const wgpu::TextureDescriptor descriptor{
      .label = label.c_str(),
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = image.format,
      .mipLevelCount = image.mips,
      .sampleCount = 1,
  };
  g_device.PushErrorScope(wgpu::ErrorFilter::OutOfMemory);
  wgpu::Texture texture = g_device.CreateTexture(&descriptor);
  if (out_of_memory() || !texture)
    return {};
  const wgpu::TextureViewDescriptor viewDescriptor{
      .label = label.c_str(),
      .format = image.format,
      .dimension = wgpu::TextureViewDimension::e2D,
      .mipLevelCount = image.mips,
  };
  auto view = texture.CreateView(&viewDescriptor);
  auto handle = std::make_shared<TextureRef>(std::move(texture), std::move(view), wgpu::TextureView{}, size,
                                             image.format, image.mips, InvalidTextureFormat);
  handle->isReplacement = true;
  return handle;
}

struct Slot {
  wgpu::Buffer buffer;
  uint8_t* data = nullptr;
  wgpu::Future mapping;  // of a buffer handed to the GPU
  bool waiting = false;
};
struct Region {
  wgpu::TexelCopyBufferLayout layout;
  wgpu::TexelCopyTextureInfo tex;
  wgpu::Extent3D size;
};

bool open_slot(Slot& slot) {
  if (slot.waiting) {
    // The GPU done with the slot's last copies: this paces the uploads.
    for (;;) {
      const auto status = g_instance.WaitAny(slot.mapping, 100000000ull);
      if (status == wgpu::WaitStatus::Success)
        break;
      std::lock_guard lk{s_mutex};
      if (s_stop || status != wgpu::WaitStatus::TimedOut) {
        slot = {};
        return false;
      }
    }
    slot.waiting = false;
    slot.data = slot.buffer.GetMapState() == wgpu::BufferMapState::Mapped
                    ? static_cast<uint8_t*>(slot.buffer.GetMappedRange(0, kSlotBytes))
                    : nullptr;
    if (slot.data == nullptr)
      slot = {};
  }
  if (slot.data == nullptr) {
    const wgpu::BufferDescriptor descriptor{
        .label = "Texture Pack Staging",
        .usage = wgpu::BufferUsage::MapWrite | wgpu::BufferUsage::CopySrc,
        .size = kSlotBytes,
        .mappedAtCreation = true,
    };
    g_device.PushErrorScope(wgpu::ErrorFilter::OutOfMemory);
    slot.buffer = g_device.CreateBuffer(&descriptor);
    if (out_of_memory()) {  // its mapped memory is not real
      slot = {};
      return false;
    }
    slot.data = slot.buffer ? static_cast<uint8_t*>(slot.buffer.GetMappedRange(0, kSlotBytes)) : nullptr;
  }
  return slot.data != nullptr;
}

// Copies the block rows that fit in the slot. True when the whole image has been copied.
bool fill_slot(Upload& up, uint8_t* data, uint64_t& used, std::vector<Region>& regions) {
  const auto info = format_info(up.image.format);
  for (; up.mip < up.image.mips; ++up.mip, up.row = 0) {
    const uint32_t w = std::max(up.image.width >> up.mip, 1u), h = std::max(up.image.height >> up.mip, 1u);
    const uint32_t blocksX = (w + info.blockWidth - 1) / info.blockWidth;
    const uint32_t blocksY = (h + info.blockHeight - 1) / info.blockHeight;
    const uint32_t rowBytes = blocksX * info.blockSize;
    const uint32_t pitch = AURORA_ALIGN(rowBytes, 256);
    used = AURORA_ALIGN(used, 256);
    const uint32_t rows = std::min<uint64_t>(blocksY - up.row, used < kSlotBytes ? (kSlotBytes - used) / pitch : 0);
    if (rows == 0)
      return false;
    const uint8_t* src = up.image.data.data() + up.offset + uint64_t(up.row) * rowBytes;
    for (uint32_t r = 0; r < rows; ++r)
      std::memcpy(data + used + uint64_t(r) * pitch, src + uint64_t(r) * rowBytes, rowBytes);
    regions.push_back({
        .layout = {.offset = used, .bytesPerRow = pitch, .rowsPerImage = rows},
        .tex = {.texture = up.handle->texture, .mipLevel = up.mip, .origin = {0, up.row * info.blockHeight, 0}},
        .size = {blocksX * info.blockWidth, rows * info.blockHeight, 1},
    });
    used += uint64_t(rows) * pitch;
    up.row += rows;
    if (up.row < blocksY)
      return false;
    up.offset += uint64_t(rowBytes) * blocksY;
  }
  return true;
}

void uploader() {
  std::array<Slot, 2> slots;
  size_t next = 0;
  std::optional<Upload> current;
  std::vector<Region> regions;
  std::vector<Upload> done;
  for (;;) {
    if (!current) {
      std::unique_lock lk{s_mutex};
      s_uploadCv.wait(lk, [] { return s_stop || !s_decoded.empty(); });
      if (s_stop)
        return;
    }
    Slot& slot = slots[next];
    if (!open_slot(slot)) {
      std::unique_lock lk{s_mutex};
      s_uploadCv.wait_for(lk, std::chrono::milliseconds(50), [] { return s_stop; });
      if (s_stop)
        return;
      continue;
    }
    uint64_t used = 0;
    regions.clear();
    done.clear();
    for (;;) {
      if (!current) {
        FilePtr file;
        bool shortage = false;
        {
          std::lock_guard lk{s_mutex};
          if (s_decoded.empty())
            break;
          current = std::move(s_decoded.front());
          s_decoded.pop_front();
          if (const auto it = s_items.find(current->id); it != s_items.end())
            file = it->second.file;
          shortage = simulated_shortage(s_seq);
        }
        if (file && !shortage)
          current->handle = create_texture(current->image, file->label);
        if (!current->handle) {
          std::lock_guard lk{s_mutex};
          if (const auto it = s_items.find(current->id); file && it != s_items.end()) {
            // No video memory: what there was stays (the game's texture, or this one's half), no more than what is
            // there now is kept for a while, and it is tried again.
            Item& item = it->second;
            item.retry = s_seq + (kRetryFrames << std::clamp(item.tries - 2, 0, 4));
            item.tries = static_cast<uint8_t>(std::min(item.tries + 1, 100));
            s_pressure = true;
            s_budgetGrows = s_seq + kRetryFrames;
            if (const uint64_t fits = std::max<uint64_t>(s_residentBytes, 128u << 20); fits < s_budget) {
              s_budget = fits;
              Log.warn("texture packs: no video memory for {}, budget now {} MB", file->label, s_budget >> 20);
            }
          }
          s_decodedBytes -= current->image.data.size();
          end_one_locked();
          current.reset();
          s_workCv.notify_all();
          continue;
        }
      }
      if (!fill_slot(*current, slot.data, used, regions))
        break;  // slot full
      done.push_back(std::move(*current));
      current.reset();
    }
    if (regions.empty())
      continue;  // still mapped, used by the next round
    slot.buffer.Unmap();
    slot.data = nullptr;
    const wgpu::CommandEncoder encoder = g_device.CreateCommandEncoder();
    for (const Region& r : regions) {
      const wgpu::TexelCopyBufferInfo src{.layout = r.layout, .buffer = slot.buffer};
      encoder.CopyBufferToTexture(&src, &r.tex, &r.size);
    }
    const wgpu::CommandBuffer commands = encoder.Finish();
    g_queue.Submit(1, &commands);
    slot.mapping = slot.buffer.MapAsync(wgpu::MapMode::Write, 0, kSlotBytes, wgpu::CallbackMode::WaitAnyOnly,
                                        [](wgpu::MapAsyncStatus, wgpu::StringView) {});
    slot.waiting = true;
    next = (next + 1) % slots.size();
    regions.clear();
    if (done.empty())
      continue;
    std::lock_guard lk{s_mutex};
    for (Upload& up : done) {
      const uint64_t bytes = up.image.data.size();
      s_decodedBytes -= bytes;
      if (const auto it = s_items.find(up.id); it != s_items.end()) {
        Item& item = it->second;
        up.handle->lastUse = s_seq;
        if (item.handle) {
          s_replaced.push_back(std::move(item.handle));
          s_residentBytes -= std::min(s_residentBytes, item.bytes);
        }
        item.state = State::Ready;
        item.halved = up.halved;
        item.tries = 0;
        item.retry = 0;
        item.handle = std::move(up.handle);
        item.bytes = bytes;
        s_residentBytes += bytes;
        s_recentBytes += bytes;
        ++s_burst.files;
        s_burst.bytes += bytes;
        if (item.drawn) {
          ++s_burst.drawn;
          s_finished.push_back(up.id);
        }
      }
      end_one_locked();
    }
    done.clear();
    s_workCv.notify_all();
  }
}

void start_locked() {
  if (!s_threads.empty() || s_stop)
    return;
  s_budget = s_fullBudget = video_memory_budget();
  const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
  const unsigned workers = std::clamp(cores / 3u, 1u, 6u);
  Log.info("texture packs: {} threads, {} MB of video memory", workers, s_budget >> 20);
  for (unsigned i = 0; i < workers; ++i)
    s_threads.emplace_back(worker);
  s_threads.emplace_back(uploader);
}

void drop_locked(decltype(s_items)::iterator it) {
  s_residentBytes -= std::min(s_residentBytes, it->second.bytes);
  s_items.erase(it);
}

// After a lack of video memory: the budget grows back, what did not fit is tried again and the halved images in use
// are loaded whole, as room appears.
void recover_locked(uint64_t seq) {
  if (s_budget < s_fullBudget && seq >= s_budgetGrows) {
    s_budget = std::min(s_fullBudget, s_budget / 2 * 3);
    s_budgetGrows = seq + kRetryFrames;
  }
  uint64_t room = s_budget / 100 * 75;
  room -= std::min(room, s_residentBytes + s_decodedBytes);
  for (auto it = s_items.begin(); it != s_items.end();) {
    auto& [id, item] = *it;
    const auto current = it++;
    if (item.retry > seq)
      continue;
    if (!item.handle) {
      if (item.retry == 0)
        continue;
      if (!item.drawn && left_locked(id)) {
        s_items.erase(current);
        continue;
      }
      item.retry = 0;
      item.started = false;
      (item.drawn ? s_drawn : s_ahead).push_back(id);
    } else if (const uint64_t whole = item.bytes << (2 * item.halved); item.halved != 0 && !s_pressure && whole < room &&
               item.handle->lastUse + kInUseFrames >= seq) {
      room -= whole;
      item.retry = seq + kRetryFrames;  // not asked for again meanwhile
      item.started = false;
      s_ahead.push_back(id);
    }
  }
}

// Debug: SH_PACK_LOG=1, pack_use.txt: what the game holds and what is in video memory, every 5 s.
void log_use_locked(uint64_t seq, size_t dropped) {
  static std::FILE* f = std::getenv("SH_PACK_LOG") != nullptr ? std::fopen("pack_use.txt", "w") : nullptr;
  if (f == nullptr || (dropped == 0 && seq % 300 != 0))
    return;
  uint64_t files = 0, bytes = 0, halved = 0, waiting = 0;
  for (const auto& [id, item] : s_items) {
    halved += item.halved != 0;
    waiting += item.retry != 0 && !item.handle;
    if (const auto use = s_use.find(id); use != s_use.end() && use->second.held != 0)
      ++files, bytes += item.bytes;
  }
  std::fprintf(f, "%llu: game %llu files %.1f MB, memory %zu files %.1f of %llu MB, dropped %zu, halved %llu, waiting %llu\n",
               (unsigned long long)seq, (unsigned long long)files, double(bytes) / 1048576.0, s_items.size(),
               double(s_residentBytes) / 1048576.0, (unsigned long long)(s_budget >> 20), dropped,
               (unsigned long long)halved, (unsigned long long)waiting);
  std::fflush(f);
}
} // namespace

void initialize(LoadFn load) noexcept {
  std::lock_guard lk{s_mutex};
  s_load = load;
  s_stop = false;
}

void shutdown() noexcept {
  std::vector<std::thread> threads;
  {
    std::lock_guard lk{s_mutex};
    s_stop = true;
    threads = std::move(s_threads);
    s_threads.clear();
  }
  s_workCv.notify_all();
  s_uploadCv.notify_all();
  for (auto& t : threads)
    t.join();
  std::lock_guard lk{s_mutex};
  s_items.clear();
  s_drawn.clear();
  s_ahead.clear();
  s_decoded.clear();
  s_finished.clear();
  s_use.clear();
  s_replaced.clear();
  s_decodedBytes = s_residentBytes = s_recentBytes = 0;
  s_busy = 0;
  s_burst = {};
  s_pressure = false;
}

Lookup request(uint64_t id, const FilePtr& file) noexcept {
  std::lock_guard lk{s_mutex};
  start_locked();
  Item& item = s_items[id];
  if (item.state != State::Loading)
    return {item.state, item.handle};
  if (!item.drawn) {
    item.drawn = true;
    if (!item.file)
      item.file = file;
    if (!item.started) {
      s_drawn.push_back(id);
      s_workCv.notify_one();
    }
  }
  return {};
}

void prefetch(uint64_t id, const FilePtr& file) noexcept {
  std::lock_guard lk{s_mutex};
  start_locked();
  const bool back = s_use[id].held++ == 0;
  auto [it, added] = s_items.try_emplace(id);
  if (!added) {
    if (back)
      s_recentBytes += it->second.bytes;
    if (it->second.handle)
      it->second.handle->lastUse = s_seq;  // loaded again by the game: part of its working set
    return;
  }
  it->second.file = file;
  s_ahead.push_back(id);
  s_workCv.notify_one();
}

void release(uint64_t id) noexcept {
  std::lock_guard lk{s_mutex};
  const auto use = s_use.find(id);
  if (use == s_use.end() || use->second.held == 0 || --use->second.held != 0)
    return;
  use->second.left = s_seq;
  const auto it = s_items.find(id);
  if (it == s_items.end())
    return;
  if (it->second.handle)
    s_recentBytes -= std::min(s_recentBytes, it->second.bytes);
  else if (!it->second.started && !it->second.drawn)
    s_items.erase(it);  // still in the queue: no longer needed
}

void forget(uint64_t id) noexcept {
  std::lock_guard lk{s_mutex};
  s_use.erase(id);
  if (const auto it = s_items.find(id); it != s_items.end())
    drop_locked(it);
}

void forget_all() noexcept {
  std::lock_guard lk{s_mutex};
  s_use.clear();
  s_items.clear();
  s_residentBytes = 0;
}

void frame(uint64_t seq, std::vector<Finished>& finished, std::vector<TextureHandle>& evicted) noexcept {
  std::lock_guard lk{s_mutex};
  s_seq = seq;
  for (const uint64_t id : s_finished)
    if (const auto it = s_items.find(id); it != s_items.end())
      finished.push_back({id, it->second.handle});
  s_finished.clear();
  std::move(s_replaced.begin(), s_replaced.end(), std::back_inserter(evicted));
  s_replaced.clear();
  if (seq % 15 != 0 || s_items.empty())
    return;
  const auto drop = [&](uint64_t id) {
    const auto it = s_items.find(id);
    evicted.push_back(it->second.handle);
    drop_locked(it);
  };
  const uint64_t comfortable = s_budget / 100 * 70;
  uint64_t recent = 0;
  struct Idle {
    uint64_t lastUse, id;
    bool expired;
  };
  std::vector<Idle> left, idle;  // of the stage before / of this one, not drawn lately
  for (const auto& [id, item] : s_items) {
    if (!item.handle)
      continue;
    const uint64_t lastUse = item.handle->lastUse;
    const bool drawn = lastUse + kInUseFrames >= seq;
    if (left_locked(id)) {
      // Kept a little: a restart or the next stage may load it again.
      if (!drawn)
        left.push_back({lastUse, id, std::max(lastUse, s_use[id].left) + kRecentFrames < seq});
      continue;
    }
    if (lastUse + kRecentFrames >= seq)
      recent += item.bytes;
    if (!drawn)
      idle.push_back({lastUse, id, false});
  }
  s_recentBytes = recent;
  const auto older = [](const Idle& a, const Idle& b) { return a.lastUse < b.lastUse; };
  std::sort(left.begin(), left.end(), older);
  size_t dropped = 0;
  for (const Idle& i : left)
    if (i.expired || s_residentBytes + s_decodedBytes > comfortable) {
      drop(i.id);
      ++dropped;
    }
  const bool over = s_residentBytes > s_budget;
  if (over) {
    std::sort(idle.begin(), idle.end(), older);
    for (const Idle& i : idle) {
      if (s_residentBytes <= comfortable)
        break;
      drop(i.id);
    }
  }
  log_use_locked(seq, dropped);
  if (s_residentBytes > s_budget / 100 * 90)
    s_pressure = s_pressure || over || recent > s_budget / 100 * 90;
  else if (s_residentBytes < s_budget / 100 * 75)
    s_pressure = false;
  recover_locked(seq);
  s_workCv.notify_all();
}
} // namespace aurora::gfx::pack_stream
