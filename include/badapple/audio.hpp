#pragma once

#include <cstdint>

namespace badapple::audio {

void initSpeaker();
void initToneOutput();

void resetNotes();
void updateNotes(uint32_t elapsedMs);
void stopNotes();

bool hasEmbeddedAudio();
void playAudioChunk(const uint8_t* data, uint16_t len, uint16_t sampleRate);

}  // namespace badapple::audio
