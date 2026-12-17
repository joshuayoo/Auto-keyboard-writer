/**
 * Pure ES module for IEEE 802.3 CRC32 and Korean 2-beolsik / ASCII keystroke analysis.
 * Matches firmware/src/keymap.cpp bit-for-bit.
 */

const CRC32_TABLE = (() => {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let b = 0; b < 8; b++) {
      c = (c & 1) ? ((c >>> 1) ^ 0xedb88320) : (c >>> 1);
    }
    table[i] = c >>> 0;
  }
  return table;
})();

export function computeCrc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) {
    c = (c >>> 8) ^ CRC32_TABLE[(c ^ bytes[i]) & 0xff];
  }
  return (c ^ 0xffffffff) >>> 0;
}

const CHO_TABLE = [
  'r', 'R', 's', 'e', 'E', 'f', 'a', 'q', 'Q', 't',
  'T', 'd', 'w', 'W', 'c', 'z', 'x', 'v', 'g',
];

const JUNG_TABLE = [
  'k', 'o', 'i', 'O', 'j', 'p', 'u', 'P', 'h', 'hk',
  'ho', 'hl', 'y', 'n', 'nj', 'np', 'nl', 'b', 'm', 'ml', 'l',
];

const JONG_TABLE = [
  '', 'r', 'R', 'rt', 's', 'sw', 'sg', 'e', 'f', 'fr',
  'fa', 'fq', 'ft', 'fx', 'fv', 'fg', 'a', 'q', 'qt', 't',
  'T', 'd', 'w', 'c', 'z', 'x', 'v', 'g',
];

const COMPAT_CONSONANT = [
  'r', 'R', 'rt', 's', 'sw', 'sg', 'e', 'E', 'f', 'fr',
  'fa', 'fq', 'ft', 'fx', 'fv', 'fg', 'a', 'q', 'Q', 'qt',
  't', 'T', 'd', 'w', 'W', 'c', 'z', 'x', 'v', 'g',
];

export function hangulTo2Beolsik(cp) {
  if (cp >= 0xac00 && cp <= 0xd7a3) {
    const s = cp - 0xac00;
    const cho = Math.floor(s / 588);
    const jung = Math.floor((s % 588) / 28);
    const jong = s % 28;
    return CHO_TABLE[cho] + JUNG_TABLE[jung] + JONG_TABLE[jong];
  }
  if (cp >= 0x3131 && cp <= 0x314e) {
    return COMPAT_CONSONANT[cp - 0x3131];
  }
  if (cp >= 0x314f && cp <= 0x3163) {
    return JUNG_TABLE[cp - 0x314f];
  }
  return '';
}

function isAsciiLetter(cp) {
  return (cp >= 0x41 && cp <= 0x5a) || (cp >= 0x61 && cp <= 0x7a);
}

/**
 * Analyze text to compute exact UTF-8 byte size, character count, keystroke count,
 * IME switch count, and estimated injection duration.
 */
export function analyzeText(text, options = {}) {
  const {
    keyDelayMs = 20,
    keyHoldMs = 10,
    imeMode = 1,
    startInKorean = false,
    imeSettleMs = 60,
  } = options;

  const encoder = new TextEncoder();
  const utf8Bytes = encoder.encode(text);

  let chars = 0;
  let keystrokes = 0;
  let imeSwitches = 0;
  let hasHangul = false;
  let unsupportedCount = 0;
  let inKorean = Boolean(startInKorean);

  for (const ch of text) {
    const cp = ch.codePointAt(0);
    if (cp === 0x0d) continue; // Ignore \r in CRLF
    chars++;

    const jamo = hangulTo2Beolsik(cp);
    if (jamo.length > 0) {
      hasHangul = true;
      if (!inKorean && imeMode !== 0) {
        imeSwitches++;
        keystrokes++;
        inKorean = true;
      }
      keystrokes += jamo.length;
      continue;
    }

    if (cp < 0x80) {
      if (isAsciiLetter(cp) && inKorean && imeMode !== 0) {
        imeSwitches++;
        keystrokes++;
        inKorean = false;
      }
      if (cp === 0x0a || cp === 0x09 || (cp >= 0x20 && cp <= 0x7e)) {
        keystrokes++;
      } else {
        unsupportedCount++;
      }
      continue;
    }

    if (cp === 0x00a0 || (cp >= 0x2018 && cp <= 0x201d) || cp === 0x2013 || cp === 0x2014) {
      keystrokes++;
    } else {
      unsupportedCount++;
    }
  }

  // Restore IME state on completion
  if (inKorean !== Boolean(startInKorean) && imeMode !== 0) {
    imeSwitches++;
    keystrokes++;
  }

  // Account for 14-byte UART frame @ 9600bps (~15ms down + 15ms up = ~30ms floor per keystroke)
  const uartOverheadMs = 30;
  const perKeyMs = Math.max(keyHoldMs + keyDelayMs, 10) + uartOverheadMs;
  const estimatedMs = keystrokes * perKeyMs + imeSwitches * imeSettleMs;

  return {
    bytes: utf8Bytes.length,
    crc32: computeCrc32(utf8Bytes),
    chars,
    keystrokes,
    imeSwitches,
    hasHangul,
    unsupportedCount,
    estimatedSeconds: estimatedMs / 1000,
  };
}
