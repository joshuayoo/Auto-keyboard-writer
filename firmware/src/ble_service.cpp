#include "ble_service.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "keymap.h"

namespace {

SemaphoreHandle_t g_mutex = nullptr;
NimBLEServer* g_server = nullptr;
NimBLECharacteristic* g_txChar = nullptr;

volatile bool g_active = false;
volatile bool g_connected = false;
BleEvents g_events{};

// Receiving scratch buffer
bool g_receiving = false;
std::string g_rxBuf;
std::string g_rxTitle;
uint8_t g_rxRequestedId = 0;
size_t g_expectedLen = 0;
uint32_t g_expectedCrc = 0;
uint16_t g_expectedSeq = 0;
TypingConfig g_rxCfg{};

// Completed verified transfer awaiting persistence in main loop
bool g_hasCompleted = false;
CompletedTransfer g_completed{};
std::string g_lastError;

void lock() {
    if (g_mutex) xSemaphoreTake(g_mutex, portMAX_DELAY);
}

void unlock() {
    if (g_mutex) xSemaphoreGive(g_mutex);
}

}  // namespace

class ServerCallbacks : public NimBLEServerCallbacks {
public:
    explicit ServerCallbacks(BleServiceManager* mgr = nullptr) : mgr_(mgr) {}
    void setManager(BleServiceManager* mgr) { mgr_ = mgr; }

    void onConnect(NimBLEServer* /*pServer*/) override {
        if (mgr_) mgr_->setConnected(true);
    }

    void onDisconnect(NimBLEServer* /*pServer*/) override {
        if (mgr_) mgr_->setConnected(false);
        if (g_active) {
            NimBLEDevice::startAdvertising();
        }
    }

private:
    BleServiceManager* mgr_;
};

class RxCharCallbacks : public NimBLECharacteristicCallbacks {
public:
    explicit RxCharCallbacks(BleServiceManager* mgr = nullptr) : mgr_(mgr) {}
    void setManager(BleServiceManager* mgr) { mgr_ = mgr; }

    void onWrite(NimBLECharacteristic* pCharacteristic) override {
        std::string val = pCharacteristic->getValue();
        if (mgr_ && !val.empty()) {
            mgr_->handleRxPacket(reinterpret_cast<const uint8_t*>(val.data()), val.size());
        }
    }

private:
    BleServiceManager* mgr_;
};

namespace {
ServerCallbacks g_serverCb;
RxCharCallbacks g_rxCb;
}  // namespace

void BleServiceManager::start(const char* deviceName) {
    if (g_active) return;

    if (!g_mutex) {
        g_mutex = xSemaphoreCreateMutex();
    }

    lock();
    g_receiving = false;
    g_rxBuf.clear();
    g_connected = false;
    g_active = true;
    unlock();

    g_serverCb.setManager(this);
    g_rxCb.setManager(this);

    NimBLEDevice::init(deviceName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);
    NimBLEDevice::setMTU(247);

    g_server = NimBLEDevice::createServer();
    g_server->setCallbacks(&g_serverCb);

    NimBLEService* service = g_server->createService(BLE_SERVICE_UUID);

    NimBLECharacteristic* rxChar = service->createCharacteristic(
        BLE_CHAR_RX_UUID,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    rxChar->setCallbacks(&g_rxCb);

    g_txChar = service->createCharacteristic(
        BLE_CHAR_TX_UUID,
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    g_txChar->setValue("{\"t\":\"ack\",\"ok\":1}");

    service->start();

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->addServiceUUID(BLE_SERVICE_UUID);
    adv->setScanResponse(true);
    adv->setMinPreferred(0x06);
    adv->setMaxPreferred(0x12);
    NimBLEDevice::startAdvertising();
}

void BleServiceManager::stop() {
    if (!g_active) return;

    lock();
    g_active = false;
    g_connected = false;
    g_receiving = false;
    g_rxBuf.clear();
    unlock();

    NimBLEDevice::stopAdvertising();
    if (g_server) {
        auto peers = g_server->getPeerDevices();
        for (uint16_t handle : peers) {
            g_server->disconnect(handle);
        }
    }
    delay(40);
    NimBLEDevice::deinit(true);
    g_server = nullptr;
    g_txChar = nullptr;
}

bool BleServiceManager::isActive() const {
    return g_active;
}

bool BleServiceManager::isConnected() const {
    return g_active && g_connected;
}

void BleServiceManager::setConnected(bool connected) {
    lock();
    g_connected = connected;
    g_events.connChanged = true;
    if (!connected && g_receiving) {
        g_receiving = false;
        g_rxBuf.clear();
    }
    unlock();
}

BleEvents BleServiceManager::consumeEvents() {
    lock();
    BleEvents copy = g_events;
    g_events = BleEvents{};
    unlock();
    return copy;
}

bool BleServiceManager::consumeCompletedTransfer(CompletedTransfer& out) {
    lock();
    if (!g_hasCompleted) {
        unlock();
        return false;
    }
    out = std::move(g_completed);
    g_completed = CompletedTransfer{};
    g_hasCompleted = false;
    unlock();
    return true;
}

std::string BleServiceManager::getLastError() const {
    lock();
    std::string e = g_lastError;
    unlock();
    return e;
}

void BleServiceManager::notifyJson(const char* jsonStr) {
    if (!g_active || !g_txChar || !jsonStr) return;
    g_txChar->setValue(reinterpret_cast<const uint8_t*>(jsonStr), strlen(jsonStr));
    if (g_connected) {
        g_txChar->notify();
    }
}

void BleServiceManager::handleRxPacket(const uint8_t* data, size_t len) {
    if (len == 0) return;
    uint8_t op = data[0];
    const uint8_t* payload = data + 1;
    size_t payloadLen = len - 1;

    switch (op) {
        case OP_BEGIN:
            handleBegin(payload, payloadLen);
            break;
        case OP_CHUNK:
            handleChunk(payload, payloadLen);
            break;
        case OP_END:
            handleEnd();
            break;
        case OP_CONTROL:
            handleControl(payload, payloadLen);
            break;
        default:
            break;
    }
}

void BleServiceManager::handleBegin(const uint8_t* payload, size_t len) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload, len);

    lock();
    if (err) {
        g_receiving = false;
        g_rxBuf.clear();
        g_lastError = "Invalid BEGIN JSON";
        g_events.transferError = true;
        unlock();
        return;
    }

    size_t totalLen = doc["len"] | 0;
    if (totalLen == 0 || totalLen > MAX_PAYLOAD_BYTES) {
        g_receiving = false;
        g_rxBuf.clear();
        g_lastError = (totalLen == 0) ? "Empty text" : "Text exceeds 64KB limit";
        g_events.transferError = true;
        unlock();
        return;
    }

    g_expectedLen   = totalLen;
    g_expectedCrc   = doc["crc"] | 0u;
    g_expectedSeq   = 0;
    g_rxRequestedId = doc["id"] | 0;
    g_rxTitle       = doc["title"] | "";
    if (g_rxTitle.size() > MAX_TITLE_BYTES) {
        g_rxTitle.resize(MAX_TITLE_BYTES);
    }

    g_rxCfg.keyDelayMs = constrain(doc["delay"] | DEFAULT_KEY_DELAY_MS, 5, 500);
    g_rxCfg.keyHoldMs  = constrain(doc["hold"]  | DEFAULT_KEY_HOLD_MS,  5, 200);
    uint8_t imeVal     = doc["ime"] | static_cast<uint8_t>(ImeToggleMode::RIGHT_ALT);
    if (imeVal > static_cast<uint8_t>(ImeToggleMode::CAPS_LOCK)) {
        imeVal = static_cast<uint8_t>(ImeToggleMode::RIGHT_ALT);
    }
    g_rxCfg.imeMode              = static_cast<ImeToggleMode>(imeVal);
    g_rxCfg.startInKorean        = (doc["startKr"] | 0) != 0;
    g_rxCfg.shiftEnterForNewline = (doc["enterMode"] | 0) != 0;

    g_rxBuf.clear();
    g_rxBuf.reserve(totalLen);
    g_receiving = true;
    g_lastError.clear();
    g_events.transferStarted = true;
    unlock();
}

