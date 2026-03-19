#include <Arduino.h>
#include <M5StickCPlus2.h>
#include "embedded_badapple_data.h"
#include "embedded_badapple_notes.h"

namespace {

constexpr uint16_t FRAME_WIDTH = 135;
constexpr uint16_t FRAME_HEIGHT = 240;
constexpr size_t FRAME_BITS = static_cast<size_t>(FRAME_WIDTH) * FRAME_HEIGHT;
constexpr size_t FRAME_SIZE = (FRAME_BITS + 7) / 8;
constexpr int AUDIO_CHANNEL = 0;
constexpr int NOTE_PWM_CHANNEL = 0;
constexpr int NOTE_PWM_PIN = 2;
constexpr int NOTE_PWM_RES_BITS = 10;

uint8_t frameBuffer[FRAME_SIZE];
int16_t audioPcmBuffer[1200 / 2];
uint16_t lineBuffer[FRAME_WIDTH];

volatile bool stopRequested = false;
size_t noteIndex = 0;
uint32_t noteStartMs = 0;
bool noteEngineReady = false;

void initPwmNoteOutput() {
  ledcSetup(NOTE_PWM_CHANNEL, 440, NOTE_PWM_RES_BITS);
  ledcAttachPin(NOTE_PWM_PIN, NOTE_PWM_CHANNEL);
  ledcWriteTone(NOTE_PWM_CHANNEL, 0);
  noteEngineReady = true;
}

void setNoteFrequency(uint16_t freq) {
  if (!noteEngineReady) {
    return;
  }
  ledcWriteTone(NOTE_PWM_CHANNEL, freq);
}

void stopNotes() {
  setNoteFrequency(0);
}

void resetNotes() {
  noteIndex = 0;
  noteStartMs = 0;
  if (kEmbeddedNotesAvailable && kEmbeddedNoteCount > 0) {
    setNoteFrequency(kEmbeddedNotes[0].frequency);
  } else {
    stopNotes();
  }
}

void updateNotes(uint32_t elapsedMs) {
  if (!kEmbeddedNotesAvailable || kEmbeddedNoteCount == 0) {
    return;
  }

  while (noteIndex < kEmbeddedNoteCount) {
    uint32_t endMs = noteStartMs + kEmbeddedNotes[noteIndex].durationMs;
    if (elapsedMs < endMs) {
      break;
    }

    noteStartMs = endMs;
    ++noteIndex;
    if (noteIndex < kEmbeddedNoteCount) {
      setNoteFrequency(kEmbeddedNotes[noteIndex].frequency);
    } else {
      stopNotes();
    }
  }
}

inline uint8_t getPackedBit(const uint8_t* data, size_t bitIndex) {
  return (data[bitIndex >> 3] >> (bitIndex & 0x07)) & 0x01;
}

void drawMonochromeFrame(const uint8_t* packedFrame) {
  size_t bitIndex = 0;
  M5.Lcd.startWrite();
  for (uint16_t y = 0; y < FRAME_HEIGHT; ++y) {
    for (uint16_t x = 0; x < FRAME_WIDTH; ++x, ++bitIndex) {
      lineBuffer[x] = getPackedBit(packedFrame, bitIndex) ? WHITE : BLACK;
    }
    M5.Lcd.pushImage(0, y, FRAME_WIDTH, 1, lineBuffer);
  }
  M5.Lcd.endWrite();
}

void initAudio() {
  auto spkCfg = M5.Speaker.config();
  spkCfg.sample_rate = 96000;
  spkCfg.dma_buf_count = 20;
  M5.Speaker.config(spkCfg);
  M5.Speaker.begin();
  M5.Speaker.setVolume(255);
}

void playAudioChunk(const uint8_t* data, uint16_t len, uint16_t sampleRate) {
  if (len < 2 || sampleRate < 8000 || sampleRate > 16000) {
    return;
  }

  const uint16_t sampleCount = len / 2;
  memcpy(audioPcmBuffer, data, sampleCount * sizeof(int16_t));
  M5.Speaker.playRaw(audioPcmBuffer, sampleCount, sampleRate, false, 1, AUDIO_CHANNEL, false);
}

bool applyXorRleFrame(uint8_t* frame, const uint8_t* encoded, size_t encodedLen) {
  size_t in = 0;
  size_t out = 0;
  while (in < encodedLen && out < FRAME_SIZE) {
    const uint8_t token = encoded[in++];
    if (token < 128) {
      const size_t run = static_cast<size_t>(token) + 1;
      if (out + run > FRAME_SIZE) {
        return false;
      }
      out += run;
    } else {
      const size_t run = static_cast<size_t>(token) - 127;
      if (in + run > encodedLen || out + run > FRAME_SIZE) {
        return false;
      }
      for (size_t i = 0; i < run; ++i) {
        frame[out++] ^= encoded[in++];
      }
    }
  }
  return (in == encodedLen && out == FRAME_SIZE);
}

void renderStatus(const char* line1, const char* line2 = nullptr) {
  M5.Lcd.fillScreen(BLACK);
  M5.Lcd.setTextColor(WHITE, BLACK);
  M5.Lcd.setCursor(4, 8);
  M5.Lcd.setTextSize(1);
  M5.Lcd.println(line1);
  if (line2 != nullptr) {
    M5.Lcd.setCursor(4, 24);
    M5.Lcd.println(line2);
  }
}

void embeddedPlayback() {
  if (!kEmbeddedClipAvailable || kEmbeddedClip.frameCount == 0) {
    renderStatus("No embedded clip", "Regenerate assets");
    return;
  }

  memset(frameBuffer, 0, sizeof(frameBuffer));
  renderStatus("Embedded playback");
  resetNotes();

  const uint32_t frameDelayMs = (kEmbeddedClip.fps > 0) ? (1000u / kEmbeddedClip.fps) : 50u;
  const uint32_t playbackStartMs = millis();

  for (uint32_t i = 0; i < kEmbeddedClip.frameCount && !stopRequested; ++i) {
    M5.update();
    if (M5.BtnB.wasPressed()) {
      stopRequested = true;
      break;
    }

    uint32_t nowMs = millis();
    uint32_t elapsedMs = nowMs - playbackStartMs;
    updateNotes(elapsedMs);

    const EmbeddedFrameRecord& rec = kEmbeddedFrameRecords[i];
    if (!applyXorRleFrame(frameBuffer, kEmbeddedFramePayload + rec.frameOffset, rec.frameLen)) {
      renderStatus("Decode error", "Regenerate assets");
      break;
    }
    drawMonochromeFrame(frameBuffer);

    if (rec.audioLen > 0) {
      playAudioChunk(kEmbeddedAudioPayload + rec.audioOffset, rec.audioLen, kEmbeddedClip.sampleRate);
    }

    const uint32_t frameEndTarget = (i + 1) * frameDelayMs;
    while (!stopRequested) {
      M5.update();
      if (M5.BtnB.wasPressed()) {
        stopRequested = true;
        break;
      }
      nowMs = millis();
      elapsedMs = nowMs - playbackStartMs;
      updateNotes(elapsedMs);
      if (elapsedMs >= frameEndTarget) {
        break;
      }
      delay(1);
    }
  }

  stopNotes();
  renderStatus("Stopped", "Press A to start");
}

}  // namespace

void setup() {
  M5.begin();
  initAudio();
  initPwmNoteOutput();
  M5.Lcd.setRotation(0);
  renderStatus("Bad Apple Player", "Press A to start");
}

void loop() {
  M5.update();
  if (M5.BtnA.wasPressed()) {
    stopRequested = false;
    embeddedPlayback();
  }
  if (M5.BtnB.wasPressed()) {
    stopRequested = true;
    renderStatus("Stopped", "Press A to start");
  }
}
