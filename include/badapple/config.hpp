#pragma once

#include <cstddef>
#include <cstdint>

namespace badapple::config {

constexpr uint16_t FRAME_WIDTH = 135;
constexpr uint16_t FRAME_HEIGHT = 240;
constexpr size_t FRAME_BITS = static_cast<size_t>(FRAME_WIDTH) * FRAME_HEIGHT;
constexpr size_t FRAME_SIZE = (FRAME_BITS + 7) / 8;

constexpr bool RENDER_ASCII_DEFAULT = true;
constexpr uint16_t ASCII_MAX_COLS = 40;
constexpr uint16_t ASCII_MAX_ROWS = 48;
constexpr uint16_t ASCII_GLYPH_STEP_X = 5;
constexpr uint16_t ASCII_GLYPH_STEP_Y = 6;
constexpr char ASCII_CHARSET[] = " .'`^\",:;Il!i~+_-?][}{1)(|\\/*tfjrxnuvczXYUJCLQ0OZmwqpdbkhao*#MW&8%B@$";
constexpr size_t ASCII_CHARSET_LEN = sizeof(ASCII_CHARSET) - 1;
constexpr uint16_t ASCII_MAX_CELLS = ASCII_MAX_COLS * ASCII_MAX_ROWS;

constexpr int AUDIO_CHANNEL = 0;
constexpr size_t AUDIO_PCM_BUFFER_SAMPLES = 2048;

constexpr int NOTE_PWM_CHANNEL = 0;
constexpr int NOTE_PWM_PIN = 2;
constexpr int NOTE_PWM_RES_BITS = 10;

}  // namespace badapple::config
