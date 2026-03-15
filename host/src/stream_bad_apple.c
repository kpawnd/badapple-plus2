#ifdef _WIN32
#include <windows.h>
#else
#error This tool currently supports Windows only.
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../include/stream_bad_apple.h"

static int run_command(const char* cmd) {
    printf("[cmd] %s\n", cmd);
    int rc = system(cmd);
    if (rc != 0) {
        fprintf(stderr, "Command failed with code %d\n", rc);
        return -1;
    }
    return 0;
}

static int run_ffmpeg_extract(const Config* cfg, const char* grayPath, const char* audioPath) {
    char cmd[4096];
    const char* vf30 = "fps=30,minterpolate=fps=30:mi_mode=mci,scale=135:240:flags=lanczos,format=gray";

    if (cfg->fps == 30) {
        snprintf(
            cmd,
            sizeof(cmd),
            "ffmpeg -hide_banner -loglevel error -y -i \"%s\" -vf \"%s\" -f rawvideo -pix_fmt gray \"%s\"",
            cfg->inputMp4,
            vf30,
            grayPath
        );
    } else {
        snprintf(
            cmd,
            sizeof(cmd),
            "ffmpeg -hide_banner -loglevel error -y -i \"%s\" -vf \"fps=%d,scale=%d:%d:flags=lanczos,format=gray\" -f rawvideo -pix_fmt gray \"%s\"",
            cfg->inputMp4,
            cfg->fps,
            FRAME_WIDTH,
            FRAME_HEIGHT,
            grayPath
        );
    }
    if (run_command(cmd) != 0) {
        return -1;
    }

    snprintf(
        cmd,
        sizeof(cmd),
        "ffmpeg -hide_banner -loglevel error -y -i \"%s\" -vn -ac 1 -ar %d -af \"loudnorm=I=-14:TP=-1.0:LRA=9\" -f s16le \"%s\"",
        cfg->inputMp4,
        cfg->sampleRate,
        audioPath
    );
    return run_command(cmd);
}

static HANDLE open_serial_port(const char* comPort, int baud) {
    char devicePath[64];
    snprintf(devicePath, sizeof(devicePath), "\\\\.\\%s", comPort);

    HANDLE h = CreateFileA(
        devicePath,
        GENERIC_READ | GENERIC_WRITE,
        0,
        NULL,
        OPEN_EXISTING,
        0,
        NULL
    );
    if (h == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "Failed to open serial port %s (err=%lu)\n", devicePath, GetLastError());
        return INVALID_HANDLE_VALUE;
    }

    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        fprintf(stderr, "GetCommState failed (err=%lu)\n", GetLastError());
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }

    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8;
    dcb.StopBits = ONESTOPBIT;
    dcb.Parity = NOPARITY;
    dcb.fBinary = TRUE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fDsrSensitivity = FALSE;
    dcb.fTXContinueOnXoff = TRUE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fErrorChar = FALSE;
    dcb.fNull = FALSE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fAbortOnError = FALSE;

    if (!SetCommState(h, &dcb)) {
        fprintf(stderr, "SetCommState failed (err=%lu)\n", GetLastError());
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }

    COMMTIMEOUTS timeouts;
    memset(&timeouts, 0, sizeof(timeouts));
    timeouts.ReadIntervalTimeout = 25;
    timeouts.ReadTotalTimeoutMultiplier = 0;
    timeouts.ReadTotalTimeoutConstant = 25;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 2000;

    if (!SetCommTimeouts(h, &timeouts)) {
        fprintf(stderr, "SetCommTimeouts failed (err=%lu)\n", GetLastError());
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }

    SetupComm(h, 65536, 65536);
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    Sleep(1200);
    return h;
}

static int write_all(HANDLE h, const void* data, size_t len) {
    const size_t chunkSize = 256;
    const uint8_t* ptr = (const uint8_t*)data;
    size_t sent = 0;
    size_t chunks = 0;
    while (sent < len) {
        size_t remaining = len - sent;
        DWORD toWrite = (DWORD)((remaining > chunkSize) ? chunkSize : remaining);
        DWORD wrote = 0;
        if (!WriteFile(h, ptr + sent, toWrite, &wrote, NULL)) {
            fprintf(stderr, "WriteFile failed (err=%lu)\n", GetLastError());
            return -1;
        }
        if (wrote == 0) {
            fprintf(stderr, "WriteFile wrote 0 bytes\n");
            return -1;
        }
        sent += wrote;
        ++chunks;
        if ((chunks & 0x3) == 0) {
            Sleep(1);
        }
    }
    return 0;
}

