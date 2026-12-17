#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <HardwareSerial.h>
#endif

// CH9329 UART-to-USB HID Protocol Constants (Datasheet V1.1, Mode 0)
static constexpr uint8_t CH9329_HEAD_0             = 0x57;
static constexpr uint8_t CH9329_HEAD_1             = 0xAB;
static constexpr uint8_t CH9329_CMD_GET_INFO       = 0x01;
static constexpr uint8_t CH9329_CMD_SEND_KB_DATA   = 0x02;
static constexpr uint8_t CH9329_RSP_GET_INFO       = 0x81;
static constexpr size_t  CH9329_KB_PACKET_SIZE     = 14;
static constexpr size_t  CH9329_INFO_REQ_SIZE      = 6;

// USB HID Keyboard Modifier Bitmasks
static constexpr uint8_t HID_MOD_NONE   = 0x00;
static constexpr uint8_t HID_MOD_LCTRL  = 0x01;
static constexpr uint8_t HID_MOD_LSHIFT = 0x02;
static constexpr uint8_t HID_MOD_LALT   = 0x04;
static constexpr uint8_t HID_MOD_LGUI   = 0x08;
static constexpr uint8_t HID_MOD_RCTRL  = 0x10;
static constexpr uint8_t HID_MOD_RSHIFT = 0x20;
static constexpr uint8_t HID_MOD_RALT   = 0x40;
static constexpr uint8_t HID_MOD_RGUI   = 0x80;

// Pure packet helpers (also unit-testable on host)
uint8_t ch9329ComputeChecksum(const uint8_t* data, size_t len);
void ch9329BuildKeyPacket(uint8_t outPacket[CH9329_KB_PACKET_SIZE],
                          uint8_t modifier,
                          uint8_t keycode,
                          uint8_t addr = 0x00);
void ch9329BuildReleasePacket(uint8_t outPacket[CH9329_KB_PACKET_SIZE],
                              uint8_t addr = 0x00);
void ch9329BuildGetInfoPacket(uint8_t outPacket[CH9329_INFO_REQ_SIZE],
                              uint8_t addr = 0x00);

struct Ch9329Info {
    bool responding = false;
    uint8_t version = 0;
    bool usbConnected = false;
    uint8_t ledStatus = 0;  // bit0: NumLock, bit1: CapsLock, bit2: ScrollLock
};

#ifdef ARDUINO
class Ch9329Driver {
public:
    Ch9329Driver(HardwareSerial& serial, uint8_t addr = 0x00);

    void begin(int rxPin, int txPin, uint32_t baud = 9600);

    // Send raw key press / release frames
    void sendKeyDown(uint8_t modifier, uint8_t keycode);
    void releaseAll();

    // Tap a key (press -> holdMs -> release -> delayMs), interruptible via stopFlag
    // Returns true if completed, false if aborted early by stopFlag.
    bool tapKey(uint8_t modifier,
                uint8_t keycode,
                uint16_t holdMs,
                uint16_t delayMs,
                volatile bool* stopFlag);

    // Query CH9329 chip & USB status (works when ESP32 RX is wired to CH9329 TX)
    Ch9329Info queryInfo(uint32_t timeoutMs = 150);

private:
    bool sleepInterruptible(uint32_t ms, volatile bool* stopFlag);

    HardwareSerial& serial_;
    uint8_t addr_;
};
#endif
