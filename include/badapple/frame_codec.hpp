#pragma once

#include <cstddef>
#include <cstdint>

namespace badapple::codec {

bool applyXorRleFrame(uint8_t* frame, const uint8_t* encoded, size_t encodedLen);

}  // namespace badapple::codec