static int wait_for_start(HANDLE h, DWORD timeoutMs) {
    char line[128];
    size_t lineLen = 0;
    DWORD startTick = GetTickCount();

    while ((GetTickCount() - startTick) < timeoutMs) {
        char ch = 0;
        DWORD read = 0;
        if (!ReadFile(h, &ch, 1, &read, NULL)) {
            fprintf(stderr, "ReadFile failed (err=%lu)\n", GetLastError());
            return -1;
        }

        if (read == 0) {
            Sleep(5);
            continue;
        }

        if (ch == '\n' || ch == '\r') {
            if (lineLen > 0) {
                line[lineLen] = '\0';
                printf("[device] %s\n", line);
                if (strcmp(line, "START") == 0) {
                    return 0;
                }
                lineLen = 0;
            }
        } else if (lineLen + 1 < sizeof(line)) {
            line[lineLen++] = ch;
        }
    }

    fprintf(stderr, "Timed out waiting for START. Press Button A on the device.\n");
    return -1;
}

static int wait_for_ack(HANDLE h, DWORD timeoutMs) {
    DWORD startTick = GetTickCount();
    char line[160];
    size_t lineLen = 0;

    while ((GetTickCount() - startTick) < timeoutMs) {
        uint8_t b = 0;
        DWORD read = 0;
        if (!ReadFile(h, &b, 1, &read, NULL)) {
            fprintf(stderr, "ReadFile failed while waiting ACK (err=%lu)\n", GetLastError());
            return -1;
        }

        if (read == 0) {
            Sleep(1);
            continue;
        }

        if (b == ACK_BYTE) {
            if (lineLen > 0) {
                line[lineLen] = '\0';
                printf("[device] %s\n", line);
            }
            return 0;
        }

        if (b == NAK_BYTE) {
            if (lineLen > 0) {
                line[lineLen] = '\0';
                printf("[device] %s\n", line);
            }
            fprintf(stderr, "Device sent NAK for packet\n");
            return -1;
        }

        if (b == '\n' || b == '\r') {
            if (lineLen > 0) {
                line[lineLen] = '\0';
                printf("[device] %s\n", line);
                lineLen = 0;
            }
        } else if (b >= 32 && b < 127) {
            if (lineLen + 1 < sizeof(line)) {
                line[lineLen++] = (char)b;
            }
        }
    }

    fprintf(stderr, "Timed out waiting for packet ACK\n");
    return -1;
}

static size_t file_size(FILE* f) {
    long pos = ftell(f);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, pos, SEEK_SET);
    return (size_t)sz;
}

static void pack_frame_1bit(const uint8_t* gray, uint8_t* packed, int threshold, int invert) {
    memset(packed, 0, FRAME_PACKED_SIZE);
    for (size_t i = 0; i < FRAME_RAW_SIZE; ++i) {
        int bit = (gray[i] >= threshold) ? 1 : 0;
        if (invert) {
            bit ^= 1;
        }
        if (bit) {
            packed[i >> 3] |= (uint8_t)(1u << (i & 7));
        }
    }
}

static size_t encode_xor_rle(const uint8_t* curFrame, uint8_t* prevFrame, uint8_t* out, size_t outCap) {
    uint8_t diff[FRAME_PACKED_SIZE];
    for (size_t i = 0; i < FRAME_PACKED_SIZE; ++i) {
        diff[i] = (uint8_t)(curFrame[i] ^ prevFrame[i]);
    }

    size_t in = 0;
    size_t outLen = 0;
    while (in < FRAME_PACKED_SIZE) {
        if (diff[in] == 0) {
            size_t run = 1;
            while ((in + run) < FRAME_PACKED_SIZE && diff[in + run] == 0 && run < 128) {
                ++run;
            }
            if (outLen + 1 > outCap) {
                return 0;
            }
            out[outLen++] = (uint8_t)(run - 1);
            in += run;
        } else {
            size_t run = 1;
            while ((in + run) < FRAME_PACKED_SIZE && diff[in + run] != 0 && run < 128) {
                ++run;
            }
            if (outLen + 1 + run > outCap) {
                return 0;
            }
            out[outLen++] = (uint8_t)(127 + run);
            memcpy(out + outLen, diff + in, run);
            outLen += run;
            in += run;
        }
    }

    memcpy(prevFrame, curFrame, FRAME_PACKED_SIZE);
    return outLen;
}

