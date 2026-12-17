#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "config.h"

struct BleEvents {
    bool payloadReady    = false;
    bool transferStarted = false;
    bool transferError   = false;
    bool cmdStart        = false;
    bool cmdStop         = false;
    bool cmdClear        = false;
    bool cmdStatus       = false;
    bool cmdPingCh9329   = false;
    bool cmdToggleSwap   = false;
    bool cmdListPresets  = false;
    bool cmdSelectPreset = false;
    bool cmdDeletePreset = false;
    bool cmdNextPreset   = false;
    uint8_t selectId     = 0;
    uint8_t deleteId     = 0;
    bool connChanged     = false;
};

struct CompletedTransfer {
    uint8_t requestedId = 0;  // 0 = create new preset, >0 = overwrite slot ID
    std::string title;
    std::string text;
    TypingConfig cfg{};
};

class BleServiceManager {
public:
    void begin(const char* deviceName);

    bool isConnected() const;

    // Pop pending events accumulated from BLE callbacks (thread-safe)
    BleEvents consumeEvents();

    // Pop the latest verified incoming text transfer (thread-safe)
    bool consumeCompletedTransfer(CompletedTransfer& out);

    std::string getLastError() const;

    // Send JSON notification to connected Web Bluetooth client
    void notifyJson(const char* jsonStr);

private:
    friend class RxCharCallbacks;
    friend class ServerCallbacks;

    void handleRxPacket(const uint8_t* data, size_t len);
    void handleBegin(const uint8_t* payload, size_t len);
    void handleChunk(const uint8_t* payload, size_t len);
    void handleEnd();
    void handleControl(const uint8_t* payload, size_t len);
    void setConnected(bool connected);
};