void BleServiceManager::handleChunk(const uint8_t* payload, size_t len) {
    if (len < 2) return;
    uint16_t seq = static_cast<uint16_t>(payload[0]) | (static_cast<uint16_t>(payload[1]) << 8);
    const char* chunkData = reinterpret_cast<const char*>(payload + 2);
    size_t chunkLen = len - 2;

    lock();
    if (!g_receiving) {
        unlock();
        return;
    }
    if (seq != g_expectedSeq) {
        g_receiving = false;
        g_rxBuf.clear();
        g_lastError = "Chunk sequence mismatch";
        g_events.transferError = true;
        unlock();
        return;
    }
    if (g_rxBuf.size() + chunkLen > MAX_PAYLOAD_BYTES) {
        g_receiving = false;
        g_rxBuf.clear();
        g_lastError = "Buffer overflow";
        g_events.transferError = true;
        unlock();
        return;
    }

    g_rxBuf.append(chunkData, chunkLen);
    g_expectedSeq++;
    unlock();
}

void BleServiceManager::handleEnd() {
    lock();
    if (!g_receiving) {
        unlock();
        return;
    }
    g_receiving = false;

    if (g_rxBuf.size() != g_expectedLen) {
        g_rxBuf.clear();
        g_lastError = "Length mismatch";
        g_events.transferError = true;
        unlock();
        return;
    }

    uint32_t actualCrc = computeCrc32(reinterpret_cast<const uint8_t*>(g_rxBuf.data()), g_rxBuf.size());
    if (actualCrc != g_expectedCrc) {
        g_rxBuf.clear();
        g_lastError = "CRC32 checksum failed";
        g_events.transferError = true;
        unlock();
        return;
    }

    g_completed.requestedId = g_rxRequestedId;
    g_completed.title       = g_rxTitle;
    g_completed.text        = std::move(g_rxBuf);
    g_completed.cfg         = g_rxCfg;
    g_hasCompleted          = true;
    g_rxBuf.clear();
    g_lastError.clear();
    g_events.payloadReady = true;
    unlock();
}

void BleServiceManager::handleControl(const uint8_t* payload, size_t len) {
    if (len < 1) return;
    lock();
    switch (payload[0]) {
        case CTRL_CLEAR:
            g_events.cmdClear = true;
            break;
        case CTRL_LIST_PRESETS:
            g_events.cmdListPresets = true;
            break;
        case CTRL_SELECT_PRESET:
            if (len >= 2) {
                g_events.cmdSelectPreset = true;
                g_events.selectId = payload[1];
            }
            break;
        case CTRL_DELETE_PRESET:
            if (len >= 2) {
                g_events.cmdDeletePreset = true;
                g_events.deleteId = payload[1];
            }
            break;
        default:
            break;
    }
    unlock();
}
