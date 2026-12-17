#include "keymap.h"

#include "ch9329.h"

#include <string.h>

// =========================================================================
// IEEE 802.3 CRC32 (matches browser JS implementation)
// =========================================================================
uint32_t updateCrc32(uint32_t crc, const uint8_t* data, size_t len) {
    uint32_t c = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        c ^= data[i];
        for (int b = 0; b < 8; ++b) {
            c = (c & 1u) ? ((c >> 1) ^ 0xEDB88320u) : (c >> 1);
        }
    }
    return c ^ 0xFFFFFFFFu;
}

uint32_t computeCrc32(const uint8_t* data, size_t len) {
    return updateCrc32(0, data, len);
}

// =========================================================================
// UTF-8 Decoder
// =========================================================================
uint32_t nextUtf8Codepoint(const uint8_t* data, size_t len, size_t& offset) {
    if (offset >= len) {
        return 0;
    }

    uint8_t b0 = data[offset++];
    if (b0 < 0x80) {
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && offset < len) {
        uint8_t b1 = data[offset];
        if ((b1 & 0xC0) == 0x80) {
            offset++;
            return ((uint32_t)(b0 & 0x1F) << 6) | (b1 & 0x3F);
        }
    } else if ((b0 & 0xF0) == 0xE0 && (offset + 1) < len) {
        uint8_t b1 = data[offset];
        uint8_t b2 = data[offset + 1];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            offset += 2;
            return ((uint32_t)(b0 & 0x0F) << 12) |
                   ((uint32_t)(b1 & 0x3F) << 6) |
                   (b2 & 0x3F);
        }
    } else if ((b0 & 0xF8) == 0xF0 && (offset + 2) < len) {
        uint8_t b1 = data[offset];
        uint8_t b2 = data[offset + 1];
        uint8_t b3 = data[offset + 2];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            offset += 3;
            return ((uint32_t)(b0 & 0x07) << 18) |
                   ((uint32_t)(b1 & 0x3F) << 12) |
                   ((uint32_t)(b2 & 0x3F) << 6) |
                   (b3 & 0x3F);
        }
    }
    return 0xFFFD;
}

size_t countUtf8Chars(const uint8_t* data, size_t len) {
    size_t offset = 0;
    size_t count = 0;
    while (offset < len) {
        uint32_t cp = nextUtf8Codepoint(data, len, offset);
        if (cp == '\r') {
            continue;
        }
        count++;
    }
    return count;
}

// =========================================================================
// US QWERTY ASCII -> USB HID Usage ID Table
// =========================================================================
bool asciiToHid(char ch, bool shiftEnter, uint8_t& modifier, uint8_t& keycode) {
    modifier = HID_MOD_NONE;
    keycode  = 0x00;

    if (ch >= 'a' && ch <= 'z') {
        keycode = static_cast<uint8_t>(0x04 + (ch - 'a'));
        return true;
    }
    if (ch >= 'A' && ch <= 'Z') {
        modifier = HID_MOD_LSHIFT;
        keycode  = static_cast<uint8_t>(0x04 + (ch - 'A'));
        return true;
    }
    if (ch >= '1' && ch <= '9') {
        keycode = static_cast<uint8_t>(0x1E + (ch - '1'));
        return true;
    }

    switch (ch) {
        case '0':  keycode = 0x27; return true;
        case '\n': modifier = shiftEnter ? HID_MOD_LSHIFT : HID_MOD_NONE; keycode = 0x28; return true;
        case '\t': keycode = 0x2B; return true;
        case ' ':  keycode = 0x2C; return true;

        case '-':  keycode = 0x2D; return true;
        case '_':  modifier = HID_MOD_LSHIFT; keycode = 0x2D; return true;
        case '=':  keycode = 0x2E; return true;
        case '+':  modifier = HID_MOD_LSHIFT; keycode = 0x2E; return true;
        case '[':  keycode = 0x2F; return true;
        case '{':  modifier = HID_MOD_LSHIFT; keycode = 0x2F; return true;
        case ']':  keycode = 0x30; return true;
        case '}':  modifier = HID_MOD_LSHIFT; keycode = 0x30; return true;
        case '\\': keycode = 0x31; return true;
        case '|':  modifier = HID_MOD_LSHIFT; keycode = 0x31; return true;
        case ';':  keycode = 0x33; return true;
        case ':':  modifier = HID_MOD_LSHIFT; keycode = 0x33; return true;
        case '\'': keycode = 0x34; return true;
        case '"':  modifier = HID_MOD_LSHIFT; keycode = 0x34; return true;
        case '`':  keycode = 0x35; return true;
        case '~':  modifier = HID_MOD_LSHIFT; keycode = 0x35; return true;
        case ',':  keycode = 0x36; return true;
        case '<':  modifier = HID_MOD_LSHIFT; keycode = 0x36; return true;
        case '.':  keycode = 0x37; return true;
        case '>':  modifier = HID_MOD_LSHIFT; keycode = 0x37; return true;
        case '/':  keycode = 0x38; return true;
        case '?':  modifier = HID_MOD_LSHIFT; keycode = 0x38; return true;

        case '!':  modifier = HID_MOD_LSHIFT; keycode = 0x1E; return true;
        case '@':  modifier = HID_MOD_LSHIFT; keycode = 0x1F; return true;
        case '#':  modifier = HID_MOD_LSHIFT; keycode = 0x20; return true;
        case '$':  modifier = HID_MOD_LSHIFT; keycode = 0x21; return true;
        case '%':  modifier = HID_MOD_LSHIFT; keycode = 0x22; return true;
        case '^':  modifier = HID_MOD_LSHIFT; keycode = 0x23; return true;
        case '&':  modifier = HID_MOD_LSHIFT; keycode = 0x24; return true;
        case '*':  modifier = HID_MOD_LSHIFT; keycode = 0x25; return true;
        case '(':  modifier = HID_MOD_LSHIFT; keycode = 0x26; return true;
        case ')':  modifier = HID_MOD_LSHIFT; keycode = 0x27; return true;

        default:
            return false;
    }
}

