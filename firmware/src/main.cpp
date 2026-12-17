#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>

#include "ble_service.h"
#include "ch9329.h"
#include "config.h"
#include "epaper_ui.h"
#include "keymap.h"
#include "preset_store.h"

namespace {

HardwareSerial g_ch9329Serial(1);
Ch9329Driver g_hid(g_ch9329Serial, CH9329_ADDR);
BleServiceManager g_ble;
EpaperUi g_ui;
PresetStore g_store;
Preferences g_prefs;

AppState g_state = AppState::IDLE;
bool g_swapButtons = (DEFAULT_SWAP_BUTTONS != 0);
volatile int g_stopPin = (DEFAULT_SWAP_BUTTONS != 0) ? PIN_BTN_BOOT : PIN_BTN_PWR;
volatile bool g_stopRequested = false;

Ch9329Info g_chInfo{};
size_t g_typedChars = 0;
std::string g_errorMsg;

// Button debounce state
struct ButtonTracker {
    int pin;
    bool lastRaw = true;
    bool stableState = true;  // true = released (HIGH), false = pressed (LOW)
    uint32_t lastChangeMs = 0;
    uint32_t pressStartMs = 0;
    bool longPressFired = false;

    explicit ButtonTracker(int p) : pin(p) {}

    void sync() {
        bool raw = (digitalRead(pin) == HIGH);
        lastRaw = raw;
        stableState = raw;
        lastChangeMs = millis();
        pressStartMs = millis();
        longPressFired = !raw;  // If still held down, ignore until released
    }