static int stream_data(const Config* cfg, HANDLE h, const char* grayPath, const char* audioPath) {
    FILE* fg = fopen(grayPath, "rb");
    FILE* fa = fopen(audioPath, "rb");
    if (!fg || !fa) {
        fprintf(stderr, "Failed to open temp files\n");
        if (fg) fclose(fg);
        if (fa) fclose(fa);
        return -1;
    }

    size_t graySize = file_size(fg);
    size_t audioSize = file_size(fa);
    uint32_t frameCount = (uint32_t)(graySize / FRAME_RAW_SIZE);

    uint8_t* audio = (uint8_t*)malloc(audioSize);
    if (!audio) {
        fprintf(stderr, "Out of memory for audio file\n");
        fclose(fg);
        fclose(fa);
        return -1;
    }

    fseek(fa, 0, SEEK_SET);
    fread(audio, 1, audioSize, fa);
    fclose(fa);

    StreamHeader sh;
    memcpy(sh.magic, "BAPL", 4);
    sh.version = 4;
    sh.width = FRAME_WIDTH;
    sh.height = FRAME_HEIGHT;
    sh.fps = (uint16_t)cfg->fps;
    sh.sampleRate = (uint16_t)cfg->sampleRate;
    sh.maxAudioChunk = MAX_AUDIO_CHUNK;
    sh.frameCount = frameCount;

    if (write_all(h, &sh, sizeof(sh)) != 0) {
        free(audio);
        fclose(fg);
        return -1;
    }

    if (wait_for_ack(h, ACK_TIMEOUT_MS) != 0) {
        fprintf(stderr, "Header ACK failed\n");
        free(audio);
        fclose(fg);
        return -1;
    }

    uint8_t grayFrame[FRAME_RAW_SIZE];
    uint8_t packedFrame[FRAME_PACKED_SIZE];
    uint8_t prevFrame[FRAME_PACKED_SIZE];
    uint8_t encodedFrame[MAX_FRAME_PAYLOAD];
    memset(prevFrame, 0, sizeof(prevFrame));
    double samplesPerFrame = (double)cfg->sampleRate / (double)cfg->fps;

    for (uint32_t i = 0; i < frameCount; ++i) {
        size_t got = fread(grayFrame, 1, FRAME_RAW_SIZE, fg);
        if (got != FRAME_RAW_SIZE) {
            break;
        }

        pack_frame_1bit(grayFrame, packedFrame, cfg->threshold, cfg->invert);
        size_t frameLen = encode_xor_rle(packedFrame, prevFrame, encodedFrame, sizeof(encodedFrame));
        if (frameLen == 0) {
            fprintf(stderr, "Frame encoding overflow\n");
            free(audio);
            fclose(fg);
            return -1;
        }

        uint32_t s0 = (uint32_t)((double)i * samplesPerFrame + 0.5);
        uint32_t s1 = (uint32_t)((double)(i + 1) * samplesPerFrame + 0.5);
        uint32_t a0 = s0 * AUDIO_BYTES_PER_SAMPLE;
        uint32_t a1 = s1 * AUDIO_BYTES_PER_SAMPLE;
        if (a0 > audioSize) a0 = (uint32_t)audioSize;
        if (a1 > audioSize) a1 = (uint32_t)audioSize;
        uint32_t audioLen = (a1 >= a0) ? (a1 - a0) : 0;
        audioLen &= ~1u;
        if (audioLen > MAX_AUDIO_CHUNK) {
            audioLen = MAX_AUDIO_CHUNK & ~1u;
        }

        PacketHeader phFrame;
        phFrame.type = PACKET_FRAME;
        phFrame.frameLen = (uint16_t)frameLen;
        phFrame.audioLen = 0;
        phFrame.payloadLen = (uint32_t)frameLen;

        if (i == 0) {
            printf("First frame packet frameLen=%u payload=%u\n",
                   (unsigned)phFrame.frameLen,
                   (unsigned)phFrame.payloadLen);
        }

        if (write_all(h, &phFrame, sizeof(phFrame)) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }
        if (write_all(h, encodedFrame, frameLen) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }
        if (!FlushFileBuffers(h)) {
            fprintf(stderr, "FlushFileBuffers failed (err=%lu)\n", GetLastError());
            free(audio);
            fclose(fg);
            return -1;
        }

        if (wait_for_ack(h, ACK_TIMEOUT_MS) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }

        PacketHeader phAudio;
        phAudio.type = PACKET_AUDIO;
        phAudio.frameLen = 0;
        phAudio.audioLen = (uint16_t)audioLen;
        phAudio.payloadLen = (uint32_t)audioLen;

        if (i == 0) {
            printf("First audio packet audioLen=%u payload=%u\n",
                   (unsigned)phAudio.audioLen,
                   (unsigned)phAudio.payloadLen);
        }

        if (write_all(h, &phAudio, sizeof(phAudio)) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }
        if (audioLen > 0 && write_all(h, audio + a0, audioLen) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }

        if (wait_for_ack(h, ACK_TIMEOUT_MS) != 0) {
            free(audio);
            fclose(fg);
            return -1;
        }

        if ((i % 30) == 0) {
            printf("Sent frame %u/%u\n", i, frameCount);
        }
    }

    printf("Done. Sent %u frames.\n", frameCount);

    free(audio);
    fclose(fg);
    return 0;
}

