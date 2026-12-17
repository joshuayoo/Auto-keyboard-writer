#pragma once

#include <stddef.h>
#include <stdint.h>

#include "config.h"

struct HidKeyStroke {
    uint8_t modifier;
    uint8_t keycode;
    uint16_t extraDelayMs;  // Extra settle delay after release (e.g. IME toggle)
};

// Standard IEEE 802.3 CRC32 (matches Web Bluetooth JS implementation)
uint32_t computeCrc32(const uint8_t* data, size_t len);
uint32_t updateCrc32(uint32_t crc, const uint8_t* data, size_t len);

// Decode next UTF-8 codepoint starting at data[offset]; advances offset.
// Returns 0xFFFD on malformed sequence.
uint32_t nextUtf8Codepoint(const uint8_t* data, size_t len, size_t& offset);

// Count total UTF-8 characters (ignoring '\r' in CRLF pairs)
size_t countUtf8Chars(const uint8_t* data, size_t len);

// Map a single ASCII character to USB HID (modifier, keycode).
// Returns false if unmapped (e.g. control chars other than \n and \t).
bool asciiToHid(char ch, bool shiftEnter, uint8_t& modifier, uint8_t& keycode);

// Map ImeToggleMode to a USB HID keystroke. Returns false if ImeToggleMode::NONE.
bool imeToggleStroke(ImeToggleMode mode, HidKeyStroke& out);

// Expand a Hangul syllable (0xAC00..0xD7A3) or compatibility jamo (0x3131..0x3163)
// into 2-beolsik QWERTY ASCII characters (e.g. '한' -> "gks").
// Returns number of ASCII chars written into outBuf (max 6), or 0 if not Hangul.
size_t hangulTo2Beolsik(uint32_t codepoint, char outBuf[8]);

// Callback invoked for each HID keystroke during injection.
// charIndex: 1-based UTF-8 character index currently being typed.
// Return false from callback to abort immediately (e.g. Bottom STOP button pressed).
using KeystrokeCallback = bool (*)(const HidKeyStroke& stroke, size_t charIndex, void* ctx);

// Stream a UTF-8 buffer into a sequence of HID keystrokes with automatic Korean/English
// IME switching. Returns true if completed all characters, false if aborted by callback.
bool emitUtf8TextKeystrokes(const uint8_t* data,
                            size_t len,
                            const TypingConfig& cfg,
                            KeystrokeCallback cb,
                            void* ctx);