    // Returns: 0 = none, 1 = short press (on release), 2 = long press (held >= longMs)
    int poll(uint32_t longMs = 0) {
        bool raw = (digitalRead(pin) == HIGH);
        uint32_t now = millis();
        if (raw != lastRaw) {
            lastRaw = raw;
            lastChangeMs = now;
        }
        if ((now - lastChangeMs) >= BTN_DEBOUNCE_MS) {
            if (raw != stableState) {
                stableState = raw;
                if (!stableState) {
                    pressStartMs = now;
                    longPressFired = false;
                } else {
                    if (!longPressFired) {
                        return 1;
                    }
                }
            }
        }
        if (!stableState && longMs > 0 && !longPressFired && (now - pressStartMs) >= longMs) {
            longPressFired = true;
            return 2;
        }
        return 0;
    }
};

ButtonTracker g_btnBoot(PIN_BTN_BOOT);
ButtonTracker g_btnPwr(PIN_BTN_PWR);

void IRAM_ATTR onBootFalling() {
    if (g_stopPin == PIN_BTN_BOOT) {
        g_stopRequested = true;
    }
}

void IRAM_ATTR onPwrFalling() {
    if (g_stopPin == PIN_BTN_PWR) {
        g_stopRequested = true;
    }
}

int readBatteryMv() {
    uint32_t sum = 0;
    for (int i = 0; i < 4; ++i) {
        sum += analogReadMilliVolts(PIN_BAT_ADC);
    }
    return static_cast<int>((sum / 4) * 2);
}

int batteryMvToPercent(int mv) {
    if (mv < 2500) return -1;
    if (mv >= 4180) return 100;
    if (mv <= 3300) return 0;
    return ((mv - 3300) * 100) / (4180 - 3300);
}

const char* stateToString(AppState s) {
    switch (s) {
        case AppState::IDLE:      return "IDLE";
        case AppState::RECEIVING: return "RECEIVING";
        case AppState::READY:     return "READY";
        case AppState::INJECTING: return "INJECTING";
        case AppState::STOPPED:   return "STOPPED";
        case AppState::DONE:      return "DONE";
        case AppState::ERROR:     return "ERROR";
        default:                  return "IDLE";
    }
}

void sendBleStatus() {
    const PresetMeta* active = g_store.activePreset();
    JsonDocument doc;
    doc["t"]           = "st";
    doc["state"]       = stateToString(g_state);
    doc["presetCount"] = g_store.count();
    doc["activeId"]    = g_store.activeId();
    doc["activeIdx"]   = g_store.activeIndex();
    doc["title"]       = active ? active->title : "";
    doc["loadedBytes"] = active ? active->bytes : 0;
    doc["loadedChars"] = active ? active->chars : 0;
    doc["progress"]    = g_typedChars;
    doc["total"]       = active ? active->chars : 0;
    doc["ch9329"]      = g_chInfo.responding ? "OK" : "TX_ONLY";
    doc["usb"]         = g_chInfo.usbConnected ? 1 : 0;
    doc["capsLock"]    = (g_chInfo.ledStatus & 0x02) ? 1 : 0;
    doc["batMv"]       = readBatteryMv();
    doc["swapBtn"]     = g_swapButtons ? 1 : 0;
    doc["err"]         = g_errorMsg;

    char buf[384];
    serializeJson(doc, buf, sizeof(buf));
    g_ble.notifyJson(buf);
}

void sendBlePresetList() {
    if (!g_ble.isConnected()) return;

    char buf[320];
    const auto& items = g_store.list();

    {
        JsonDocument startDoc;
        startDoc["t"]        = "pl_start";
        startDoc["activeId"] = g_store.activeId();
        startDoc["total"]    = items.size();
        serializeJson(startDoc, buf, sizeof(buf));
        g_ble.notifyJson(buf);
        delay(18);
    }

    for (size_t i = 0; i < items.size(); ++i) {
        const auto& m = items[i];
        JsonDocument itemDoc;
        itemDoc["t"]         = "pl_item";
        itemDoc["idx"]       = i;
        itemDoc["id"]        = m.id;
        itemDoc["title"]     = m.title;
        itemDoc["chars"]     = m.chars;
        itemDoc["bytes"]     = m.bytes;
        itemDoc["delay"]     = m.cfg.keyDelayMs;
        itemDoc["hold"]      = m.cfg.keyHoldMs;
        itemDoc["ime"]       = static_cast<uint8_t>(m.cfg.imeMode);
        itemDoc["startKr"]   = m.cfg.startInKorean ? 1 : 0;
        itemDoc["enterMode"] = m.cfg.shiftEnterForNewline ? 1 : 0;
        serializeJson(itemDoc, buf, sizeof(buf));
        g_ble.notifyJson(buf);
        delay(18);
    }

    {
        JsonDocument endDoc;
        endDoc["t"]        = "pl_end";
        endDoc["activeId"] = g_store.activeId();
        endDoc["total"]    = items.size();
        serializeJson(endDoc, buf, sizeof(buf));
        g_ble.notifyJson(buf);
    }
}

void refreshDisplay(bool forceFull = false) {
    const PresetMeta* active = g_store.activePreset();
    UiSnapshot snap;
    snap.state          = g_state;
    snap.bleConnected   = g_ble.isConnected();
    snap.ch9329Ok       = g_chInfo.responding;
    snap.ch9329Usb      = g_chInfo.usbConnected;
    snap.swapButtons    = g_swapButtons;
    snap.batteryPercent = batteryMvToPercent(readBatteryMv());
    snap.presetCount    = g_store.count();
    snap.presetIndex    = g_store.activeIndex();
    snap.title          = active ? active->asciiTitle : "";
    snap.loadedBytes    = active ? active->bytes : 0;
    snap.loadedChars    = active ? active->chars : 0;
    snap.typedChars     = g_typedChars;
    snap.preview        = active ? active->preview : "";
    snap.errorMsg       = g_errorMsg;

    g_ui.render(snap, forceFull);
}

void updateStopPinAssignment() {
    g_stopPin = g_swapButtons ? PIN_BTN_BOOT : PIN_BTN_PWR;
}

void powerOffDevice() {
    Serial.println("[PWR] Powering off...");
    g_hid.releaseAll();
    g_ui.showPowerOff();

    digitalWrite(PIN_EPD_PWR, HIGH);
    digitalWrite(PIN_BAT_CTRL, LOW);
    delay(200);

    esp_sleep_enable_ext0_wakeup(static_cast<gpio_num_t>(PIN_BTN_PWR), 0);
    esp_deep_sleep_start();
}

struct InjectionContext {
    TypingConfig cfg;
    size_t totalChars;
    uint32_t lastNotifyMs;
};

bool onEmitKeystroke(const HidKeyStroke& stroke, size_t charIndex, void* rawCtx) {
    auto* ctx = static_cast<InjectionContext*>(rawCtx);

    BleEvents ev = g_ble.consumeEvents();
    if (ev.cmdStop) {
        g_stopRequested = true;
    }
    if (g_stopRequested) {
        return false;
    }

    uint16_t postDelay = ctx->cfg.keyDelayMs + stroke.extraDelayMs;
    bool ok = g_hid.tapKey(stroke.modifier, stroke.keycode, ctx->cfg.keyHoldMs, postDelay, &g_stopRequested);
    if (!ok) {
        return false;
    }

    g_typedChars = charIndex;
    uint32_t now = millis();
    if ((now - ctx->lastNotifyMs) >= 350 || charIndex == ctx->totalChars) {
        ctx->lastNotifyMs = now;
        sendBleStatus();
    }
    return true;
}

void startInjection() {
    const PresetMeta* active = g_store.activePreset();
    if (!active) {
        Serial.println("[INJ] No active preset saved.");
        return;
    }

    std::string text;
    if (!g_store.loadText(active->id, text) || text.empty()) {
        g_errorMsg = "Preset file read error";
        g_state = AppState::ERROR;
        sendBleStatus();
        refreshDisplay(false);
        return;
    }

    TypingConfig cfg = active->cfg;
    size_t totalChars = active->chars;

    g_stopRequested = false;
    g_typedChars = 0;
    g_state = AppState::INJECTING;
    g_errorMsg.clear();

    Serial.printf("[INJ] Starting preset #%u (%s): %u bytes, %u chars\n",
                  static_cast<unsigned>(active->id),
                  active->title.c_str(),
                  static_cast<unsigned>(text.size()),
                  static_cast<unsigned>(totalChars));

    sendBleStatus();
    refreshDisplay(false);

    g_hid.releaseAll();

    // Brief settle delay so finger lifts off Top button cleanly
    uint32_t settleStart = millis();
    while ((millis() - settleStart) < 180) {
        if (g_stopRequested) break;
        delay(5);
    }

    InjectionContext ctx{cfg, totalChars, millis()};
    bool completed = false;
    if (!g_stopRequested) {
        completed = emitUtf8TextKeystrokes(
            reinterpret_cast<const uint8_t*>(text.data()),
            text.size(),
            cfg,
            onEmitKeystroke,
            &ctx);
    }

    g_hid.releaseAll();

    if (completed && !g_stopRequested) {
        g_typedChars = totalChars;
        g_state = AppState::DONE;
        Serial.println("[INJ] Completed.");
    } else {
        g_state = AppState::STOPPED;
        Serial.printf("[INJ] Stopped at %u / %u chars.\n",
                      static_cast<unsigned>(g_typedChars),
                      static_cast<unsigned>(totalChars));
    }

    g_stopRequested = false;
    g_btnBoot.sync();
    g_btnPwr.sync();
    sendBleStatus();
    refreshDisplay(false);
}

void handleStartTrigger() {
    if (g_store.count() == 0) return;
    if (g_state == AppState::READY || g_state == AppState::STOPPED || g_state == AppState::DONE) {
        startInjection();
    }
}

void handleStopOrNextTrigger(bool fromPhysicalButton) {
    if (g_state == AppState::INJECTING) {
        g_stopRequested = true;
        g_hid.releaseAll();
        g_state = AppState::STOPPED;
        sendBleStatus();
        refreshDisplay(false);
        return;
    }

    // While idle/ready/stopped/done, short-pressing the Bottom button cycles to the next saved preset!
    if (fromPhysicalButton && g_store.count() > 1) {
        g_store.selectNext();
        g_typedChars = 0;
        g_errorMsg.clear();
        g_state = AppState::READY;
        const PresetMeta* cur = g_store.activePreset();
        Serial.printf("[BTN] Next preset -> #%u (%s)\n",
                      cur ? static_cast<unsigned>(cur->id) : 0u,
                      cur ? cur->title.c_str() : "");
        sendBleStatus();
        refreshDisplay(false);
    }
}

}  // namespace

