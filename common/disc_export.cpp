#include "disc_export.hpp"

#include <nod.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <vector>

namespace fs = std::filesystem;

namespace heroes {
namespace {

struct NodDeleter {
    void operator()(NodHandle* h) const { nod_free(h); }
};
using NodPtr = std::unique_ptr<NodHandle, NodDeleter>;

std::string NodError(const char* what) {
    const char* message = nod_error_message();
    return std::string(what) + (message ? std::string(": ") + message : std::string());
}

bool OpenDisc(const fs::path& image, NodPtr* disc, std::string* error) {
    NodDiscOptions options{};
    options.preloader_threads = 2;
    NodHandle* handle = nullptr;
    const std::u8string utf8 = image.u8string();
    const std::string path(utf8.begin(), utf8.end());
    if (nod_disc_open(path.c_str(), &options, &handle) != NOD_RESULT_OK || !handle) {
        *error = NodError("can't open disc image");
        return false;
    }
    disc->reset(handle);
    return true;
}

bool WriteBlob(const fs::path& path, const NodBlob& blob, std::string* error) {
    if (!blob.data || blob.size == 0) {
        *error = "disc is missing " + path.filename().string();
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(blob.data), static_cast<std::streamsize>(blob.size));
    if (!file) {
        *error = "can't write " + path.string();
        return false;
    }
    return true;
}

struct FstWalk {
    NodHandle* partition = nullptr;
    fs::path files_root;
    std::vector<std::pair<fs::path, uint32_t>> dirs;  // (path, child-end index)
    uint32_t total = 0;
    uint32_t done = 0;
    const ExportProgress* progress = nullptr;
    std::string error;
    bool cancelled = false;
};

fs::path Utf8Path(const char* name) {
    const std::string s(name);
    return fs::path(std::u8string(s.begin(), s.end()));
}

uint32_t CountCallback(uint32_t index, NodNodeKind kind, const char*, uint32_t, void* user) {
    auto* walk = static_cast<FstWalk*>(user);
    if (kind == NOD_NODE_KIND_FILE)
        ++walk->total;
    return index + 1;
}

bool ExportFile(FstWalk* walk, uint32_t index, const fs::path& out) {
    NodHandle* raw = nullptr;
    if (nod_partition_open_file(walk->partition, index, &raw) != NOD_RESULT_OK || !raw) {
        walk->error = NodError("can't open disc file");
        return false;
    }
    NodPtr file(raw);
    std::ofstream stream(out, std::ios::binary | std::ios::trunc);
    if (!stream) {
        walk->error = "can't create " + out.string();
        return false;
    }
    std::vector<uint8_t> buffer(1 << 20);
    for (;;) {
        const int64_t got = nod_read(file.get(), buffer.data(), buffer.size());
        if (got < 0) {
            walk->error = NodError("read error");
            return false;
        }
        if (got == 0)
            break;
        stream.write(reinterpret_cast<const char*>(buffer.data()), got);
    }
    return static_cast<bool>(stream);
}

uint32_t ExportCallback(uint32_t index, NodNodeKind kind, const char* name, uint32_t size,
                        void* user) {
    auto* walk = static_cast<FstWalk*>(user);
    while (!walk->dirs.empty() && index >= walk->dirs.back().second)
        walk->dirs.pop_back();
    if (index == 0) {  // root directory
        walk->dirs.emplace_back(walk->files_root, size);
        return 1;
    }
    const fs::path parent = walk->dirs.empty() ? walk->files_root : walk->dirs.back().first;
    const fs::path path = parent / Utf8Path(name);
    if (kind == NOD_NODE_KIND_DIRECTORY) {
        std::error_code ec;
        fs::create_directories(path, ec);
        walk->dirs.emplace_back(path, size);
        return index + 1;
    }
    const std::u8string rel = fs::relative(path, walk->files_root).generic_u8string();
    if (walk->progress && *walk->progress &&
        !(*walk->progress)(walk->done, walk->total, std::string(rel.begin(), rel.end()))) {
        walk->cancelled = true;
        return NOD_FST_STOP;
    }
    if (!ExportFile(walk, index, path))
        return NOD_FST_STOP;
    ++walk->done;
    return index + 1;
}

}  // namespace

bool ReadDiscInfo(const fs::path& image, DiscInfo* info, std::string* error) {
    NodPtr disc;
    if (!OpenDisc(image, &disc, error))
        return false;
    NodDiscHeader header{};
    if (nod_disc_header(disc.get(), &header) != NOD_RESULT_OK) {
        *error = NodError("can't read disc header");
        return false;
    }
    info->game_id.assign(header.game_id, 6);
    std::string title(header.game_title, sizeof(header.game_title));
    title.resize(title.find('\0') == std::string::npos ? title.size() : title.find('\0'));
    info->title = title;
    info->disc_version = header.disc_version;
    return true;
}

bool ExportDisc(const fs::path& image, const fs::path& out_dir, const std::string& required_id,
                const ExportProgress& progress, std::string* error) {
    DiscInfo info;
    if (!ReadDiscInfo(image, &info, error))
        return false;
    if (!required_id.empty() && info.game_id != required_id) {
        *error = "this is not the right game: expected " + required_id + ", got " + info.game_id;
        return false;
    }
    NodPtr disc;
    if (!OpenDisc(image, &disc, error))
        return false;
    NodHandle* raw_partition = nullptr;
    if (nod_disc_open_partition_kind(disc.get(), 0, nullptr, &raw_partition) != NOD_RESULT_OK ||
        !raw_partition) {
        *error = NodError("can't open the game partition");
        return false;
    }
    NodPtr partition(raw_partition);

    const fs::path staging = out_dir.string() + ".exporting";
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging / "sys", ec);
    fs::create_directories(staging / "files", ec);
    if (ec) {
        *error = "can't create " + staging.string() + ": " + ec.message();
        return false;
    }

    NodPartitionMeta meta{};
    if (nod_partition_meta(partition.get(), &meta) != NOD_RESULT_OK) {
        *error = NodError("can't read system files");
        return false;
    }
    if (!WriteBlob(staging / "sys" / "boot.bin", meta.raw_boot, error) ||
        !WriteBlob(staging / "sys" / "bi2.bin", meta.raw_bi2, error) ||
        !WriteBlob(staging / "sys" / "apploader.img", meta.raw_apploader, error) ||
        !WriteBlob(staging / "sys" / "fst.bin", meta.raw_fst, error) ||
        !WriteBlob(staging / "sys" / "main.dol", meta.raw_dol, error))
        return false;

    FstWalk walk;
    walk.partition = partition.get();
    walk.files_root = staging / "files";
    walk.progress = &progress;
    nod_partition_iterate_fst(partition.get(), CountCallback, &walk);
    nod_partition_iterate_fst(partition.get(), ExportCallback, &walk);
    if (walk.cancelled) {
        fs::remove_all(staging, ec);
        *error = "cancelled";
        return false;
    }
    if (!walk.error.empty()) {
        *error = walk.error;
        return false;
    }
    if (walk.done != walk.total) {
        *error = "exported " + std::to_string(walk.done) + " of " + std::to_string(walk.total) +
                 " files";
        return false;
    }
    fs::remove_all(out_dir, ec);
    fs::rename(staging, out_dir, ec);
    if (ec) {
        *error = "can't finalize " + out_dir.string() + ": " + ec.message();
        return false;
    }
    return true;
}

}  // namespace heroes
