#pragma once

#include <stdint.h>

namespace eez::cm5 {

bool initLayerShellDisplay(int width, int height);
void presentLayerShellDisplay(const uint32_t *pixels, int width, int height);
void pollLayerShellDisplay();

} // namespace eez::cm5