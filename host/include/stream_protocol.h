#ifndef STREAM_PROTOCOL_H
#define STREAM_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define STREAM_VERSION 4
#define FRAME_WIDTH 135
#define FRAME_HEIGHT 240
#define FRAME_RAW_SIZE (FRAME_WIDTH * FRAME_HEIGHT)
#define FRAME_PACKED_SIZE ((FRAME_RAW_SIZE + 7) / 8)
#define MAX_FRAME_PAYLOAD 4200
#define MAX_AUDIO_CHUNK 1200
#define AUDIO_BYTES_PER_SAMPLE 2
#define PACKET_FRAME 0x01
#define PACKET_AUDIO 0x02
#define ACK_BYTE 0x06
#define NAK_BYTE 0x15
#define ACK_TIMEOUT_MS 20000

#pragma pack(push, 1)
typedef struct {
    char magic[4];
    uint8_t version;
    uint16_t width;
    uint16_t height;
    uint16_t fps;
    uint16_t sampleRate;
    uint16_t maxAudioChunk;
    uint32_t frameCount;
} StreamHeader;

typedef struct {
    uint8_t type;
    uint32_t payloadLen;
    uint16_t frameLen;
    uint16_t audioLen;
} PacketHeader;
#pragma pack(pop)

#endif
