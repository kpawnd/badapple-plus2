#include "badapple/frame_codec.hpp"

#include "badapple/config.hpp"

namespace badapple::codec {
namespace {

inline uint8_t xorByteFast(uint8_t lhs, uint8_t rhs) {
#if defined(__XTENSA__)
  uint32_t out;
  __asm__ __volatile__("xor %0, %1, %2"
                       : "=&a"(out)
                       : "a"(static_cast<uint32_t>(lhs)), "a"(static_cast<uint32_t>(rhs)));
  return static_cast<uint8_t>(out & 0xFFu);
#else
  return static_cast<uint8_t>(lhs ^ rhs);
#endif
}

}  // namespace

bool applyXorRleFrame(uint8_t* frame, const uint8_t* encoded, size_t encodedLen) {
  size_t in = 0;
  size_t out = 0;
  while (in < encodedLen && out < config::FRAME_SIZE) {
    const uint8_t token = encoded[in++];
    if (token < 128) {
      const size_t run = static_cast<size_t>(token) + 1;
      if (out + run > config::FRAME_SIZE) {
        return false;
      }
      out += run;
    } else {
      const size_t run = static_cast<size_t>(token) - 127;
      if (in + run > encodedLen || out + run > config::FRAME_SIZE) {
        return false;
      }
      for (size_t i = 0; i < run; ++i) {
        frame[out] = xorByteFast(frame[out], encoded[in]);
        ++out;
        ++in;
      }
    }
  }
  return (in == encodedLen && out == config::FRAME_SIZE);
}

}  // namespace badapple::codec
