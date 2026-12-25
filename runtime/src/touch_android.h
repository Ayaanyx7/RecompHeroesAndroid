#pragma once
#include <cstdint>

struct TouchPad {
    uint16_t buttons;
    int8_t x, y, cx, cy;
};
TouchPad ReadTouchPad();
void ApplyTouchResolution();  // game thread
