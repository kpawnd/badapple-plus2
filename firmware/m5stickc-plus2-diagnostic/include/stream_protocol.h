#ifndef STREAM_PROTOCOL_H
#define STREAM_PROTOCOL_H

#include <Arduino.h>

constexpr uint8_t STREAM_VERSION = 4;
constexpr uint16_t FRAME_WIDTH = 135;
constexpr uint16_t FRAME_HEIGHT = 240;
constexpr size_t FRAME_BITS = static_cast<size_t>(FRAME_WIDTH) * FRAME_HEIGHT;
constexpr size_t FRAME_SIZE = (FRAME_BITS + 7) / 8;
constexpr size_t MAX_FRAME_PAYLOAD = 4200;
constexpr size_t MAX_AUDIO_CHUNK = 1200;
constexpr uint8_t PACKET_FRAME = 0x01;
constexpr uint8_t PACKET_AUDIO = 0x02;
constexpr uint8_t ACK_BYTE = 0x06;
constexpr uint8_t NAK_BYTE = 0x15;

#pragma pack(push, 1)
struct StreamHeader {
  char magic[4];
  uint8_t version;
  uint16_t width;
  uint16_t height;
  uint16_t fps;
  uint16_t sampleRate;
  uint16_t maxAudioChunk;
  uint32_t frameCount;
};

struct PacketHeader {
  uint8_t type;
  uint32_t payloadLen;
  uint16_t frameLen;
  uint16_t audioLen;
};
#pragma pack(pop)

#endif
