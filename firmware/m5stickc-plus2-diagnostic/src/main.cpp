#include <Arduino.h>
#include <M5StickCPlus2.h>
#include "stream_protocol.h"

namespace {

constexpr uint32_t SERIAL_BAUD = 1500000;
constexpr int AUDIO_CHANNEL = 0;
constexpr uint32_t SERIAL_TIMEOUT_MS = 8000;

uint8_t frameBuffer[FRAME_SIZE];
uint8_t framePayloadBuffer[MAX_FRAME_PAYLOAD];
uint8_t audioBuffer[MAX_AUDIO_CHUNK];
int16_t audioPcmBuffer[MAX_AUDIO_CHUNK / 2];
uint16_t lineBuffer[FRAME_WIDTH];

volatile bool stopRequested = false;
bool streamArmed = false;

bool readExact(uint8_t* dst, size_t len, uint32_t timeoutMs, size_t* receivedOut = nullptr) {
  size_t received = 0;
  uint32_t lastData = millis();

  while (received < len) {
    size_t got = Serial.readBytes(reinterpret_cast<char*>(dst + received), len - received);
    if (got > 0) {
      received += got;
      lastData = millis();
      continue;
    }

    M5.update();
    if (M5.BtnB.wasPressed()) {
      stopRequested = true;
      Serial.println("STOP");
      return false;
    }

    if (millis() - lastData > timeoutMs) {
      if (receivedOut != nullptr) {
        *receivedOut = received;
      }
      return false;
    }
  }

  if (receivedOut != nullptr) {
    *receivedOut = received;
  }

  return true;
}

inline uint8_t getPackedBit(const uint8_t* data, size_t bitIndex) {
  return (data[bitIndex >> 3] >> (bitIndex & 0x07)) & 0x01;
}

void drawMonochromeFrame(const uint8_t* packedFrame) {
  size_t bitIndex = 0;
  M5.Lcd.startWrite();

  for (uint16_t y = 0; y < FRAME_HEIGHT; ++y) {
    for (uint16_t x = 0; x < FRAME_WIDTH; ++x, ++bitIndex) {
      bool on = getPackedBit(packedFrame, bitIndex) != 0;
      lineBuffer[x] = on ? WHITE : BLACK;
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

  uint16_t sampleCount = len / 2;
  memcpy(audioPcmBuffer, data, sampleCount * sizeof(int16_t));

  uint32_t startMs = millis();
  while (!M5.Speaker.playRaw(audioPcmBuffer, sampleCount, sampleRate, false, 1, AUDIO_CHANNEL, false)) {
    if (millis() - startMs > 30) {
      break;
    }
    M5.update();
    if (M5.BtnB.wasPressed()) {
      stopRequested = true;
      M5.Speaker.stop(AUDIO_CHANNEL);
      Serial.println("STOP");
      break;
    }
    delay(1);
  }
}

bool applyXorRleFrame(uint8_t* frame, const uint8_t* encoded, size_t encodedLen) {
  size_t in = 0;
  size_t out = 0;

  while (in < encodedLen && out < FRAME_SIZE) {
    uint8_t token = encoded[in++];
    if (token < 128) {
      size_t run = static_cast<size_t>(token) + 1;
      if (out + run > FRAME_SIZE) {
        return false;
      }
      out += run;
    } else {
      size_t run = static_cast<size_t>(token) - 127;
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

bool readAndValidateHeader(StreamHeader& header, const char*& reason) {
  reason = "unknown";
  memset(&header, 0, sizeof(header));

  // Re-sync to stream header in case stray bytes are present before BAPL.
  const char magic[4] = {'B', 'A', 'P', 'L'};
  size_t matched = 0;
  uint32_t lastData = millis();
  while (matched < 4) {
    M5.update();
    if (M5.BtnB.wasPressed()) {
      stopRequested = true;
      Serial.println("STOP");
      reason = "stopped";
      return false;
    }

    int v = Serial.read();
    if (v >= 0) {
      lastData = millis();
      char c = static_cast<char>(v);
      if (c == magic[matched]) {
        ++matched;
      } else {
        matched = (c == magic[0]) ? 1 : 0;
      }
    } else if (millis() - lastData > SERIAL_TIMEOUT_MS) {
      reason = "timeout";
      return false;
    }
  }

  memcpy(header.magic, magic, 4);
  if (!readExact(reinterpret_cast<uint8_t*>(&header) + 4, sizeof(header) - 4, SERIAL_TIMEOUT_MS)) {
    reason = "timeout";
    return false;
  }

  if (memcmp(header.magic, "BAPL", 4) != 0) {
    reason = "magic";
    return false;
  }

  if (header.version != STREAM_VERSION) {
    reason = "version";
    return false;
  }

  if (header.width != FRAME_WIDTH || header.height != FRAME_HEIGHT) {
    reason = "resolution";
    return false;
  }

  if (header.maxAudioChunk > MAX_AUDIO_CHUNK) {
    reason = "audioChunk";
    return false;
  }

  if (header.sampleRate < 8000 || header.sampleRate > 16000) {
    reason = "sampleRate";
    return false;
  }

  return true;
}

void streamPlayback() {
  StreamHeader header{};
  const char* headerReason = nullptr;
  if (!readAndValidateHeader(header, headerReason)) {
    Serial.printf(
        "HEADER_FAIL reason=%s magic=%02X%02X%02X%02X ver=%u w=%u h=%u fps=%u sr=%u chunk=%u frames=%lu\n",
        headerReason,
        static_cast<uint8_t>(header.magic[0]),
        static_cast<uint8_t>(header.magic[1]),
        static_cast<uint8_t>(header.magic[2]),
        static_cast<uint8_t>(header.magic[3]),
        static_cast<unsigned>(header.version),
        static_cast<unsigned>(header.width),
        static_cast<unsigned>(header.height),
        static_cast<unsigned>(header.fps),
        static_cast<unsigned>(header.sampleRate),
        static_cast<unsigned>(header.maxAudioChunk),
        static_cast<unsigned long>(header.frameCount));
    renderStatus("Header error", headerReason);
    return;
  }

  Serial.printf("HEADER_OK fps=%u sr=%u frames=%lu\n",
                static_cast<unsigned>(header.fps),
                static_cast<unsigned>(header.sampleRate),
                static_cast<unsigned long>(header.frameCount));
  Serial.write(ACK_BYTE);

  renderStatus("Streaming...");
  memset(frameBuffer, 0, sizeof(frameBuffer));

  uint32_t frameIndex = 0;
  while (!stopRequested && frameIndex < header.frameCount) {
    PacketHeader framePacket{};
    if (!readExact(reinterpret_cast<uint8_t*>(&framePacket), sizeof(framePacket), SERIAL_TIMEOUT_MS)) {
      Serial.println("PACKET_FAIL frameHdrTimeout");
      Serial.write(NAK_BYTE);
      renderStatus("Packet timeout", "Press A to retry");
      return;
    }

    if (framePacket.type != PACKET_FRAME) {
      Serial.printf("PACKET_FAIL frameType=%u expected=%u\n", static_cast<unsigned>(framePacket.type), static_cast<unsigned>(PACKET_FRAME));
      Serial.write(NAK_BYTE);
      renderStatus("Packet type err", "Press A to retry");
      return;
    }

    if (framePacket.frameLen == 0 || framePacket.frameLen > MAX_FRAME_PAYLOAD || framePacket.audioLen != 0) {
      Serial.printf("PACKET_FAIL frameMeta frameLen=%u audioLen=%u\n", static_cast<unsigned>(framePacket.frameLen), static_cast<unsigned>(framePacket.audioLen));
      Serial.write(NAK_BYTE);
      renderStatus("Frame size err", "Press A to retry");
      return;
    }

    if (framePacket.payloadLen != framePacket.frameLen) {
      Serial.printf("PACKET_FAIL framePayload=%lu frameLen=%u\n",
                    static_cast<unsigned long>(framePacket.payloadLen),
                    static_cast<unsigned>(framePacket.frameLen));
      Serial.write(NAK_BYTE);
      renderStatus("Payload mismatch", "Press A to retry");
      return;
    }

    size_t frameReceived = 0;
    if (!readExact(framePayloadBuffer, framePacket.frameLen, SERIAL_TIMEOUT_MS, &frameReceived)) {
      Serial.printf("PACKET_FAIL frameTimeout got=%lu need=%u\n",
                    static_cast<unsigned long>(frameReceived),
                    static_cast<unsigned>(framePacket.frameLen));
      Serial.write(NAK_BYTE);
      renderStatus("Frame timeout", "Press A to retry");
      return;
    }

    if (!applyXorRleFrame(frameBuffer, framePayloadBuffer, framePacket.frameLen)) {
      Serial.println("PACKET_FAIL frameDecode");
      Serial.write(NAK_BYTE);
      renderStatus("Frame decode err", "Press A to retry");
      return;
    }

    drawMonochromeFrame(frameBuffer);
    Serial.write(ACK_BYTE);

    PacketHeader audioPacket{};
    if (!readExact(reinterpret_cast<uint8_t*>(&audioPacket), sizeof(audioPacket), SERIAL_TIMEOUT_MS)) {
      Serial.println("PACKET_FAIL audioHdrTimeout");
      Serial.write(NAK_BYTE);
      renderStatus("Packet timeout", "Press A to retry");
      return;
    }

    if (audioPacket.type != PACKET_AUDIO) {
      Serial.printf("PACKET_FAIL audioType=%u expected=%u\n", static_cast<unsigned>(audioPacket.type), static_cast<unsigned>(PACKET_AUDIO));
      Serial.write(NAK_BYTE);
      renderStatus("Packet type err", "Press A to retry");
      return;
    }

    if (audioPacket.frameLen != 0 || audioPacket.audioLen > header.maxAudioChunk) {
      Serial.printf("PACKET_FAIL audioMeta frameLen=%u audioLen=%u\n", static_cast<unsigned>(audioPacket.frameLen), static_cast<unsigned>(audioPacket.audioLen));
      Serial.write(NAK_BYTE);
      renderStatus("Audio size err", "Press A to retry");
      return;
    }

    if (audioPacket.payloadLen != audioPacket.audioLen) {
      Serial.printf("PACKET_FAIL audioPayload=%lu audioLen=%u\n",
                    static_cast<unsigned long>(audioPacket.payloadLen),
                    static_cast<unsigned>(audioPacket.audioLen));
      Serial.write(NAK_BYTE);
      renderStatus("Payload mismatch", "Press A to retry");
      return;
    }

    if (audioPacket.audioLen > 0) {
      size_t audioReceived = 0;
      if (!readExact(audioBuffer, audioPacket.audioLen, SERIAL_TIMEOUT_MS, &audioReceived)) {
        Serial.printf("PACKET_FAIL audioTimeout got=%lu need=%u payload=%lu\n",
                      static_cast<unsigned long>(audioReceived),
                      static_cast<unsigned>(audioPacket.audioLen),
                      static_cast<unsigned long>(audioPacket.payloadLen));
        Serial.write(NAK_BYTE);
        renderStatus("Audio timeout", "Press A to retry");
        return;
      }
    }

    playAudioChunk(audioBuffer, audioPacket.audioLen, header.sampleRate);
    Serial.write(ACK_BYTE);

    ++frameIndex;
  }

  renderStatus("Stopped", "Press A to start");
}

}  // namespace

void setup() {
  M5.begin();
  Serial.begin(SERIAL_BAUD);
  Serial.setTimeout(60);
  initAudio();

  M5.Lcd.setRotation(0);
  renderStatus("Bad Apple Player", "Press A to start");
  Serial.println("READY");
}

void loop() {
  M5.update();

  if (M5.BtnA.wasPressed()) {
    stopRequested = false;
    streamArmed = true;
    Serial.println("START");
    renderStatus("Waiting stream...");
    streamPlayback();
    streamArmed = false;
  }

  if (M5.BtnB.wasPressed()) {
    stopRequested = true;
    Serial.println("STOP");
    if (!streamArmed) {
      renderStatus("Stopped", "Press A to start");
    }
  }
}
