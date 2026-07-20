#pragma once

#include <stdint.h>

namespace eez::cm5 {

bool initLayerShellDisplay(int width, int height);
void presentLayerShellDisplay(const uint32_t *pixels, int width, int height);
// transfers only the rectangle (x, y, w, h) of pixels, rest of the screen keeps the previous frame
void presentLayerShellDisplay(const uint32_t *pixels, int width, int height, int x, int y, int w, int h);
void pollLayerShellDisplay();

} // namespace eez::cm5