void setup() {
    // 1. CRITICAL: Latch battery power rail HIGH immediately on boot
    pinMode(PIN_BAT_CTRL, OUTPUT);
    digitalWrite(PIN_BAT_CTRL, HIGH);

    // 2. Keep audio codec/amplifier powered off to save battery
    pinMode(PIN_AUDIO_PWR, OUTPUT);
    digitalWrite(PIN_AUDIO_PWR, HIGH);

    // 3. Configure physical side buttons (Active LOW)
    pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
    pinMode(PIN_BTN_PWR, INPUT_PULLUP);

    // 4. Configure battery ADC
    analogReadResolution(12);
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);

    Serial.begin(115200);
    delay(150);
    Serial.println("\n=== Auto-Keyboard-Writer (ESP32-S3-ePaper-1.54 + CH9329 + Multi-Preset) ===");

    // 5. Load saved user preferences & mount LittleFS multi-preset storage
    g_prefs.begin("autokb", false);
    g_swapButtons = g_prefs.getBool("swapBtn", DEFAULT_SWAP_BUTTONS != 0);
    updateStopPinAssignment();

    g_store.begin();
    g_state = (g_store.count() > 0) ? AppState::READY : AppState::IDLE;

    // 6. Attach fast hardware interrupts for instant STOP response during injection
    attachInterrupt(digitalPinToInterrupt(PIN_BTN_BOOT), onBootFalling, FALLING);
    attachInterrupt(digitalPinToInterrupt(PIN_BTN_PWR), onPwrFalling, FALLING);

    // 7. Initialize CH9329 UART and probe chip
    g_hid.begin(PIN_CH9329_RX, PIN_CH9329_TX, CH9329_BAUD_RATE);
    g_hid.releaseAll();
    g_chInfo = g_hid.queryInfo(150);
    Serial.printf("[CH9329] responding=%d usb=%d ver=0x%02X\n",
                  g_chInfo.responding, g_chInfo.usbConnected, g_chInfo.version);

    // 8. Start BLE GATT Server
    g_ble.begin(BLE_DEVICE_NAME);
    Serial.println("[BLE] Advertising as " BLE_DEVICE_NAME);

    // 9. Initialize e-Paper display and draw initial full-refresh UI
    g_ui.begin();
    refreshDisplay(true);
    sendBleStatus();
}

