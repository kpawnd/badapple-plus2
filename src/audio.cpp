#include "badapple/audio.hpp"

#include <Arduino.h>
#include <M5StickCPlus2.h>

#include <algorithm>
#include <cstring>

#include "badapple/config.hpp"
#include "embedded_badapple_data.h"
#include "embedded_badapple_notes.h"

namespace badapple::audio {
namespace {

int16_t audioPcmBuffer[config::AUDIO_PCM_BUFFER_SAMPLES];
size_t noteIndex = 0;
uint32_t noteStartMs = 0;
bool noteEngineReady = false;

void setNoteFrequency(uint16_t freq) {
  if (!noteEngineReady) {
    return;
  }
  ledcWriteTone(config::NOTE_PWM_CHANNEL, freq);
}

}  // namespace

void initToneOutput() {
  ledcSetup(config::NOTE_PWM_CHANNEL, 440, config::NOTE_PWM_RES_BITS);
  ledcAttachPin(config::NOTE_PWM_PIN, config::NOTE_PWM_CHANNEL);
  ledcWriteTone(config::NOTE_PWM_CHANNEL, 0);
  noteEngineReady = true;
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
    const uint32_t endMs = noteStartMs + kEmbeddedNotes[noteIndex].durationMs;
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

bool hasEmbeddedAudio() {
  for (uint32_t i = 0; i < kEmbeddedClip.frameCount; ++i) {
    if (kEmbeddedFrameRecords[i].audioLen > 0) {
      return true;
    }
  }
  return false;
}

void initSpeaker() {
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

  size_t remainingSamples = len / 2;
  const int16_t* src = reinterpret_cast<const int16_t*>(data);
  while (remainingSamples > 0) {
    const size_t batchSamples = std::min(remainingSamples, config::AUDIO_PCM_BUFFER_SAMPLES);
    memcpy(audioPcmBuffer, src, batchSamples * sizeof(int16_t));
    M5.Speaker.playRaw(audioPcmBuffer, batchSamples, sampleRate, false, 1, config::AUDIO_CHANNEL, false);
    src += batchSamples;
    remainingSamples -= batchSamples;
  }
}

}  // namespace badapple::audio
