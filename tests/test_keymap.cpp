#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "ch9329.h"
#include "keymap.h"

namespace {

void testCh9329Packets() {
    // 1. Key 'a' press packet: 57 AB 00 02 08 00 00 04 00 00 00 00 00 10
    uint8_t pkt[CH9329_KB_PACKET_SIZE];
    ch9329BuildKeyPacket(pkt, HID_MOD_NONE, 0x04, 0x00);
    assert(pkt[0] == 0x57);
    assert(pkt[1] == 0xAB);
    assert(pkt[2] == 0x00);
    assert(pkt[3] == 0x02);
    assert(pkt[4] == 0x08);
    assert(pkt[5] == 0x00);
    assert(pkt[6] == 0x00);
    assert(pkt[7] == 0x04);
    assert(pkt[13] == 0x10);

    // 2. Release-all packet: 57 AB 00 02 08 00*8 0C
    ch9329BuildReleasePacket(pkt, 0x00);
    assert(pkt[5] == 0x00);
    assert(pkt[7] == 0x00);
    assert(pkt[13] == 0x0C);

    // 3. GetInfo request packet: 57 AB 00 01 00 03
    uint8_t infoPkt[CH9329_INFO_REQ_SIZE];
    ch9329BuildGetInfoPacket(infoPkt, 0x00);
    assert(infoPkt[0] == 0x57);
    assert(infoPkt[1] == 0xAB);
    assert(infoPkt[3] == 0x01);
    assert(infoPkt[4] == 0x00);
    assert(infoPkt[5] == 0x03);
}

void testCrc32StandardVector() {
    // IEEE 802.3 CRC32("123456789") == 0xCBF43926
    const char* vec = "123456789";
    uint32_t crc = computeCrc32(reinterpret_cast<const uint8_t*>(vec), strlen(vec));
    assert(crc == 0xCBF43926u);

    // Korean UTF-8 sample
    const char* kr = "안녕하세요! Hello 123";
    uint32_t krCrc = computeCrc32(reinterpret_cast<const uint8_t*>(kr), strlen(kr));
    printf("CRC32(\"%s\") = 0x%08X\n", kr, krCrc);
    assert(krCrc != 0);
}

void testHangulDecomposition() {
    char buf[8];
    // '한' (0xD55C) -> ㅎ(g) + ㅏ(k) + ㄴ(s) = "gks"
    assert(hangulTo2Beolsik(0xD55C, buf) == 3);
    assert(strcmp(buf, "gks") == 0);

    // '글' (0xAE00) -> ㄱ(r) + ㅡ(m) + ㄹ(f) = "rmf"
    assert(hangulTo2Beolsik(0xAE00, buf) == 3);
    assert(strcmp(buf, "rmf") == 0);

    // '뷁' (0xBDC1) -> ㅂ(q) + ㅞ(np) + ㄺ(fr) = "qnpfr"
    assert(hangulTo2Beolsik(0xBDC1, buf) == 5);
    assert(strcmp(buf, "qnpfr") == 0);

    // '쌍' (0xC30D) -> ㅆ(T) + ㅏ(k) + ㅇ(d) = "Tkd"
    assert(hangulTo2Beolsik(0xC30D, buf) == 3);
    assert(strcmp(buf, "Tkd") == 0);

    // Compatibility jamo 'ㅋ' (0x314B) -> "z"
    assert(hangulTo2Beolsik(0x314B, buf) == 1);
    assert(strcmp(buf, "z") == 0);

    // Compatibility jamo 'ㅢ' (0x3162) -> "ml"
    assert(hangulTo2Beolsik(0x3162, buf) == 2);
    assert(strcmp(buf, "ml") == 0);
}

void testEmitSequenceAndAbort() {
    const std::string text = "한A";
    TypingConfig cfg;
    cfg.imeMode = ImeToggleMode::RIGHT_ALT;
    cfg.startInKorean = false;

    std::vector<HidKeyStroke> strokes;
    auto collect = [](const HidKeyStroke& s, size_t /*charIdx*/, void* ctx) -> bool {
        auto* vec = static_cast<std::vector<HidKeyStroke>*>(ctx);
        vec->push_back(s);
        return true;
    };

    bool ok = emitUtf8TextKeystrokes(
        reinterpret_cast<const uint8_t*>(text.data()),
        text.size(),
        cfg,
        collect,
        &strokes);
    assert(ok);
    // Expected:
    // 0: IME toggle (Right Alt) -> Korean ON
    // 1: 'g' (0x0A), 2: 'k' (0x0E), 3: 's' (0x16)
    // 4: IME toggle (Right Alt) -> Korean OFF (for 'A')
    // 5: 'A' (LSHIFT + 0x04)
    // (already back in English == startInKorean, so no trailing toggle!)
    assert(strokes.size() == 6);
    assert(strokes[0].modifier == HID_MOD_RALT && strokes[0].keycode == 0x00);
    assert(strokes[1].modifier == 0x00 && strokes[1].keycode == 0x0A);  // g
    assert(strokes[2].modifier == 0x00 && strokes[2].keycode == 0x0E);  // k
    assert(strokes[3].modifier == 0x00 && strokes[3].keycode == 0x16);  // s
    assert(strokes[4].modifier == HID_MOD_RALT && strokes[4].keycode == 0x00);
    assert(strokes[5].modifier == HID_MOD_LSHIFT && strokes[5].keycode == 0x04);  // A

    // Test immediate abort (simulating Bottom STOP button after 2 keystrokes)
    struct AbortState { int count = 0; } abortState;
    auto abortAt2 = [](const HidKeyStroke& /*s*/, size_t /*charIdx*/, void* ctx) -> bool {
        auto* st = static_cast<AbortState*>(ctx);
        return (++st->count) < 2;
    };
    bool abortedOk = emitUtf8TextKeystrokes(
        reinterpret_cast<const uint8_t*>(text.data()),
        text.size(),
        cfg,
        abortAt2,
        &abortState);
    assert(!abortedOk);
    assert(abortState.count == 2);

    // Test Korean-only restores IME back to English at end
    const std::string krOnly = "한";
    strokes.clear();
    ok = emitUtf8TextKeystrokes(
        reinterpret_cast<const uint8_t*>(krOnly.data()),
        krOnly.size(),
        cfg,
        collect,
        &strokes);
    assert(ok);
    assert(strokes.size() == 5);  // Toggle ON + g, k, s + Toggle OFF
    assert(strokes[4].modifier == HID_MOD_RALT);
}

}  // namespace

int main() {
    testCh9329Packets();
    testCrc32StandardVector();
    testHangulDecomposition();
    testEmitSequenceAndAbort();
    printf("All C++ firmware unit tests PASSED!\n");
    return 0;
}
