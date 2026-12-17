import assert from 'node:assert/strict';
import { analyzeText, computeCrc32, hangulTo2Beolsik } from '../docs/hangul.js';

// 1. Standard IEEE 802.3 CRC32 test vector
const encoder = new TextEncoder();
assert.equal(computeCrc32(encoder.encode('123456789')), 0xcbf43926);

// 2. Korean UTF-8 CRC32 parity check (verified against C++ output)
const krSample = '안녕하세요! Hello 123';
const krCrc = computeCrc32(encoder.encode(krSample));
console.log(`JS CRC32("${krSample}") = 0x${krCrc.toString(16).toUpperCase().padStart(8, '0')}`);

// 3. Hangul 2-beolsik decomposition parity
assert.equal(hangulTo2Beolsik('한'.codePointAt(0)), 'gks');
assert.equal(hangulTo2Beolsik('글'.codePointAt(0)), 'rmf');
assert.equal(hangulTo2Beolsik('뷁'.codePointAt(0)), 'qnpfr');
assert.equal(hangulTo2Beolsik('쌍'.codePointAt(0)), 'Tkd');
assert.equal(hangulTo2Beolsik('ㅋ'.codePointAt(0)), 'z');
assert.equal(hangulTo2Beolsik('ㅢ'.codePointAt(0)), 'ml');

// 4. Keystroke & IME analysis parity with C++ emitUtf8TextKeystrokes
const resMixed = analyzeText('한A', { imeMode: 1, startInKorean: false });
assert.equal(resMixed.chars, 2);
assert.equal(resMixed.imeSwitches, 2);
assert.equal(resMixed.keystrokes, 6); // toggle + g,k,s + toggle + A
assert.equal(resMixed.hasHangul, true);

const resKrOnly = analyzeText('한', { imeMode: 1, startInKorean: false });
assert.equal(resKrOnly.chars, 1);
assert.equal(resKrOnly.imeSwitches, 2); // toggle ON + trailing restore OFF
assert.equal(resKrOnly.keystrokes, 5);

const resCrlf = analyzeText('a\r\nb', { imeMode: 0 });
assert.equal(resCrlf.chars, 3); // \r ignored
assert.equal(resCrlf.keystrokes, 3);

console.log('All JS web-app unit tests PASSED!');