bool imeToggleStroke(ImeToggleMode mode, HidKeyStroke& out) {
    out.extraDelayMs = DEFAULT_IME_DELAY_MS;
    switch (mode) {
        case ImeToggleMode::RIGHT_ALT:
            out.modifier = HID_MOD_RALT;
            out.keycode  = 0x00;
            return true;
        case ImeToggleMode::HANGUL_KEY:
            out.modifier = HID_MOD_NONE;
            out.keycode  = 0x90;  // USB HID Keyboard LANG1 (Hangul/English)
            return true;
        case ImeToggleMode::SHIFT_SPACE:
            out.modifier = HID_MOD_LSHIFT;
            out.keycode  = 0x2C;
            return true;
        case ImeToggleMode::CTRL_SPACE:
            out.modifier = HID_MOD_LCTRL;
            out.keycode  = 0x2C;
            return true;
        case ImeToggleMode::CAPS_LOCK:
            out.modifier = HID_MOD_NONE;
            out.keycode  = 0x39;
            return true;
        case ImeToggleMode::NONE:
        default:
            return false;
    }
}

// =========================================================================
// Korean Hangul -> Standard 2-Beolsik (두벌식) QWERTY Sequence
// =========================================================================
static const char* const CHO_TABLE[19] = {
    "r",  // ㄱ
    "R",  // ㄲ
    "s",  // ㄴ
    "e",  // ㄷ
    "E",  // ㄸ
    "f",  // ㄹ
    "a",  // ㅁ
    "q",  // ㅂ
    "Q",  // ㅃ
    "t",  // ㅅ
    "T",  // ㅆ
    "d",  // ㅇ
    "w",  // ㅈ
    "W",  // ㅉ
    "c",  // ㅊ
    "z",  // ㅋ
    "x",  // ㅌ
    "v",  // ㅍ
    "g",  // ㅎ
};

static const char* const JUNG_TABLE[21] = {
    "k",   // ㅏ
    "o",   // ㅐ
    "i",   // ㅑ
    "O",   // ㅒ
    "j",   // ㅓ
    "p",   // ㅔ
    "u",   // ㅕ
    "P",   // ㅖ
    "h",   // ㅗ
    "hk",  // ㅘ
    "ho",  // ㅙ
    "hl",  // ㅚ
    "y",   // ㅛ
    "n",   // ㅜ
    "nj",  // ㅝ
    "np",  // ㅞ
    "nl",  // ㅟ
    "b",   // ㅠ
    "m",   // ㅡ
    "ml",  // ㅢ
    "l",   // ㅣ
};

static const char* const JONG_TABLE[28] = {
    "",    // (none)
    "r",   // ㄱ
    "R",   // ㄲ
    "rt",  // ㄳ
    "s",   // ㄴ
    "sw",  // ㄵ
    "sg",  // ㄶ
    "e",   // ㄷ
    "f",   // ㄹ
    "fr",  // ㄺ
    "fa",  // ㄻ
    "fq",  // ㄼ
    "ft",  // ㄽ
    "fx",  // ㄾ
    "fv",  // ㄿ
    "fg",  // ㅀ
    "a",   // ㅁ
    "q",   // ㅂ
    "qt",  // ㅄ
    "t",   // ㅅ
    "T",   // ㅆ
    "d",   // ㅇ
    "w",   // ㅈ
    "c",   // ㅊ
    "z",   // ㅋ
    "x",   // ㅌ
    "v",   // ㅍ
    "g",   // ㅎ
};

// Hangul Compatibility Jamo Consonants (U+3131..U+314E)
static const char* const COMPAT_CONSONANT[30] = {
    "r",  "R",  "rt", "s",  "sw", "sg", "e",  "E",  "f",  "fr",
    "fa", "fq", "ft", "fx", "fv", "fg", "a",  "q",  "Q",  "qt",
    "t",  "T",  "d",  "w",  "W",  "c",  "z",  "x",  "v",  "g",
};