static int parse_args(int argc, char** argv, Config* cfg) {
    if (argc < 3) {
        fprintf(stderr,
            "Usage: %s <input.mp4> <COMx> [fps=30] [sampleRate=12000] [threshold=110] [invert=0]\n",
                argv[0]);
        return -1;
    }

    cfg->inputMp4 = argv[1];
    cfg->comPort = argv[2];
    cfg->baud = DEFAULT_BAUD;
    cfg->fps = (argc > 3) ? atoi(argv[3]) : DEFAULT_FPS;
    cfg->sampleRate = (argc > 4) ? atoi(argv[4]) : DEFAULT_SAMPLE_RATE;
    cfg->threshold = (argc > 5) ? atoi(argv[5]) : DEFAULT_THRESHOLD;
    cfg->invert = (argc > 6) ? atoi(argv[6]) : DEFAULT_INVERT;

    if (cfg->fps < 10 || cfg->fps > 30) {
        fprintf(stderr, "fps must be 10..30\n");
        return -1;
    }
    if (cfg->sampleRate < 8000 || cfg->sampleRate > 16000) {
        fprintf(stderr, "sampleRate must be 8000..16000\n");
        return -1;
    }
    if (cfg->threshold < 0 || cfg->threshold > 255) {
        fprintf(stderr, "threshold must be 0..255\n");
        return -1;
    }

    return 0;
}

int main(int argc, char** argv) {
    Config cfg;
    if (parse_args(argc, argv, &cfg) != 0) {
        return 1;
    }

    char tempPath[MAX_PATH];
    if (!GetTempPathA((DWORD)sizeof(tempPath), tempPath)) {
        fprintf(stderr, "GetTempPath failed\n");
        return 1;
    }

    char grayPath[MAX_PATH];
    char audioPath[MAX_PATH];
    snprintf(grayPath, sizeof(grayPath), "%sbadapple_frames.gray", tempPath);
    snprintf(audioPath, sizeof(audioPath), "%sbadapple_audio.u8", tempPath);

    if (run_ffmpeg_extract(&cfg, grayPath, audioPath) != 0) {
        return 1;
    }

    HANDLE h = open_serial_port(cfg.comPort, cfg.baud);
    if (h == INVALID_HANDLE_VALUE) {
        return 1;
    }

    printf("Press Button A on M5StickC PLUS2...\n");
    if (wait_for_start(h, 30000) != 0) {
        CloseHandle(h);
        return 1;
    }

    int rc = stream_data(&cfg, h, grayPath, audioPath);
    CloseHandle(h);

    remove(grayPath);
    remove(audioPath);

    return (rc == 0) ? 0 : 1;
}