void loop() {
    // --- 1. Handle BLE Events ---
    BleEvents ev = g_ble.consumeEvents();
    bool needUi = false;
    bool needNotify = false;
    bool needPresetList = false;

    if (ev.connChanged) {
        Serial.printf("[BLE] Connected=%d\n", g_ble.isConnected());
        needUi = true;
        needNotify = true;
        if (g_ble.isConnected()) {
            needPresetList = true;
        }
    }

    if (ev.transferStarted) {
        g_state = AppState::RECEIVING;
        g_errorMsg.clear();
        needUi = true;
        needNotify = true;
    }

    if (ev.transferError) {
        g_state = AppState::ERROR;
        g_errorMsg = g_ble.getLastError();
        Serial.printf("[BLE] Transfer error: %s\n", g_errorMsg.c_str());
        needUi = true;
        needNotify = true;
    }

    if (ev.payloadReady) {
        CompletedTransfer xfer;
        if (g_ble.consumeCompletedTransfer(xfer)) {
            std::string saveErr;
            uint8_t savedId = g_store.savePreset(
                xfer.requestedId, xfer.title, xfer.text, xfer.cfg, saveErr);
            if (savedId > 0) {
                g_typedChars = 0;
                g_errorMsg.clear();
                g_state = AppState::READY;
                Serial.printf("[FS] Saved preset #%u (%s): %u bytes\n",
                              static_cast<unsigned>(savedId),
                              xfer.title.c_str(),
                              static_cast<unsigned>(xfer.text.size()));
            } else {
                g_errorMsg = saveErr;
                g_state = AppState::ERROR;
                Serial.printf("[FS] Save failed: %s\n", saveErr.c_str());
            }
        }
        needUi = true;
        needNotify = true;
        needPresetList = true;
    }

    if (ev.cmdClear) {
        g_store.clearAll();
        g_typedChars = 0;
        g_errorMsg.clear();
        g_state = AppState::IDLE;
        needUi = true;
        needNotify = true;
        needPresetList = true;
    }

    if (ev.cmdSelectPreset) {
        if (g_store.selectById(ev.selectId)) {
            g_typedChars = 0;
            g_errorMsg.clear();
            g_state = AppState::READY;
            needUi = true;
        }
        needNotify = true;
    }

    if (ev.cmdDeletePreset) {
        if (g_store.deletePreset(ev.deleteId)) {
            g_typedChars = 0;
            g_errorMsg.clear();
            g_state = (g_store.count() > 0) ? AppState::READY : AppState::IDLE;
            needUi = true;
        }
        needNotify = true;
        needPresetList = true;
    }

    if (ev.cmdNextPreset) {
        if (g_store.count() > 0) {
            g_store.selectNext();
            g_typedChars = 0;
            g_errorMsg.clear();
            g_state = AppState::READY;
            needUi = true;
        }
        needNotify = true;
    }

    if (ev.cmdListPresets) {
        needPresetList = true;
    }

    if (ev.cmdPingCh9329) {
        g_chInfo = g_hid.queryInfo(150);
        needUi = true;
        needNotify = true;
    }

    if (ev.cmdToggleSwap) {
        g_swapButtons = !g_swapButtons;
        g_prefs.putBool("swapBtn", g_swapButtons);
        updateStopPinAssignment();
        Serial.printf("[BTN] Swap buttons -> %d\n", g_swapButtons);
        needUi = true;
        needNotify = true;
    }

    if (ev.cmdStatus) {
        needNotify = true;
    }

    if (ev.cmdStop) {
        handleStopOrNextTrigger(false);
    }

    if (needUi) {
        refreshDisplay(false);
    }
    if (needNotify) {
        sendBleStatus();
    }
    if (needPresetList) {
        sendBlePresetList();
    }

    if (ev.cmdStart) {
        handleStartTrigger();
    }

    // --- 2. Poll Physical Side Buttons ---
    int bootAction = g_btnBoot.poll(0);
    int pwrAction  = g_btnPwr.poll(PWR_LONG_PRESS_MS);

    if (pwrAction == 2) {
        powerOffDevice();
    }

    const int topAction = g_swapButtons ? pwrAction : bootAction;
    const int btmAction = g_swapButtons ? bootAction : pwrAction;

    if (topAction == 1) {
        Serial.println("[BTN] TOP button pressed -> START injection");
        handleStartTrigger();
    } else if (btmAction == 1) {
        Serial.println("[BTN] BOTTOM button pressed -> STOP / NEXT preset");
        handleStopOrNextTrigger(true);
    }

    // Periodic CH9329 USB status refresh every 15s while idle
    static uint32_t lastProbeMs = 0;
    if ((millis() - lastProbeMs) > 15000) {
        lastProbeMs = millis();
        Ch9329Info info = g_hid.queryInfo(80);
        if (info.responding != g_chInfo.responding || info.usbConnected != g_chInfo.usbConnected) {
            g_chInfo = info;
            refreshDisplay(false);
            sendBleStatus();
        }
    }

    delay(10);
}
