/**
 * Web Bluetooth GATT Client for uploading & managing .txt presets on
 * Waveshare ESP32-S3-ePaper-1.54 (on-demand BLE activated via TOP button hold).
 */
import { computeCrc32 } from './hangul.js';

export const BLE_SERVICE_UUID = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
export const BLE_CHAR_RX_UUID = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';
export const BLE_CHAR_TX_UUID = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';

export const OP_BEGIN   = 0x01;
export const OP_CHUNK   = 0x02;
export const OP_END     = 0x03;
export const OP_CONTROL = 0x04;

export const CTRL_CLEAR         = 0x03;
export const CTRL_LIST_PRESETS  = 0x07;
export const CTRL_SELECT_PRESET = 0x08;
export const CTRL_DELETE_PRESET = 0x09;

export const MAX_PAYLOAD_BYTES = 65536;
export const MAX_PRESETS = 16;
const CHUNK_DATA_BYTES = 128;

export class AutoKeyboardBleClient {
  constructor({ onPresets, onAck, onConnectionChange }) {
    this.onPresets = onPresets || (() => {});
    this.onAck = onAck || (() => {});
    this.onConnectionChange = onConnectionChange || (() => {});

    this.device = null;
    this.server = null;
    this.rxChar = null;
    this.txChar = null;
    this.decoder = new TextDecoder();
    this.encoder = new TextEncoder();

    this._pendingPresetList = [];
    this._receivingPresetList = false;

    this._handleDisconnect = this._handleDisconnect.bind(this);
    this._handleNotify = this._handleNotify.bind(this);
  }

  static isSupported() {
    return typeof navigator !== 'undefined' && Boolean(navigator.bluetooth);
  }

  get isConnected() {
    return Boolean(this.device && this.device.gatt && this.device.gatt.connected && this.rxChar);
  }

  get deviceName() {
    return this.device?.name || '';
  }

  async connect() {
    if (!AutoKeyboardBleClient.isSupported()) {
      throw new Error('이 브라우저는 Web Bluetooth를 지원하지 않습니다. Chrome 또는 Edge를 사용해 주세요.');
    }

    const device = await navigator.bluetooth.requestDevice({
      filters: [
        { services: [BLE_SERVICE_UUID] },
        { namePrefix: 'AutoKB' },
      ],
      optionalServices: [BLE_SERVICE_UUID],
    });

    this.device = device;
    this.device.removeEventListener('gattserverdisconnected', this._handleDisconnect);
    this.device.addEventListener('gattserverdisconnected', this._handleDisconnect);

    this.server = await device.gatt.connect();
    const service = await this.server.getPrimaryService(BLE_SERVICE_UUID);

    this.rxChar = await service.getCharacteristic(BLE_CHAR_RX_UUID);
    this.txChar = await service.getCharacteristic(BLE_CHAR_TX_UUID);

    await this.txChar.startNotifications();
    this.txChar.removeEventListener('characteristicvaluechanged', this._handleNotify);
    this.txChar.addEventListener('characteristicvaluechanged', this._handleNotify);

    this.onConnectionChange(true, this.deviceName);
    await this.requestPresetList();
  }

  async disconnect() {
    if (this.device && this.device.gatt && this.device.gatt.connected) {
      this.device.gatt.disconnect();
    } else {
      this._handleDisconnect();
    }
  }

  _handleDisconnect() {
    this.rxChar = null;
    this.txChar = null;
    this.server = null;
    this._pendingPresetList = [];
    this._receivingPresetList = false;
    this.onConnectionChange(false, '');
  }

  _handleNotify(event) {
    const raw = this.decoder.decode(event.target.value);
    try {
      const parsed = JSON.parse(raw);
      if (parsed.t === 'pl_start') {
        this._pendingPresetList = [];
        this._receivingPresetList = true;
        return;
      }
      if (parsed.t === 'pl_item') {
        if (this._receivingPresetList) {
          this._pendingPresetList.push(parsed);
        }
        return;
      }
      if (parsed.t === 'pl_end') {
        this._receivingPresetList = false;
        this.onPresets(this._pendingPresetList.slice(), parsed.activeId || 0);
        return;
      }
      if (parsed.t === 'ack') {
        this.onAck(Boolean(parsed.ok), parsed.msg || '');
      }
    } catch {
      // Ignore malformed notify
    }
  }

  async _writePacket(uint8Array) {
    if (!this.isConnected) {
      throw new Error('기기가 연결되어 있지 않습니다.');
    }
    if (typeof this.rxChar.writeValueWithResponse === 'function') {
      await this.rxChar.writeValueWithResponse(uint8Array);
    } else {
      await this.rxChar.writeValue(uint8Array);
    }
  }

  async sendControl(cmdByte, argByte = null) {
    const pkt = argByte === null
      ? new Uint8Array([OP_CONTROL, cmdByte])
      : new Uint8Array([OP_CONTROL, cmdByte, argByte & 0xff]);
    await this._writePacket(pkt);
  }

  async requestPresetList() {
    await this.sendControl(CTRL_LIST_PRESETS);
  }

  async selectPreset(id) {
    await this.sendControl(CTRL_SELECT_PRESET, id);
  }

  async deletePreset(id) {
    await this.sendControl(CTRL_DELETE_PRESET, id);
  }

  async clearAllPresets() {
    await this.sendControl(CTRL_CLEAR);
  }

  async sendTextPayload(text, options, onProgress) {
    if (!this.isConnected) {
      throw new Error('먼저 ESP32-S3 기기를 연결해 주세요.');
    }

    const bytes = this.encoder.encode(text);
    if (bytes.length === 0) {
      throw new Error('전송할 텍스트가 비어 있습니다.');
    }
    if (bytes.length > MAX_PAYLOAD_BYTES) {
      throw new Error(`텍스트 용량(${bytes.length}B)이 최대 한도(${MAX_PAYLOAD_BYTES}B)를 초과했습니다.`);
    }

    let title = String(options.title || '').trim();
    while (this.encoder.encode(title).length > 40) {
      title = title.slice(0, -1);
    }

    const crc = computeCrc32(bytes);
    const meta = {
      id: Number(options.id) || 0,
      title,
      len: bytes.length,
      crc,
      delay: Math.round(Number(options.keyDelayMs) || 20),
      hold: Math.round(Number(options.keyHoldMs) || 10),
      ime: Number(options.imeMode ?? 1),
      startKr: options.startInKorean ? 1 : 0,
      enterMode: options.shiftEnterForNewline ? 1 : 0,
    };

    const metaBytes = this.encoder.encode(JSON.stringify(meta));
    const beginPkt = new Uint8Array(1 + metaBytes.length);
    beginPkt[0] = OP_BEGIN;
    beginPkt.set(metaBytes, 1);

    await this._writePacket(beginPkt);

    let offset = 0;
    let seq = 0;
    while (offset < bytes.length) {
      const end = Math.min(offset + CHUNK_DATA_BYTES, bytes.length);
      const slice = bytes.subarray(offset, end);

      const chunkPkt = new Uint8Array(3 + slice.length);
      chunkPkt[0] = OP_CHUNK;
      chunkPkt[1] = seq & 0xff;
      chunkPkt[2] = (seq >>> 8) & 0xff;
      chunkPkt.set(slice, 3);

      await this._writePacket(chunkPkt);
      offset = end;
      seq++;

      if (onProgress) {
        onProgress(offset, bytes.length);
      }
    }

    await this._writePacket(new Uint8Array([OP_END]));
  }
}
