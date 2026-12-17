#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>

#include "config.h"

struct UiSnapshot {
    AppState state       = AppState::IDLE;
    bool bleActive       = false;
    bool bleConnected    = false;
    bool ch9329Ok        = false;
    bool ch9329Usb       = false;
    bool swapButtons     = false;
    int batteryPercent   = -1;   // -1 if unknown / USB only
    size_t presetCount   = 0;
    int presetIndex      = -1;   // 0-based index of selected preset
    std::string title;           // ASCII-safe active preset title
    size_t loadedBytes   = 0;
    size_t loadedChars   = 0;
    size_t typedChars    = 0;
    std::string preview;         // Short ASCII-safe preview snippet
    std::string errorMsg;
};

class EpaperUi {
public:
    void begin();
    void render(const UiSnapshot& snap, bool forceFullRefresh = false);
    void showPowerOff();

private:
    void drawFrame(const UiSnapshot& snap);
    uint8_t partialCount_ = 0;
    bool initialized_ = false;
};
