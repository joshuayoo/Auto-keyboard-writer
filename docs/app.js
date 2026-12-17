import {
  AutoKeyboardBleClient,
  CTRL_CLEAR,
  CTRL_NEXT_PRESET,
  CTRL_PING_CH9329,
  CTRL_START,
  CTRL_STOP,
  CTRL_TOGGLE_SWAP,
  MAX_PAYLOAD_BYTES,
  MAX_PRESETS,
} from './ble.js';
import { analyzeText } from './hangul.js';

const STORAGE_KEY = 'autokb_settings_v1';

const el = {
  compatBanner: document.getElementById('compatBanner'),
  connPill: document.getElementById('connPill'),
  connLabel: document.getElementById('connLabel'),
  btnConnect: document.getElementById('btnConnect'),
  btnDisconnect: document.getElementById('btnDisconnect'),

  presetTitleInput: document.getElementById('presetTitleInput'),
  payloadInput: document.getElementById('payloadInput'),
  fileInput: document.getElementById('fileInput'),
  btnPaste: document.getElementById('btnPaste'),
  btnSample: document.getElementById('btnSample'),
  btnClearEditor: document.getElementById('btnClearEditor'),

  statChars: document.getElementById('statChars'),
  statBytes: document.getElementById('statBytes'),
  statKeys: document.getElementById('statKeys'),
  statEta: document.getElementById('statEta'),
  statWarn: document.getElementById('statWarn'),

  btnSendBle: document.getElementById('btnSendBle'),
  btnOverwriteBle: document.getElementById('btnOverwriteBle'),
  progressBlock: document.getElementById('progressBlock'),
  progressTitle: document.getElementById('progressTitle'),
  progressPct: document.getElementById('progressPct'),
  progressFill: document.getElementById('progressFill'),

  presetCountBadge: document.getElementById('presetCountBadge'),
  btnRefreshPresets: document.getElementById('btnRefreshPresets'),
  btnClearDevice: document.getElementById('btnClearDevice'),
  presetList: document.getElementById('presetList'),

  optDelay: document.getElementById('optDelay'),
  valDelay: document.getElementById('valDelay'),
  optHold: document.getElementById('optHold'),
  valHold: document.getElementById('valHold'),
  optIme: document.getElementById('optIme'),
  optStartKr: document.getElementById('optStartKr'),
  optEnterMode: document.getElementById('optEnterMode'),

  btnSwapBtn: document.getElementById('btnSwapBtn'),
  hwCapTop: document.getElementById('hwCapTop'),
  hwCapBtm: document.getElementById('hwCapBtm'),
  btnRemoteStart: document.getElementById('btnRemoteStart'),
  btnRemoteStop: document.getElementById('btnRemoteStop'),
  btnRemoteNext: document.getElementById('btnRemoteNext'),
  btnPingHid: document.getElementById('btnPingHid'),

  epdBle: document.getElementById('epdBle'),
  epdHid: document.getElementById('epdHid'),
  epdBat: document.getElementById('epdBat'),
  epdBadge: document.getElementById('epdBadge'),
  epdSlotStrip: document.getElementById('epdSlotStrip'),
  epdTextInfo: document.getElementById('epdTextInfo'),
  epdBarFill: document.getElementById('epdBarFill'),
  epdPct: document.getElementById('epdPct'),
  epdPreview: document.getElementById('epdPreview'),
  epdTopPin: document.getElementById('epdTopPin'),
  epdBtmAction: document.getElementById('epdBtmAction'),
  epdBtmPin: document.getElementById('epdBtmPin'),

  guideTopLabel: document.getElementById('guideTopLabel'),
  guideBtmLabel: document.getElementById('guideBtmLabel'),

  telCh9329: document.getElementById('telCh9329'),
  telUsb: document.getElementById('telUsb'),
  telBat: document.getElementById('telBat'),

  logBox: document.getElementById('logBox'),
  btnClearLog: document.getElementById('btnClearLog'),

  fwVersionBadge: document.getElementById('fwVersionBadge'),
  btnSelectV2: document.getElementById('btnSelectV2'),
  btnSelectV1: document.getElementById('btnSelectV1'),
  espWebInstallBtn: document.getElementById('espWebInstallBtn'),
  btnWebFlash: document.getElementById('btnWebFlash'),
  btnDownloadMerged: document.getElementById('btnDownloadMerged'),
  btnDownloadApp: document.getElementById('btnDownloadApp'),
  metaMergedSize: document.getElementById('metaMergedSize'),
  metaAppSize: document.getElementById('metaAppSize'),
  fwUnavailableNotice: document.getElementById('fwUnavailableNotice'),
  esptoolCmd: document.getElementById('esptoolCmd'),
};

