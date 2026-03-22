#include "badapple/renderer.hpp"

#include <Arduino.h>
#include <M5StickCPlus2.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "badapple/config.hpp"

namespace badapple::renderer {
namespace {

struct AsciiCell {
  uint16_t x0;
  uint16_t x1;
  uint16_t y0;
  uint16_t y1;
  uint16_t total;
};

uint16_t lineBuffer[config::FRAME_WIDTH];
uint8_t rowWhitePrefix[config::FRAME_HEIGHT][config::FRAME_WIDTH + 1];
char asciiCache[config::ASCII_MAX_ROWS][config::ASCII_MAX_COLS];
char asciiDensityLut[256];
AsciiCell asciiCells[config::ASCII_MAX_CELLS];
uint16_t asciiCachedCols = 0;
uint16_t asciiCachedRows = 0;
bool asciiCacheValid = false;

inline uint8_t getPackedBit(const uint8_t* data, size_t bitIndex) {
  return (data[bitIndex >> 3] >> (bitIndex & 0x07)) & 0x01;
}

uint16_t countWhiteBitsInRect(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1) {
  uint16_t whiteCount = 0;
  if (x1 <= x0 || y1 <= y0) {
    return 0;
  }

  for (uint16_t y = y0; y < y1; ++y) {
    whiteCount += static_cast<uint16_t>(rowWhitePrefix[y][x1] - rowWhitePrefix[y][x0]);
  }

  return whiteCount;
}

void rebuildAsciiCells(uint16_t asciiCols, uint16_t asciiRows, uint16_t cellW, uint16_t cellH) {
  uint16_t cellIndex = 0;
  for (uint16_t row = 0; row < asciiRows; ++row) {
    const uint16_t y0 = static_cast<uint16_t>(row * cellH);
    const uint16_t y1 = std::min<uint16_t>(config::FRAME_HEIGHT, static_cast<uint16_t>(y0 + cellH));
    for (uint16_t col = 0; col < asciiCols; ++col) {
      const uint16_t x0 = static_cast<uint16_t>(col * cellW);
      const uint16_t x1 = std::min<uint16_t>(config::FRAME_WIDTH, static_cast<uint16_t>(x0 + cellW));
      AsciiCell& cell = asciiCells[cellIndex++];
      cell.x0 = x0;
      cell.x1 = x1;
      cell.y0 = y0;
      cell.y1 = y1;
      cell.total = static_cast<uint16_t>((x1 - x0) * (y1 - y0));
    }
  }
}

void buildRowWhitePrefix(const uint8_t* packedFrame) {
  const uint8_t* src = packedFrame;
  uint8_t currentByte = *src++;
  uint8_t bitMask = 0x01u;

  for (uint16_t y = 0; y < config::FRAME_HEIGHT; ++y) {
    uint8_t run = 0;
    rowWhitePrefix[y][0] = 0;
    for (uint16_t x = 0; x < config::FRAME_WIDTH; ++x) {
      if ((currentByte & bitMask) != 0) {
        ++run;
      }
      rowWhitePrefix[y][x + 1] = run;
      bitMask = static_cast<uint8_t>(bitMask << 1u);
      if (bitMask == 0u) {
        bitMask = 0x01u;
        currentByte = *src++;
      }
    }
  }
}

void drawMonochromeFrame(const uint8_t* packedFrame) {
  size_t bitIndex = 0;
  M5.Lcd.startWrite();
  for (uint16_t y = 0; y < config::FRAME_HEIGHT; ++y) {
    for (uint16_t x = 0; x < config::FRAME_WIDTH; ++x, ++bitIndex) {
      lineBuffer[x] = getPackedBit(packedFrame, bitIndex) ? WHITE : BLACK;
    }
    M5.Lcd.pushImage(0, y, config::FRAME_WIDTH, 1, lineBuffer);
  }
  M5.Lcd.endWrite();
}

char mapDensityToAscii(uint16_t whiteCount, uint16_t totalCount) {
  if (totalCount == 0) {
    return ' ';
  }
  const uint16_t lutIdx = static_cast<uint16_t>((static_cast<uint32_t>(whiteCount) * 255u + (totalCount / 2u)) / totalCount);
  return asciiDensityLut[lutIdx];
}

void drawAsciiFrame(const uint8_t* packedFrame) {
  const uint16_t asciiCols = std::min<uint16_t>(config::ASCII_MAX_COLS, static_cast<uint16_t>((config::FRAME_WIDTH + config::ASCII_GLYPH_STEP_X - 1) / config::ASCII_GLYPH_STEP_X));
  const uint16_t asciiRows = std::min<uint16_t>(config::ASCII_MAX_ROWS, static_cast<uint16_t>((config::FRAME_HEIGHT + config::ASCII_GLYPH_STEP_Y - 1) / config::ASCII_GLYPH_STEP_Y));
  const uint16_t cellW = (config::FRAME_WIDTH + asciiCols - 1) / asciiCols;
  const uint16_t cellH = (config::FRAME_HEIGHT + asciiRows - 1) / asciiRows;
  constexpr int16_t xOffset = 0;

  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.setTextSize(1);
  M5.Lcd.startWrite();

  if (!asciiCacheValid || asciiCachedCols != asciiCols || asciiCachedRows != asciiRows) {
    M5.Lcd.fillScreen(BLACK);
    memset(asciiCache, 0, sizeof(asciiCache));
    asciiCachedCols = asciiCols;
    asciiCachedRows = asciiRows;
    rebuildAsciiCells(asciiCols, asciiRows, cellW, cellH);
    asciiCacheValid = true;
  }

  buildRowWhitePrefix(packedFrame);

  char line[config::ASCII_MAX_COLS + 1];
  line[asciiCols] = '\0';

  for (uint16_t row = 0; row < asciiRows; ++row) {
    const uint16_t cellBase = static_cast<uint16_t>(row * asciiCols);

    for (uint16_t col = 0; col < asciiCols; ++col) {
      const AsciiCell& cell = asciiCells[cellBase + col];
      const uint16_t whiteCount = countWhiteBitsInRect(cell.x0, cell.x1, cell.y0, cell.y1);
      line[col] = mapDensityToAscii(whiteCount, cell.total);
    }

    bool rowChanged = false;
    for (uint16_t col = 0; col < asciiCols; ++col) {
      if (asciiCache[row][col] != line[col]) {
        rowChanged = true;
      }
      asciiCache[row][col] = line[col];
    }

    if (rowChanged) {
      const int16_t yText = static_cast<int16_t>(row * config::ASCII_GLYPH_STEP_Y);
      M5.Lcd.setCursor(xOffset, yText);
      M5.Lcd.print(line);
    }
  }

  M5.Lcd.endWrite();
}

}  // namespace

void initAsciiDensityLut() {
  for (uint16_t i = 0; i < 256; ++i) {
    const float ratio = static_cast<float>(i) / 255.0f;
    const float shaped = powf(ratio, 0.85f);
    const size_t idx = static_cast<size_t>(shaped * static_cast<float>(config::ASCII_CHARSET_LEN - 1));
    asciiDensityLut[i] = config::ASCII_CHARSET[std::min(idx, config::ASCII_CHARSET_LEN - 1)];
  }
}

void drawFrame(const uint8_t* packedFrame) {
  if (config::RENDER_ASCII_DEFAULT) {
    drawAsciiFrame(packedFrame);
  } else {
    drawMonochromeFrame(packedFrame);
  }
}

void renderStatus(const char* line1, const char* line2) {
  M5.Lcd.fillScreen(BLACK);
  asciiCacheValid = false;
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.setCursor(4, 8);
  M5.Lcd.setTextSize(1);
  M5.Lcd.println(line1);
  if (line2 != nullptr) {
    M5.Lcd.setCursor(4, 24);
    M5.Lcd.println(line2);
  }
}

}  // namespace badapple::renderer