static size_t appendStr(char* dst, size_t pos, size_t maxLen, const char* src) {
    while (*src && pos < maxLen) {
        dst[pos++] = *src++;
    }
    return pos;
}

size_t hangulTo2Beolsik(uint32_t cp, char outBuf[8]) {
    size_t pos = 0;

    // Precomposed Hangul syllables: 가 (0xAC00) .. 힣 (0xD7A3)
    if (cp >= 0xAC00 && cp <= 0xD7A3) {
        uint32_t s = cp - 0xAC00;
        uint32_t cho  = s / 588;
        uint32_t jung = (s % 588) / 28;
        uint32_t jong = s % 28;
        pos = appendStr(outBuf, pos, 7, CHO_TABLE[cho]);
        pos = appendStr(outBuf, pos, 7, JUNG_TABLE[jung]);
        pos = appendStr(outBuf, pos, 7, JONG_TABLE[jong]);
        outBuf[pos] = '\0';
        return pos;
    }

    // Compatibility Jamo Consonants: ㄱ (0x3131) .. ㅎ (0x314E)
    if (cp >= 0x3131 && cp <= 0x314E) {
        pos = appendStr(outBuf, pos, 7, COMPAT_CONSONANT[cp - 0x3131]);
        outBuf[pos] = '\0';
        return pos;
    }

    // Compatibility Jamo Vowels: ㅏ (0x314F) .. ㅣ (0x3163)
    if (cp >= 0x314F && cp <= 0x3163) {
        pos = appendStr(outBuf, pos, 7, JUNG_TABLE[cp - 0x314F]);
        outBuf[pos] = '\0';
        return pos;
    }

    outBuf[0] = '\0';
    return 0;
}

// =========================================================================
// Stream UTF-8 Text -> HID Keystroke Sequence
// =========================================================================
static bool isAsciiLetter(uint32_t cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z');
}

bool emitUtf8TextKeystrokes(const uint8_t* data,
                            size_t len,
                            const TypingConfig& cfg,
                            KeystrokeCallback cb,
                            void* ctx) {
    if (!cb) return false;

    bool inKorean = cfg.startInKorean;
    size_t offset = 0;
    size_t charIdx = 0;

    while (offset < len) {
        uint32_t cp = nextUtf8Codepoint(data, len, offset);
        if (cp == '\r') {
            continue;  // Normalize CRLF -> LF
        }
        charIdx++;

        char jamoKeys[8];
        size_t jamoLen = hangulTo2Beolsik(cp, jamoKeys);
        if (jamoLen > 0) {
            if (!inKorean && cfg.imeMode != ImeToggleMode::NONE) {
                HidKeyStroke toggle{};
                if (imeToggleStroke(cfg.imeMode, toggle)) {
                    if (!cb(toggle, charIdx, ctx)) return false;
                    inKorean = true;
                }
            }
            for (size_t i = 0; i < jamoLen; ++i) {
                HidKeyStroke s{};
                if (asciiToHid(jamoKeys[i], false, s.modifier, s.keycode)) {
                    s.extraDelayMs = 0;
                    if (!cb(s, charIdx, ctx)) return false;
                }
            }
            continue;
        }

        if (cp < 0x80) {
            if (isAsciiLetter(cp) && inKorean && cfg.imeMode != ImeToggleMode::NONE) {
                HidKeyStroke toggle{};
                if (imeToggleStroke(cfg.imeMode, toggle)) {
                    if (!cb(toggle, charIdx, ctx)) return false;
                    inKorean = false;
                }
            }
            HidKeyStroke s{};
            if (asciiToHid(static_cast<char>(cp), cfg.shiftEnterForNewline, s.modifier, s.keycode)) {
                s.extraDelayMs = 0;
                if (!cb(s, charIdx, ctx)) return false;
            }
            continue;
        }

        // Non-ASCII, non-Hangul punctuation normalization (smart quotes, em-dash, NBSP)
        char fallback = 0;
        switch (cp) {
            case 0x00A0: fallback = ' '; break;   // NBSP
            case 0x2018:
            case 0x2019: fallback = '\''; break;  // Smart single quotes
            case 0x201C:
            case 0x201D: fallback = '"'; break;   // Smart double quotes
            case 0x2013:
            case 0x2014: fallback = '-'; break;   // En/Em dash
            default: break;
        }
        if (fallback != 0) {
            HidKeyStroke s{};
            if (asciiToHid(fallback, false, s.modifier, s.keycode)) {
                s.extraDelayMs = 0;
                if (!cb(s, charIdx, ctx)) return false;
            }
        }
    }

    // Restore target OS IME state back to initial assumption so repeated runs stay synced
    if (inKorean != cfg.startInKorean && cfg.imeMode != ImeToggleMode::NONE) {
        HidKeyStroke toggle{};
        if (imeToggleStroke(cfg.imeMode, toggle)) {
            if (!cb(toggle, charIdx, ctx)) return false;
        }
    }

    return true;
}