let isBusyTransfer = false;
let devicePresets = [];
let lastDeviceStatus = {
  state: 'IDLE',
  presetCount: 0,
  activeId: 0,
  activeIdx: -1,
  title: '',
  loadedBytes: 0,
  loadedChars: 0,
  progress: 0,
  total: 0,
  ch9329: '-',
  usb: 0,
  batMv: 0,
  swapBtn: 0,
  err: '',
};

function appendLog(msg, level = 'info') {
  const now = new Date();
  const ts = now.toTimeString().slice(0, 8);
  const line = document.createElement('div');

  const timeSpan = document.createElement('span');
  timeSpan.className = 'log-line-time';
  timeSpan.textContent = `[${ts}] `;
  line.appendChild(timeSpan);

  const msgSpan = document.createElement('span');
  if (level === 'error') msgSpan.className = 'log-line-err';
  if (level === 'ok') msgSpan.className = 'log-line-ok';
  msgSpan.textContent = msg;
  line.appendChild(msgSpan);

  el.logBox.appendChild(line);
  el.logBox.scrollTop = el.logBox.scrollHeight;
}

function getOptions() {
  return {
    keyDelayMs: Number(el.optDelay.value),
    keyHoldMs: Number(el.optHold.value),
    imeMode: Number(el.optIme.value),
    startInKorean: el.optStartKr.value === '1',
    shiftEnterForNewline: el.optEnterMode.value === '1',
  };
}

function saveOptions() {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(getOptions()));
  } catch {
    // Ignore storage quota / private mode errors
  }
}

function loadOptions() {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (!raw) return;
    const saved = JSON.parse(raw);
    if (saved.keyDelayMs) el.optDelay.value = String(saved.keyDelayMs);
    if (saved.keyHoldMs) el.optHold.value = String(saved.keyHoldMs);
    if (saved.imeMode !== undefined) el.optIme.value = String(saved.imeMode);
    if (saved.startInKorean !== undefined) el.optStartKr.value = saved.startInKorean ? '1' : '0';
    if (saved.shiftEnterForNewline !== undefined) el.optEnterMode.value = saved.shiftEnterForNewline ? '1' : '0';
  } catch {
    // Ignore invalid JSON
  }
}

function formatBytes(bytes) {
  if (bytes < 1024) return `${bytes} B`;
  return `${(bytes / 1024).toFixed(1)} KB`;
}

function formatEta(sec) {
  if (sec < 60) return `${sec.toFixed(1)}초`;
  const m = Math.floor(sec / 60);
  const s = Math.round(sec % 60);
  return `${m}분 ${s}초`;
}

function deriveTitle(text) {
  const custom = el.presetTitleInput.value.trim();
  if (custom) return custom;
  const firstLine = (text || '').split(/\r?\n/).map((s) => s.trim()).find(Boolean) || '';
  return firstLine.slice(0, 20) || 'Untitled';
}

function updateStats() {
  const opts = getOptions();
  el.valDelay.textContent = `${opts.keyDelayMs} ms`;
  el.valHold.textContent = `${opts.keyHoldMs} ms`;

  const text = el.payloadInput.value;
  const info = analyzeText(text, opts);

  el.statChars.textContent = info.chars.toLocaleString();
  el.statBytes.textContent = formatBytes(info.bytes);
  el.statKeys.textContent = info.keystrokes.toLocaleString();
  el.statEta.textContent = formatEta(info.estimatedSeconds);

  const warnings = [];
  if (info.bytes > MAX_PAYLOAD_BYTES) {
    warnings.push('최대 용량 64KB 초과');
    el.statWarn.className = 'stats-error';
  } else {
    el.statWarn.className = 'stats-warning';
    if (info.hasHangul && opts.imeMode === 0) {
      warnings.push('한글 포함됨: 한/영 전환 키를 선택하세요');
    }
    if (info.unsupportedCount > 0) {
      warnings.push(`미지원 특수문자 ${info.unsupportedCount}개는 건너뜀`);
    }
  }

  if (warnings.length > 0) {
    el.statWarn.textContent = `· ${warnings.join(' / ')}`;
    el.statWarn.hidden = false;
  } else {
    el.statWarn.hidden = true;
  }

  syncActionStates();
}

