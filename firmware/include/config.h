#pragma once

#include <stdint.h>

// =========================================================================
// Waveshare ESP32-S3-ePaper-1.54 Verified Pinout
// Reference: https://docs.waveshare.com/ESP32-S3-ePaper-1.54
// =========================================================================

// --- E-Paper 1.54" B/W (200x200, SSD1681 / GxEPD2_154_D67) ---
#define PIN_EPD_PWR      6   // EPD3V3_EN (Active LOW: LOW = Power ON)
#define PIN_EPD_BUSY     8
#define PIN_EPD_RST      9
#define PIN_EPD_DC       10
#define PIN_EPD_CS       11
#define PIN_EPD_SCK      12
#define PIN_EPD_MOSI     13

// --- Power & Battery Management ---
#define PIN_BAT_ADC      4   // Battery voltage ADC (1:2 voltage divider)
#define PIN_BAT_CTRL     17  // Battery power latch (MUST be HIGH on boot!)
#define PIN_AUDIO_PWR    42  // Audio codec/PA rail (Active LOW -> keep HIGH to save power)

// --- Onboard Side Physical Buttons (Active LOW with internal pull-up) ---
#define PIN_BTN_BOOT     0   // BOOT button
#define PIN_BTN_PWR      18  // PWR button

// Default button role mapping:
//   0 = TOP: BOOT (GPIO0, Start Injection), BOTTOM: PWR (GPIO18, Stop Injection)
//   1 = TOP: PWR (GPIO18, Start Injection), BOTTOM: BOOT (GPIO0, Stop Injection)
// Can also be toggled at runtime via the GitHub Pages Web UI (saved in NVS).
#ifndef DEFAULT_SWAP_BUTTONS
#define DEFAULT_SWAP_BUTTONS 0
#endif

// --- CH9329 UART Interface (2x6 2.54mm Expansion Header) ---
// Connect:
//   ESP32 IO43 (TXD) -> CH9329 RXD
//   ESP32 IO44 (RXD) -> CH9329 TXD (optional, enables USB/CapsLock status check)
//   ESP32 GND        -> CH9329 GND
// WARNING: Do NOT connect ESP32 5V/VSYS to CH9329 VCC if CH9329 is plugged
//          into a host PC USB port while ESP32 is on USB/battery!
#define PIN_CH9329_TX    43
#define PIN_CH9329_RX    44
#define CH9329_BAUD_RATE 9600
#define CH9329_ADDR      0x00

// =========================================================================
// BLE GATT Service Configuration
// =========================================================================
#define BLE_DEVICE_NAME       "AutoKB-ePaper"
#define BLE_SERVICE_UUID      "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define BLE_CHAR_RX_UUID      "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define BLE_CHAR_TX_UUID      "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

// BLE Rx Opcodes
enum BleOpcode : uint8_t {
    OP_BEGIN   = 0x01,  // Payload: UTF-8 JSON metadata {len, crc, delay, hold, ime, startKr, enterMode}
    OP_CHUNK   = 0x02,  // Payload: [seq_lo, seq_hi, utf8_bytes...]
    OP_END     = 0x03,  // Payload: empty -> verify len & CRC32
    OP_CONTROL = 0x04,  // Payload: [ControlCmd]
};

enum ControlCmd : uint8_t {
    CTRL_START         = 0x01,
    CTRL_STOP          = 0x02,
    CTRL_CLEAR         = 0x03,  // Clear all saved presets
    CTRL_STATUS        = 0x04,
    CTRL_PING_CH9329   = 0x05,
    CTRL_TOGGLE_SWAP   = 0x06,
    CTRL_LIST_PRESETS  = 0x07,  // Stream saved preset metadata over BLE notify
    CTRL_SELECT_PRESET = 0x08,  // Payload: [CTRL_SELECT_PRESET, presetId]
    CTRL_DELETE_PRESET = 0x09,  // Payload: [CTRL_DELETE_PRESET, presetId]
    CTRL_NEXT_PRESET   = 0x0A,  // Cycle to next saved preset
};

// =========================================================================
// Injection & Persistent Preset Storage Limits
// =========================================================================
#define MAX_PAYLOAD_BYTES     65536   // 64 KB max text per preset
#define MAX_PRESETS           16      // Max saved presets in internal LittleFS
#define MAX_TITLE_BYTES       40      // Max UTF-8 bytes for preset title
#define DEFAULT_KEY_DELAY_MS  20      // Pause after key release
#define DEFAULT_KEY_HOLD_MS   10      // Hold duration while key is pressed
#define DEFAULT_IME_DELAY_MS  60      // Extra settle delay after Hangul/Eng toggle
#define BTN_DEBOUNCE_MS       45
#define PWR_LONG_PRESS_MS     3500    // Hold PWR for 3.5s while idle to power off battery

// =========================================================================
// Application States
// =========================================================================
enum class AppState : uint8_t {
    IDLE = 0,      // No payload loaded
    RECEIVING,     // Receiving BLE chunks
    READY,         // Payload loaded, waiting for Top button
    INJECTING,     // Actively typing via CH9329
    STOPPED,       // Stopped by Bottom button (or web command)
    DONE,          // Completed full payload injection
    ERROR,         // Transfer/CRC error
};

// Korean IME Toggle Key Modes
enum class ImeToggleMode : uint8_t {
    NONE        = 0,  // Do not send IME toggle (ASCII only or manual)
    RIGHT_ALT   = 1,  // Windows Korean IME (Right Alt, mod 0x40)
    HANGUL_KEY  = 2,  // Windows 103/106 Keyboard Hangul/LANG1 key (HID 0x90)
    SHIFT_SPACE = 3,  // Shift + Space
    CTRL_SPACE  = 4,  // macOS / Linux Ctrl + Space
    CAPS_LOCK   = 5,  // macOS Caps Lock Hangul switch
};

struct TypingConfig {
    uint16_t keyDelayMs = DEFAULT_KEY_DELAY_MS;
    uint16_t keyHoldMs  = DEFAULT_KEY_HOLD_MS;
    ImeToggleMode imeMode = ImeToggleMode::RIGHT_ALT;
    bool startInKorean = false;
    bool shiftEnterForNewline = false;
};
