// Aurora exclusive API extension
// While the GC and Wii could both technically support mice, they never received official libraries
// This library is a theoretical implementation based loosely on PAD
#ifndef DOLPHIN_MS_H
#define DOLPHIN_MS_H
#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The mouse since the last MSRead (one reader at a time: the screen that has it; the first read of a screen
   drops what came before). */
typedef struct MSStatus {
  f32 x;         // on the game's picture, in EFB pixels (y down), whatever the window's size, shape and
  f32 y;         //   resolution; outside 0..fbWidth / 0..efbHeight on the black bars
  f32 xrel;      // motion in the mouse's own steps
  f32 yrel;
  u32 buttons;   // held (MS_BUTTON_*)
  u32 pressed;   // went down
  u32 released;  // came up (only buttons pressed on the window)
  f32 pressX;    // where the last press and the last release happened (x, y: where the mouse is now)
  f32 pressY;
  f32 releaseX;
  f32 releaseY;
  f32 scrollX;
  f32 scrollY;
} MSStatus;

#define MS_BUTTON_LEFT (1 << 0)
#define MS_BUTTON_MIDDLE (1 << 1)
#define MS_BUTTON_RIGHT (1 << 2)
#define MS_BUTTON_X1 (1 << 3)
#define MS_BUTTON_X2 (1 << 4)

void MSRead(MSStatus* status);

#ifdef __cplusplus
}
#endif

#endif // DUSK_MS_H