function mvToPercent(mv) {
  if (!mv || mv < 2500) return -1;
  if (mv >= 4180) return 100;
  if (mv <= 3300) return 0;
  return Math.round(((mv - 3300) * 100) / (4180 - 3300));
}

function renderPresetList() {
  const count = devicePresets.length;
  el.presetCountBadge.textContent = `${count} / ${MAX_PRESETS}`;

  el.presetList.textContent = '';

  if (!ble.isConnected) {
    const empty = document.createElement('div');
    empty.className = 'preset-empty';
    empty.textContent = 'BLE 연결 후 기기에 저장된 전문 목록이 여기에 표시됩니다.';
    el.presetList.appendChild(empty);
    return;
  }

  if (count === 0) {
    const empty = document.createElement('div');
    empty.className = 'preset-empty';
    empty.textContent = '저장된 전문이 없습니다. 위 에디터에서 [새 슬롯으로 기기에 저장]을 눌러 추가하세요.';
    el.presetList.appendChild(empty);
    return;
  }

  const isInjecting = lastDeviceStatus.state === 'INJECTING';

  devicePresets.forEach((item, index) => {
    const isActive = item.id === lastDeviceStatus.activeId;
    const row = document.createElement('div');
    row.className = 'preset-row';
    row.dataset.active = String(isActive);

    const main = document.createElement('div');
    main.className = 'preset-main';
    main.addEventListener('click', () => {
      if (!isInjecting && !isActive) {
        selectPresetOnDevice(item.id, item.title);
      }
    });

    const titleLine = document.createElement('div');
    titleLine.className = 'preset-title-line';

    const idxBadge = document.createElement('span');
    idxBadge.className = 'preset-idx';
    idxBadge.textContent = `${index + 1}/${count}`;
    titleLine.appendChild(idxBadge);

    const nameEl = document.createElement('span');
    nameEl.className = 'preset-name';
    nameEl.textContent = item.title || `Preset #${item.id}`;
    titleLine.appendChild(nameEl);

    if (isActive) {
      const tag = document.createElement('span');
      tag.className = 'preset-active-tag';
      tag.textContent = '선택됨';
      titleLine.appendChild(tag);
    }

    const meta = document.createElement('div');
    meta.className = 'preset-meta';
    meta.textContent = `${item.chars}자 · ${formatBytes(item.bytes)} · Delay ${item.delay}ms`;

    main.appendChild(titleLine);
    main.appendChild(meta);

    const btns = document.createElement('div');
    btns.className = 'preset-btns';

    if (!isActive) {
      const btnSelect = document.createElement('button');
      btnSelect.type = 'button';
      btnSelect.className = 'btn-sm';
      btnSelect.textContent = '선택';
      btnSelect.disabled = isInjecting;
      btnSelect.addEventListener('click', () => selectPresetOnDevice(item.id, item.title));
      btns.appendChild(btnSelect);
    }

    const btnDel = document.createElement('button');
    btnDel.type = 'button';
    btnDel.className = 'btn-sm';
    btnDel.textContent = '삭제';
    btnDel.disabled = isInjecting;
    btnDel.addEventListener('click', () => deletePresetOnDevice(item.id, item.title));
    btns.appendChild(btnDel);

    row.appendChild(main);
    row.appendChild(btns);
    el.presetList.appendChild(row);
  });
}

