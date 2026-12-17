#include "ch9329.h"

#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#endif

uint8_t ch9329ComputeChecksum(const uint8_t* data, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; ++i) {
        sum += data[i];
    }
    return static_cast<uint8_t>(sum & 0xFF);
}

void ch9329BuildKeyPacket(uint8_t outPacket[CH9329_KB_PACKET_SIZE],
                          uint8_t modifier,
                          uint8_t keycode,
                          uint8_t addr) {
    outPacket[0]  = CH9329_HEAD_0;
    outPacket[1]  = CH9329_HEAD_1;
    outPacket[2]  = addr;
    outPacket[3]  = CH9329_CMD_SEND_KB_DATA;
    outPacket[4]  = 0x08;  // Standard 8-byte USB HID keyboard report
    outPacket[5]  = modifier;
    outPacket[6]  = 0x00;  // Reserved
    outPacket[7]  = keycode;
    outPacket[8]  = 0x00;
    outPacket[9]  = 0x00;
    outPacket[10] = 0x00;
    outPacket[11] = 0x00;
    outPacket[12] = 0x00;
    outPacket[13] = ch9329ComputeChecksum(outPacket, CH9329_KB_PACKET_SIZE - 1);
}

void ch9329BuildReleasePacket(uint8_t outPacket[CH9329_KB_PACKET_SIZE],
                              uint8_t addr) {
    ch9329BuildKeyPacket(outPacket, HID_MOD_NONE, 0x00, addr);
}

void ch9329BuildGetInfoPacket(uint8_t outPacket[CH9329_INFO_REQ_SIZE],
                              uint8_t addr) {
    outPacket[0] = CH9329_HEAD_0;
    outPacket[1] = CH9329_HEAD_1;
    outPacket[2] = addr;
    outPacket[3] = CH9329_CMD_GET_INFO;
    outPacket[4] = 0x00;
    outPacket[5] = ch9329ComputeChecksum(outPacket, CH9329_INFO_REQ_SIZE - 1);
}

#ifdef ARDUINO

Ch9329Driver::Ch9329Driver(HardwareSerial& serial, uint8_t addr)
    : serial_(serial), addr_(addr) {}

void Ch9329Driver::begin(int rxPin, int txPin, uint32_t baud) {
    serial_.begin(baud, SERIAL_8N1, rxPin, txPin);
    delay(20);
    // Drain stale bytes
    while (serial_.available()) {
        serial_.read();
    }
}

void Ch9329Driver::sendKeyDown(uint8_t modifier, uint8_t keycode) {
    uint8_t pkt[CH9329_KB_PACKET_SIZE];
    ch9329BuildKeyPacket(pkt, modifier, keycode, addr_);
    serial_.write(pkt, sizeof(pkt));
    serial_.flush();
}

void Ch9329Driver::releaseAll() {
    uint8_t pkt[CH9329_KB_PACKET_SIZE];
    ch9329BuildReleasePacket(pkt, addr_);
    serial_.write(pkt, sizeof(pkt));
    serial_.flush();
}

bool Ch9329Driver::sleepInterruptible(uint32_t ms, volatile bool* stopFlag) {
    uint32_t start = millis();
    while ((millis() - start) < ms) {
        if (stopFlag && *stopFlag) {
            return false;
        }
        uint32_t remain = ms - (millis() - start);
        delay(remain > 5 ? 5 : remain);
    }
    return !(stopFlag && *stopFlag);
}

bool Ch9329Driver::tapKey(uint8_t modifier,
                          uint8_t keycode,
                          uint16_t holdMs,
                          uint16_t delayMs,
                          volatile bool* stopFlag) {
    if (stopFlag && *stopFlag) {
        return false;
    }

    sendKeyDown(modifier, keycode);
    bool ok = sleepInterruptible(holdMs, stopFlag);
    releaseAll();
    if (!ok) {
        return false;
    }

    return sleepInterruptible(delayMs, stopFlag);
}

Ch9329Info Ch9329Driver::queryInfo(uint32_t timeoutMs) {
    Ch9329Info info;
    while (serial_.available()) {
        serial_.read();
    }

    uint8_t req[CH9329_INFO_REQ_SIZE];
    ch9329BuildGetInfoPacket(req, addr_);
    serial_.write(req, sizeof(req));
    serial_.flush();

    uint8_t buf[24];
    size_t pos = 0;
    uint32_t start = millis();

    while ((millis() - start) < timeoutMs && pos < sizeof(buf)) {
        if (serial_.available()) {
            uint8_t b = static_cast<uint8_t>(serial_.read());
            // Sync on frame header 0x57 0xAB
            if (pos == 0 && b != CH9329_HEAD_0) continue;
            if (pos == 1 && b != CH9329_HEAD_1) {
                pos = (b == CH9329_HEAD_0) ? 1 : 0;
                continue;
            }
            buf[pos++] = b;
            // Once we have header + addr + cmd + len (5 bytes), check full packet length
            if (pos >= 5) {
                size_t expected = static_cast<size_t>(5) + buf[4] + 1;
                if (expected > sizeof(buf)) {
                    break;
                }
                if (pos == expected) {
                    uint8_t calc = ch9329ComputeChecksum(buf, expected - 1);
                    if (calc == buf[expected - 1] && buf[3] == CH9329_RSP_GET_INFO && buf[4] >= 3) {
                        info.responding   = true;
                        info.version      = buf[5];
                        info.usbConnected = (buf[6] != 0);
                        info.ledStatus    = buf[7];
                    }
                    break;
                }
            }
        } else {
            delay(2);
        }
    }

    return info;
}

#endif
