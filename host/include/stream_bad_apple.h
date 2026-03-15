#ifndef STREAM_BAD_APPLE_H
#define STREAM_BAD_APPLE_H

#include "stream_protocol.h"

typedef struct {
    const char* inputMp4;
    const char* comPort;
    int baud;
    int fps;
    int sampleRate;
    int threshold;
    int invert;
} Config;

#define DEFAULT_BAUD 1500000
#define DEFAULT_FPS 30
#define DEFAULT_SAMPLE_RATE 12000
#define DEFAULT_THRESHOLD 110
#define DEFAULT_INVERT 0

#endif