async function selectPresetOnDevice(id, title) {
  try {
    await ble.selectPreset(id);
    appendLog(`전문 선택: "${title || `Preset #${id}`}"`);
  } catch (err) {
    appendLog(`전문 선택 실패: ${err.message}`, 'error');
  }
}

async function deletePresetOnDevice(id, title) {
  try {
    await ble.deletePreset(id);
    appendLog(`전문 삭제: "${title || `Preset #${id}`}"`);
  } catch (err) {
    appendLog(`전문 삭제 실패: ${err.message}`, 'error');
  }
}

function updateDeviceMirror(status) {
  lastDeviceStatus = { ...lastDeviceStatus, ...status };
  const connected = ble.isConnected;
  const presetCount = lastDeviceStatus.presetCount || 0;
  const activeIdx = lastDeviceStatus.activeIdx ?? -1;

  // Top bar on e-Paper mirror
  el.epdBle.textContent = connected ? 'BLE:LINK' : 'BLE:ADV';
  if (!connected) {
    el.epdHid.textContent = 'HID:--';
    el.epdBat.textContent = '--%';
  } else {
    el.epdHid.textContent = lastDeviceStatus.ch9329 === 'OK' ? (lastDeviceStatus.usb ? 'HID:USB' : 'HID:OK') : 'HID:TX';
    const pct = mvToPercent(lastDeviceStatus.batMv);
    el.epdBat.textContent = pct >= 0 ? `B:${pct}%` : 'USB';
  }

  // State badge
  const stateMap = {
    IDLE: 'WAIT BLE',
    RECEIVING: 'SAVING...',
    READY: 'READY',
    INJECTING: 'INJECTING',
    STOPPED: 'STOPPED',
    DONE: 'DONE!',
    ERROR: 'ERROR',
  };
  const label = stateMap[lastDeviceStatus.state] || lastDeviceStatus.state || 'WAIT BLE';
  el.epdBadge.textContent = label;
  el.epdBadge.dataset.invert = String(lastDeviceStatus.state === 'INJECTING' || lastDeviceStatus.state === 'ERROR');

  // Active slot header strip
  if (presetCount > 0) {
    const shownIdx = activeIdx >= 0 ? activeIdx + 1 : 1;
    el.epdSlotStrip.textContent = `[${shownIdx}/${presetCount}] ${lastDeviceStatus.title || 'Preset'}`;
    el.epdSlotStrip.hidden = false;
  } else {
    el.epdSlotStrip.hidden = true;
  }

  // Metrics & progress
  const loadedChars = lastDeviceStatus.loadedChars || 0;
  const loadedBytes = lastDeviceStatus.loadedBytes || 0;
  const progress = lastDeviceStatus.progress || 0;
  const total = lastDeviceStatus.total || loadedChars;
  const pct = total > 0 ? Math.min(100, Math.round((progress * 100) / total)) : 0;

  el.epdTextInfo.textContent = `Size: ${loadedChars} chars (${loadedBytes} B)`;
  el.epdBarFill.style.width = `${pct}%`;
  el.epdPct.textContent = `${pct}%`;

  if (lastDeviceStatus.state === 'ERROR' && lastDeviceStatus.err) {
    el.epdPreview.textContent = `ERR: ${lastDeviceStatus.err}`;
  } else if (presetCount === 0) {
    el.epdPreview.textContent = connected ? '전문을 기기에 저장해 주세요' : 'BLE 연결 후 전문 저장';
  } else if (lastDeviceStatus.state === 'INJECTING') {
    el.epdPreview.textContent = `주입 중: ${progress} / ${total}`;
  } else if (lastDeviceStatus.state === 'STOPPED') {
    el.epdPreview.textContent = `중지됨 (${progress}/${total})`;
  } else if (lastDeviceStatus.state === 'DONE') {
    el.epdPreview.textContent = `주입 완료 (${total} chars)`;
  } else {
    el.epdPreview.textContent = presetCount > 1 ? '위: 시작 · 아래: 다음 전문' : '위 버튼을 눌러 주입 시작';
  }

  // Button mapping mirror
  const swapped = Boolean(lastDeviceStatus.swapBtn);
  const showNext = lastDeviceStatus.state !== 'INJECTING' && presetCount > 1;
  el.epdTopPin.textContent = swapped ? 'TOP (PWR)' : 'TOP (BOOT)';
  el.epdBtmPin.textContent = swapped ? 'BTM (BOOT)' : 'BTM (PWR)';
  el.epdBtmAction.textContent = showNext ? '▼ NEXT' : '▼ STOP';
  el.guideTopLabel.textContent = swapped ? '▲ 위 버튼 (PWR / GPIO18)' : '▲ 위 버튼 (BOOT / GPIO0)';
  el.guideBtmLabel.textContent = swapped ? '▼ 아래 버튼 (BOOT / GPIO0)' : '▼ 아래 버튼 (PWR / GPIO18)';

  // Telemetry grid
  if (!connected) {
    el.telCh9329.textContent = '-';
    el.telUsb.textContent = '-';
    el.telBat.textContent = '-';
  } else {
    el.telCh9329.textContent = lastDeviceStatus.ch9329 === 'OK' ? '응답 정상' : '단방향 TX';
    el.telUsb.textContent = lastDeviceStatus.ch9329 === 'OK' ? (lastDeviceStatus.usb ? 'PC 연결됨' : '미연결') : '확인 불가';
    const batPct = mvToPercent(lastDeviceStatus.batMv);
    el.telBat.textContent = batPct >= 0 ? `${(lastDeviceStatus.batMv / 1000).toFixed(2)}V (${batPct}%)` : 'USB 전원';
  }

  // Live injection progress bar in editor panel
  if (!isBusyTransfer) {
    if (lastDeviceStatus.state === 'INJECTING') {
      el.progressBlock.hidden = false;
      el.progressTitle.textContent = `키보드 주입 중 (${progress} / ${total} 글자)`;
      el.progressPct.textContent = `${pct}%`;
      el.progressFill.style.width = `${pct}%`;
      el.progressFill.dataset.mode = 'injecting';
    } else if (lastDeviceStatus.state === 'DONE' && total > 0) {
      el.progressBlock.hidden = false;
      el.progressTitle.textContent = `주입 완료 (${total} 글자)`;
      el.progressPct.textContent = '100%';
      el.progressFill.style.width = '100%';
      el.progressFill.dataset.mode = 'injecting';
    } else if (lastDeviceStatus.state === 'STOPPED') {
      el.progressBlock.hidden = false;
      el.progressTitle.textContent = `사용자에 의해 중지됨 (${progress} / ${total} 글자)`;
      el.progressPct.textContent = `${pct}%`;
      el.progressFill.style.width = `${pct}%`;
      el.progressFill.dataset.mode = '';
    }
  }

  renderPresetList();
  syncActionStates();
}

function syncActionStates() {
  const connected = ble.isConnected;
  const text = el.payloadInput.value;
  const byteLen = new TextEncoder().encode(text).length;
  const isInjecting = lastDeviceStatus.state === 'INJECTING';
  const presetCount = lastDeviceStatus.presetCount || 0;
  const hasActiveSlot = (lastDeviceStatus.activeId || 0) > 0 && presetCount > 0;
  const validPayload = byteLen > 0 && byteLen <= MAX_PAYLOAD_BYTES;

  el.btnSendBle.disabled = !connected || isBusyTransfer || isInjecting || !validPayload || presetCount >= MAX_PRESETS;
  el.btnOverwriteBle.disabled = !connected || isBusyTransfer || isInjecting || !validPayload || !hasActiveSlot;
  el.btnRefreshPresets.disabled = !connected || isInjecting;
  el.btnClearDevice.disabled = !connected || isInjecting || presetCount === 0;
  el.btnSwapBtn.disabled = !connected || isInjecting;
  el.btnPingHid.disabled = !connected || isInjecting;
  el.btnRemoteStart.disabled = !connected || isBusyTransfer || isInjecting || !hasActiveSlot;
  el.btnRemoteStop.disabled = !connected || !isInjecting;
  el.btnRemoteNext.disabled = !connected || isBusyTransfer || isInjecting || presetCount < 2;

  el.hwCapTop.disabled = el.btnRemoteStart.disabled;
  el.hwCapBtm.disabled = !connected || (!isInjecting && presetCount < 2);
}

const ble = new AutoKeyboardBleClient({
  onStatus(status) {
    const prevState = lastDeviceStatus.state;
    const prevActive = lastDeviceStatus.activeId;
    updateDeviceMirror(status);

    if (status.state !== prevState) {
      if (status.state === 'READY') {
        appendLog(`준비 완료: "${status.title || 'Preset'}" (${status.loadedChars}자). 위 버튼으로 주입을 시작하세요.`, 'ok');
      } else if (status.state === 'INJECTING') {
        appendLog(`키보드 주입 시작: "${status.title || 'Preset'}". 아래 버튼으로 언제든 중지할 수 있습니다.`);
      } else if (status.state === 'DONE') {
        appendLog('전문 주입이 완료되었습니다.', 'ok');
      } else if (status.state === 'STOPPED') {
        appendLog(`주입이 중지되었습니다 (${status.progress}/${status.total}).`, 'error');
      } else if (status.state === 'ERROR') {
        appendLog(`기기 오류: ${status.err || '전송 실패'}`, 'error');
      }
    } else if (status.activeId && status.activeId !== prevActive) {
      appendLog(`활성 전문 변경: [${(status.activeIdx ?? 0) + 1}/${status.presetCount}] "${status.title}"`);
    }
  },
  onPresets(items, activeId) {
    devicePresets = items;
    if (activeId) {
      lastDeviceStatus.activeId = activeId;
    }
    lastDeviceStatus.presetCount = items.length;
    renderPresetList();
    syncActionStates();
    appendLog(`저장된 전문 목록 동기화 완료 (${items.length}개)`);
  },
  onConnectionChange(connected, name) {
    el.connPill.dataset.connected = String(connected);
    el.connLabel.textContent = connected ? `연결됨 · ${name || 'AutoKB-ePaper'}` : '연결 안 됨';
    el.btnConnect.hidden = connected;
    el.btnDisconnect.hidden = !connected;
    if (!connected) {
      isBusyTransfer = false;
      devicePresets = [];
      updateDeviceMirror({
        state: 'IDLE',
        presetCount: 0,
        activeId: 0,
        activeIdx: -1,
        title: '',
        loadedBytes: 0,
        loadedChars: 0,
        progress: 0,
        total: 0,
      });
    } else {
      syncActionStates();
    }
  },
  onLog(msg) {
    appendLog(msg);
  },
});

async function uploadToDevice(targetSlotId) {
  const text = el.payloadInput.value;
  if (!text) return;

  isBusyTransfer = true;
  el.progressBlock.hidden = false;
  el.progressTitle.textContent = targetSlotId > 0 ? '선택 슬롯 덮어쓰기 전송 중...' : '새 슬롯 BLE 전송 중...';
  el.progressPct.textContent = '0%';
  el.progressFill.style.width = '0%';
  el.progressFill.dataset.mode = '';
  syncActionStates();

  try {
    const opts = {
      ...getOptions(),
      id: targetSlotId,
      title: deriveTitle(text),
    };
    await ble.sendTextPayload(text, opts, (sent, total) => {
      const pct = Math.round((sent * 100) / total);
      el.progressTitle.textContent = `BLE 전송 중 (${sent} / ${total} B)`;
      el.progressPct.textContent = `${pct}%`;
      el.progressFill.style.width = `${pct}%`;
    });
    el.progressTitle.textContent = '기기에 영구 저장 완료 · 위 버튼으로 주입 시작';
    el.progressPct.textContent = '100%';
    el.progressFill.style.width = '100%';
  } catch (err) {
    appendLog(`전송 오류: ${err.message}`, 'error');
    el.progressTitle.textContent = `전송 실패: ${err.message}`;
  } finally {
    isBusyTransfer = false;
    syncActionStates();
  }
}

// Event Listeners
el.btnConnect.addEventListener('click', async () => {
  try {
    el.btnConnect.disabled = true;
    await ble.connect();
  } catch (err) {
    if (err.name !== 'NotFoundError') {
      appendLog(`연결 실패: ${err.message}`, 'error');
    } else {
      appendLog('기기 선택이 취소되었습니다.');
    }
  } finally {
    el.btnConnect.disabled = false;
  }
});

el.btnDisconnect.addEventListener('click', () => {
  ble.disconnect();
});

el.btnSendBle.addEventListener('click', () => uploadToDevice(0));
el.btnOverwriteBle.addEventListener('click', () => {
  const activeId = lastDeviceStatus.activeId || 0;
  if (activeId > 0) uploadToDevice(activeId);
});

async function runControl(cmd, label) {
  try {
    await ble.sendControl(cmd);
    appendLog(`명령 전송: ${label}`);
  } catch (err) {
    appendLog(`명령 실패(${label}): ${err.message}`, 'error');
  }
}

el.btnRemoteStart.addEventListener('click', () => runControl(CTRL_START, '선택 전문 주입 시작'));
el.hwCapTop.addEventListener('click', () => runControl(CTRL_START, '위 버튼(선택 전문 주입 시작)'));

el.btnRemoteStop.addEventListener('click', () => runControl(CTRL_STOP, '주입 즉시 중지'));
el.btnRemoteNext.addEventListener('click', () => runControl(CTRL_NEXT_PRESET, '다음 전문 선택'));
el.hwCapBtm.addEventListener('click', () => {
  if (lastDeviceStatus.state === 'INJECTING') {
    runControl(CTRL_STOP, '아래 버튼(주입 즉시 중지)');
  } else {
    runControl(CTRL_NEXT_PRESET, '아래 버튼(다음 전문 선택)');
  }
});

el.btnRefreshPresets.addEventListener('click', async () => {
  try {
    await ble.requestPresetList();
  } catch (err) {
    appendLog(`목록 새로고침 실패: ${err.message}`, 'error');
  }
});

el.btnPingHid.addEventListener('click', () => runControl(CTRL_PING_CH9329, 'CH9329 상태 확인'));
el.btnClearDevice.addEventListener('click', () => {
  if (window.confirm('ESP32-S3에 저장된 모든 전문을 삭제할까요?')) {
    runControl(CTRL_CLEAR, '저장된 모든 전문 삭제');
  }
});
el.btnSwapBtn.addEventListener('click', () => runControl(CTRL_TOGGLE_SWAP, '위/아래 버튼 매핑 반전'));

// Editor helpers
el.payloadInput.addEventListener('input', updateStats);

[el.optDelay, el.optHold, el.optIme, el.optStartKr, el.optEnterMode].forEach((input) => {
  input.addEventListener('input', () => {
    saveOptions();
    updateStats();
  });
  input.addEventListener('change', () => {
    saveOptions();
    updateStats();
  });
});

el.btnPaste.addEventListener('click', async () => {
  try {
    const clip = await navigator.clipboard.readText();
    el.payloadInput.value = clip;
    updateStats();
    appendLog(`클립보드에서 ${clip.length}자를 불러왔습니다.`);
  } catch (err) {
    appendLog(`클립보드 접근 실패: ${err.message}`, 'error');
  }
});

el.btnSample.addEventListener('click', () => {
  if (!el.presetTitleInput.value.trim()) {
    el.presetTitleInput.value = '테스트 전문';
  }
  el.payloadInput.value =
    '안녕하세요! Auto Keyboard Writer 테스트 전문입니다.\n' +
    'ESP32-S3-ePaper-1.54 + CH9329 USB HID 정상 동작 확인: 1234567890!@#\n' +
    'Hello from GitHub Pages Web Bluetooth!\n';
  updateStats();
  appendLog('예시 텍스트를 입력했습니다.');
});

el.btnClearEditor.addEventListener('click', () => {
  el.presetTitleInput.value = '';
  el.payloadInput.value = '';
  updateStats();
});

el.fileInput.addEventListener('change', async (e) => {
  const file = e.target.files?.[0];
  if (!file) return;
  const content = await file.text();
  if (!el.presetTitleInput.value.trim()) {
    el.presetTitleInput.value = file.name.replace(/\.[^.]+$/, '').slice(0, 30);
  }
  el.payloadInput.value = content;
  el.fileInput.value = '';
  updateStats();
  appendLog(`파일 로드 완료: ${file.name} (${content.length}자)`);
});

el.payloadInput.addEventListener('dragover', (e) => {
  e.preventDefault();
  el.payloadInput.classList.add('drag-over');
});
el.payloadInput.addEventListener('dragleave', () => {
  el.payloadInput.classList.remove('drag-over');
});
el.payloadInput.addEventListener('drop', async (e) => {
  e.preventDefault();
  el.payloadInput.classList.remove('drag-over');
  const file = e.dataTransfer?.files?.[0];
  if (!file) return;
  const content = await file.text();
  if (!el.presetTitleInput.value.trim()) {
    el.presetTitleInput.value = file.name.replace(/\.[^.]+$/, '').slice(0, 30);
  }
  el.payloadInput.value = content;
  updateStats();
  appendLog(`드롭 파일 로드 완료: ${file.name} (${content.length}자)`);
});

el.btnClearLog.addEventListener('click', () => {
  el.logBox.textContent = '';
});

// =========================================================================
// Firmware Web Installer & Direct .bin Download Controller
// =========================================================================
const DEFAULT_FW_INFO = {
  ready: false,
  version: '',
  builtAt: '',
  v2: {
    mergedUrl: './firmware/v2/AutoKB-ePaper-V2-merged.bin',
    mergedName: 'AutoKB-ePaper-V2-merged.bin',
    mergedBytes: 0,
    appUrl: './firmware/v2/AutoKB-ePaper-V2-app.bin',
    appName: 'AutoKB-ePaper-V2-app.bin',
    appBytes: 0,
    manifestUrl: './firmware/v2/manifest.json',
  },
  v1: {
    mergedUrl: './firmware/v1/AutoKB-ePaper-V1-merged.bin',
    mergedName: 'AutoKB-ePaper-V1-merged.bin',
    mergedBytes: 0,
    appUrl: './firmware/v1/AutoKB-ePaper-V1-app.bin',
    appName: 'AutoKB-ePaper-V1-app.bin',
    appBytes: 0,
    manifestUrl: './firmware/v1/manifest.json',
  },
};

let fwBuildInfo = DEFAULT_FW_INFO;
let selectedFwVariant = 'v2';

function renderFirmwarePanel() {
  const variant = selectedFwVariant === 'v1' ? 'v1' : 'v2';
  const label = variant === 'v2' ? 'V2' : 'V1';
  const info = fwBuildInfo[variant] || DEFAULT_FW_INFO[variant];
  const ready = Boolean(fwBuildInfo.ready);

  el.btnSelectV2.setAttribute('aria-pressed', String(variant === 'v2'));
  el.btnSelectV1.setAttribute('aria-pressed', String(variant === 'v1'));

  el.espWebInstallBtn.setAttribute('manifest', info.manifestUrl);
  el.btnWebFlash.textContent = `USB-C로 웹에서 바로 설치 (${label})`;
  el.btnWebFlash.disabled = !ready;

  el.btnDownloadMerged.href = info.mergedUrl;
  el.btnDownloadMerged.setAttribute('download', info.mergedName);
  el.btnDownloadMerged.setAttribute('aria-disabled', String(!ready));

  el.btnDownloadApp.href = info.appUrl;
  el.btnDownloadApp.setAttribute('download', info.appName);
  el.btnDownloadApp.setAttribute('aria-disabled', String(!ready));

  el.metaMergedSize.textContent = info.mergedBytes > 0
    ? `0x0 전체 플래싱 · ${formatBytes(info.mergedBytes)}`
    : '0x0 전체 플래싱용';
  el.metaAppSize.textContent = info.appBytes > 0
    ? `0x10000 앱 전용 · ${formatBytes(info.appBytes)}`
    : '0x10000 업데이트용';

  el.esptoolCmd.textContent = `esptool.py --chip esp32s3 write_flash 0x0 ${info.mergedName}`;
  el.fwUnavailableNotice.hidden = ready;

  if (ready) {
    const dateStr = fwBuildInfo.builtAt ? fwBuildInfo.builtAt.slice(0, 10) : '';
    el.fwVersionBadge.textContent = `빌드 ${fwBuildInfo.version}${dateStr ? ` · ${dateStr}` : ''}`;
    el.fwVersionBadge.dataset.ready = 'true';
  } else {
    el.fwVersionBadge.textContent = 'CI 배포 대기';
    el.fwVersionBadge.dataset.ready = 'false';
  }
}

async function loadFirmwareBuildInfo() {
  try {
    const res = await fetch('./firmware/build-info.json', { cache: 'no-cache' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    const data = await res.json();
    if (data && data.ready) {
      fwBuildInfo = data;
    }
  } catch {
    fwBuildInfo = DEFAULT_FW_INFO;
  }
  renderFirmwarePanel();
}

el.btnSelectV2.addEventListener('click', () => {
  selectedFwVariant = 'v2';
  renderFirmwarePanel();
});

el.btnSelectV1.addEventListener('click', () => {
  selectedFwVariant = 'v1';
  renderFirmwarePanel();
});

// Initialize
loadOptions();
if (!AutoKeyboardBleClient.isSupported()) {
  el.compatBanner.hidden = false;
  el.btnConnect.disabled = true;
}
updateStats();
updateDeviceMirror(lastDeviceStatus);
renderFirmwarePanel();
loadFirmwareBuildInfo();
appendLog('준비 완료. [BLE 기기 연결]을 눌러 AutoKB-ePaper와 페어링하세요.');
