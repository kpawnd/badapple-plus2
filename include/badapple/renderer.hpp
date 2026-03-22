#pragma once

#include <cstdint>

namespace badapple::renderer {

void initAsciiDensityLut();
void drawFrame(const uint8_t* packedFrame);
void renderStatus(const char* line1, const char* line2 = nullptr);

}  // namespace badapple::renderer
