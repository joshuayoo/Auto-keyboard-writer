import {
  AutoKeyboardBleClient,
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
  transferNotice: document.getElementById('transferNotice'),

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
let activePresetId = 0;

function showNotice(msg, level = 'ok') {
  el.transferNotice.textContent = msg;
  el.transferNotice.dataset.level = level;
  el.transferNotice.hidden = false;
}

function hideNotice() {
  el.transferNotice.hidden = true;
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
    // Ignore private mode / quota errors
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

function renderPresetList() {
  const count = devicePresets.length;
  el.presetCountBadge.textContent = `${count} / ${MAX_PRESETS}`;
  el.presetList.textContent = '';

  if (!ble.isConnected) {
    const empty = document.createElement('div');
    empty.className = 'preset-empty';
    empty.textContent = '위쪽 버튼을 1.5초 길게 눌러 블루투스를 켠 뒤 [BLE 연결]을 누르면 저장된 목록이 표시됩니다.';
    el.presetList.appendChild(empty);
    return;
  }

  if (count === 0) {
    const empty = document.createElement('div');
    empty.className = 'preset-empty';
    empty.textContent = '저장된 전문이 없습니다. 위에서 [새 슬롯으로 기기에 저장]을 눌러 추가하세요.';
    el.presetList.appendChild(empty);
    return;
  }

  devicePresets.forEach((item, index) => {
    const isActive = item.id === activePresetId;
    const row = document.createElement('div');
    row.className = 'preset-row';
    row.dataset.active = String(isActive);

    const main = document.createElement('div');
    main.className = 'preset-main';
    main.addEventListener('click', () => {
      if (!isActive) selectPresetOnDevice(item.id, item.title);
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
      btnSelect.addEventListener('click', () => selectPresetOnDevice(item.id, item.title));
      btns.appendChild(btnSelect);
    }

    const btnDel = document.createElement('button');
    btnDel.type = 'button';
    btnDel.className = 'btn-sm';
    btnDel.textContent = '삭제';
    btnDel.addEventListener('click', () => deletePresetOnDevice(item.id, item.title));
    btns.appendChild(btnDel);

    row.appendChild(main);
    row.appendChild(btns);
    el.presetList.appendChild(row);
  });
}

function syncActionStates() {
  const connected = ble.isConnected;
  const text = el.payloadInput.value;
  const byteLen = new TextEncoder().encode(text).length;
  const validPayload = byteLen > 0 && byteLen <= MAX_PAYLOAD_BYTES;
  const count = devicePresets.length;
  const hasActiveSlot = activePresetId > 0 && count > 0;

  el.btnSendBle.disabled = !connected || isBusyTransfer || !validPayload || count >= MAX_PRESETS;
  el.btnOverwriteBle.disabled = !connected || isBusyTransfer || !validPayload || !hasActiveSlot;
  el.btnRefreshPresets.disabled = !connected || isBusyTransfer;
  el.btnClearDevice.disabled = !connected || isBusyTransfer || count === 0;
}

async function selectPresetOnDevice(id, title) {
  try {
    await ble.selectPreset(id);
    showNotice(`"${title || `Preset #${id}`}" 슬롯을 선택했습니다.`, 'ok');
  } catch (err) {
    showNotice(`선택 실패: ${err.message}`, 'error');
  }
}

async function deletePresetOnDevice(id, title) {
  try {
    await ble.deletePreset(id);
    showNotice(`"${title || `Preset #${id}`}" 슬롯을 삭제했습니다.`, 'ok');
  } catch (err) {
    showNotice(`삭제 실패: ${err.message}`, 'error');
  }
}

const ble = new AutoKeyboardBleClient({
  onPresets(items, activeId) {
    devicePresets = items;
    activePresetId = activeId || 0;
    renderPresetList();
    syncActionStates();
  },
  onAck(ok, msg) {
    if (ok) {
      showNotice('ESP32-S3 내장 플래시에 저장되었습니다.', 'ok');
    } else {
      showNotice(`기기 오류: ${msg || '저장에 실패했습니다.'}`, 'error');
    }
  },
  onConnectionChange(connected, name) {
    el.connPill.dataset.connected = String(connected);
    el.connLabel.textContent = connected ? `연결됨 · ${name || 'AutoKB-ePaper'}` : '연결 안 됨';
    el.btnConnect.hidden = connected;
    el.btnDisconnect.hidden = !connected;
    if (!connected) {
      isBusyTransfer = false;
      devicePresets = [];
      activePresetId = 0;
    } else {
      hideNotice();
    }
    renderPresetList();
    syncActionStates();
  },
});

async function uploadToDevice(targetSlotId) {
  const text = el.payloadInput.value;
  if (!text) return;

  isBusyTransfer = true;
  hideNotice();
  el.progressBlock.hidden = false;
  el.progressTitle.textContent = targetSlotId > 0 ? '선택 슬롯 덮어쓰는 중...' : '기기로 전송 중...';
  el.progressPct.textContent = '0%';
  el.progressFill.style.width = '0%';
  syncActionStates();

  try {
    await ble.sendTextPayload(
      text,
      {
        ...getOptions(),
        id: targetSlotId,
        title: deriveTitle(text),
      },
      (sent, total) => {
        const pct = Math.round((sent * 100) / total);
        el.progressTitle.textContent = `BLE 전송 중 (${sent} / ${total} B)`;
        el.progressPct.textContent = `${pct}%`;
        el.progressFill.style.width = `${pct}%`;
      },
    );
    el.progressTitle.textContent = '전송 완료';
    el.progressPct.textContent = '100%';
    el.progressFill.style.width = '100%';
  } catch (err) {
    showNotice(`전송 오류: ${err.message}`, 'error');
    el.progressBlock.hidden = true;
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
      showNotice(`연결 실패: ${err.message}`, 'error');
    }
  } finally {
    el.btnConnect.disabled = false;
  }
});

el.btnDisconnect.addEventListener('click', () => ble.disconnect());

el.btnSendBle.addEventListener('click', () => uploadToDevice(0));
el.btnOverwriteBle.addEventListener('click', () => {
  if (activePresetId > 0) uploadToDevice(activePresetId);
});

el.btnRefreshPresets.addEventListener('click', async () => {
  try {
    await ble.requestPresetList();
  } catch (err) {
    showNotice(`목록 불러오기 실패: ${err.message}`, 'error');
  }
});

el.btnClearDevice.addEventListener('click', async () => {
  if (!window.confirm('ESP32-S3에 저장된 모든 전문을 삭제할까요?')) return;
  try {
    await ble.clearAllPresets();
    showNotice('저장된 전문을 모두 삭제했습니다.', 'ok');
  } catch (err) {
    showNotice(`전체 삭제 실패: ${err.message}`, 'error');
  }
});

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
    el.payloadInput.value = await navigator.clipboard.readText();
    updateStats();
  } catch (err) {
    showNotice(`클립보드 접근 실패: ${err.message}`, 'error');
  }
});

el.btnSample.addEventListener('click', () => {
  if (!el.presetTitleInput.value.trim()) {
    el.presetTitleInput.value = '테스트 전문';
  }
  el.payloadInput.value =
    '안녕하세요! Auto Keyboard Writer 테스트 전문입니다.\n' +
    'ESP32-S3-ePaper-1.54 + CH9329 USB HID 정상 동작 확인: 1234567890!@#\n' +
    'Hello from GitHub Pages!\n';
  updateStats();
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
});

// =========================================================================
// Firmware Web Installer & Direct .bin Download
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
renderPresetList();
renderFirmwarePanel();
loadFirmwareBuildInfo();
