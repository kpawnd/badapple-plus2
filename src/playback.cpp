#include "badapple/playback.hpp"

#include <Arduino.h>
#include <M5StickCPlus2.h>

#include <cstring>

#include "badapple/audio.hpp"
#include "badapple/config.hpp"
#include "badapple/frame_codec.hpp"
#include "badapple/renderer.hpp"
#include "embedded_badapple_data.h"

namespace badapple::playback {
namespace {

uint8_t frameBuffer[config::FRAME_SIZE];
volatile bool stopRequested = false;

void embeddedPlayback() {
  if (!kEmbeddedClipAvailable || kEmbeddedClip.frameCount == 0) {
    renderer::renderStatus("No embedded clip", "Regenerate assets");
    return;
  }

  memset(frameBuffer, 0, sizeof(frameBuffer));
  renderer::renderStatus("Embedded playback");
  const bool useEmbeddedAudio = audio::hasEmbeddedAudio();
  if (!useEmbeddedAudio) {
    audio::resetNotes();
  } else {
    audio::stopNotes();
  }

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
    if (!useEmbeddedAudio) {
      audio::updateNotes(elapsedMs);
    }

    const EmbeddedFrameRecord& rec = kEmbeddedFrameRecords[i];
    if (!codec::applyXorRleFrame(frameBuffer, kEmbeddedFramePayload + rec.frameOffset, rec.frameLen)) {
      renderer::renderStatus("Decode error", "Regenerate assets");
      break;
    }
    renderer::drawFrame(frameBuffer);

    if (useEmbeddedAudio && rec.audioLen > 0) {
      audio::playAudioChunk(kEmbeddedAudioPayload + rec.audioOffset, rec.audioLen, kEmbeddedClip.sampleRate);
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
      if (!useEmbeddedAudio) {
        audio::updateNotes(elapsedMs);
      }
      if (elapsedMs >= frameEndTarget) {
        break;
      }
      delay(1);
    }
  }

  audio::stopNotes();
  renderer::renderStatus("Stopped", "Press A to start");
}

}  // namespace

void setupApp() {
  M5.begin();
  renderer::initAsciiDensityLut();
  audio::initSpeaker();
  audio::initToneOutput();

  M5.Lcd.setRotation(0);
  for (uint8_t rot = 0; rot < 4; ++rot) {
    M5.Lcd.setRotation(rot);
    if (M5.Lcd.width() == config::FRAME_WIDTH && M5.Lcd.height() == config::FRAME_HEIGHT) {
      break;
    }
  }

  renderer::renderStatus("Bad Apple Player", "Press A to start");
}

void loopApp() {
  M5.update();
  if (M5.BtnA.wasPressed()) {
    stopRequested = false;
    embeddedPlayback();
  }
  if (M5.BtnB.wasPressed()) {
    stopRequested = true;
    renderer::renderStatus("Stopped", "Press A to start");
  }
}

}  // namespace badapple::playback
