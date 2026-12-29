// Android on-screen controls: TouchControls.java (UI thread) -> player 1's pad (game thread).
#include <jni.h>
#include <dolphin/vi.h>
#include "runtime.h"
#include <atomic>
#include <cstdint>
#include "touch_android.h"

namespace {
std::atomic<uint16_t> g_held{0}, g_tapped{0}, g_menu_tapped{0};  // tapped: keeps taps shorter than one frame
std::atomic<uint32_t> g_sticks{0};             // x, y, cx, cy as signed bytes

// Render height in lines; 0 = native.
std::atomic<int> g_lines{0}, g_request{-1};
}

extern "C" JNIEXPORT void JNICALL
Java_org_libsdl_app_TouchControls_nativeSet(JNIEnv*, jclass, jint buttons, jint x, jint y, jint cx, jint cy) {
    const uint16_t b = static_cast<uint16_t>(buttons);
    const uint16_t edge = b & static_cast<uint16_t>(~g_held.exchange(b));
    g_tapped.fetch_or(edge);
    g_menu_tapped.fetch_or(edge);
    g_sticks.store((x & 0xFF) | (y & 0xFF) << 8 | (cx & 0xFF) << 16 | static_cast<uint32_t>(cy & 0xFF) << 24);
}

TouchPad ReadTouchPad() {
    const uint32_t s = g_sticks.load();
    return {static_cast<uint16_t>(g_held.load() | g_tapped.exchange(0)),
            static_cast<int8_t>(s), static_cast<int8_t>(s >> 8),
            static_cast<int8_t>(s >> 16), static_cast<int8_t>(s >> 24)};
}

TouchPad ReadTouchPadMenu() {
    const uint32_t s = g_sticks.load();
    return {static_cast<uint16_t>(g_held.load() | g_menu_tapped.exchange(0)),
            static_cast<int8_t>(s), static_cast<int8_t>(s >> 8),
            static_cast<int8_t>(s >> 16), static_cast<int8_t>(s >> 24)};
}

extern "C" JNIEXPORT jint JNICALL Java_org_libsdl_app_TouchControls_nativeGetResolution(JNIEnv*, jclass) {
    return g_lines.load();
}

extern "C" JNIEXPORT void JNICALL Java_org_libsdl_app_TouchControls_nativeSetResolution(JNIEnv*, jclass, jint lines) {
    g_lines = lines;
    g_request = lines;
}

void ApplyTouchResolution() {
    const int lines = g_request.exchange(-1);
    if (lines < 0) {
        g_lines = static_cast<int>(sh::g_settings.internal_scale * 480.f + 0.5f);
        return;
    }
    sh::g_settings.internal_scale = lines / 480.f;  // multiple of 480 lines, width follows the screen
    VISetFrameBufferScale(sh::g_settings.internal_scale);
    sh::SettingsSave();
}
