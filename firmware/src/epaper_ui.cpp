#include "epaper_ui.h"

#include <Arduino.h>
#include <SPI.h>
#include <GxEPD2_BW.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>

namespace {

// Waveshare ESP32-S3-ePaper-1.54 (200x200 B/W, SSD1681 panel GDEY0154D67)
GxEPD2_BW<GxEPD2_154_D67, GxEPD2_154_D67::HEIGHT> g_epd(
    GxEPD2_154_D67(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));

const char* stateLabel(AppState s) {
    switch (s) {
        case AppState::IDLE:      return "WAIT BLE";
        case AppState::RECEIVING: return "SAVING...";
        case AppState::READY:     return "READY";
        case AppState::INJECTING: return "INJECTING";
        case AppState::STOPPED:   return "STOPPED";
        case AppState::DONE:      return "DONE!";
        case AppState::ERROR:     return "ERROR";
        default:                  return "UNKNOWN";
    }
}

void drawCenteredText(int16_t y, const char* text, const GFXfont* font, uint16_t color) {
    g_epd.setFont(font);
    g_epd.setTextColor(color);
    int16_t x1, y1;
    uint16_t w, h;
    g_epd.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
    int16_t x = (200 - static_cast<int16_t>(w)) / 2 - x1;
    g_epd.setCursor(x, y);
    g_epd.print(text);
}

}  // namespace

void EpaperUi::begin() {
    // Enable 3.3V power rail for e-Paper panel (Active LOW)
    pinMode(PIN_EPD_PWR, OUTPUT);
    digitalWrite(PIN_EPD_PWR, LOW);
    delay(50);

    SPI.begin(PIN_EPD_SCK, -1, PIN_EPD_MOSI, PIN_EPD_CS);
    g_epd.init(115200, true, 2, false);
    g_epd.setRotation(0);
    g_epd.setTextWrap(false);
    initialized_ = true;
    partialCount_ = 0;
}

void EpaperUi::render(const UiSnapshot& snap, bool forceFullRefresh) {
    if (!initialized_) return;

    bool useFull = forceFullRefresh || (partialCount_ == 0) || (partialCount_ >= 12);
    if (useFull) {
        g_epd.setFullWindow();
        partialCount_ = 1;
    } else {
        g_epd.setPartialWindow(0, 0, 200, 200);
        partialCount_++;
    }

    g_epd.firstPage();
    do {
        drawFrame(snap);
    } while (g_epd.nextPage());
}

void EpaperUi::drawFrame(const UiSnapshot& snap) {
    g_epd.fillScreen(GxEPD_WHITE);

    // --- Top Status Bar (y = 0..22) ---
    g_epd.fillRect(0, 0, 200, 22, GxEPD_BLACK);
    g_epd.setFont(nullptr);
    g_epd.setTextSize(1);
    g_epd.setTextColor(GxEPD_WHITE);

    g_epd.setCursor(6, 7);
    if (!snap.bleActive) {
        g_epd.print("BLE:OFF ");
    } else {
        g_epd.print(snap.bleConnected ? "BLE:LINK" : "BLE:ADV ");
    }

    g_epd.setCursor(74, 7);
    if (snap.ch9329Ok) {
        g_epd.print(snap.ch9329Usb ? "HID:USB" : "HID:OK ");
    } else {
        g_epd.print("HID:TX ");
    }

    g_epd.setCursor(150, 7);
    if (snap.batteryPercent >= 0) {
        g_epd.printf("B:%3d%%", snap.batteryPercent);
    } else {
        g_epd.print("USB   ");
    }

    // --- Main State Badge (y = 28..60) ---
    const char* badgeText = stateLabel(snap.state);
    if (snap.state == AppState::IDLE && !snap.bleActive) {
        badgeText = "NO TEXT";
    } else if (snap.bleActive && snap.state != AppState::INJECTING &&
               snap.state != AppState::RECEIVING && snap.state != AppState::ERROR) {
        badgeText = snap.bleConnected ? "BLE LINK" : "BLE ON";
    }
    const bool invertBadge = (snap.state == AppState::INJECTING || snap.state == AppState::ERROR || snap.bleActive);
    if (invertBadge) {
        g_epd.fillRoundRect(10, 28, 180, 32, 5, GxEPD_BLACK);
        drawCenteredText(51, badgeText, &FreeSansBold12pt7b, GxEPD_WHITE);
    } else {
        g_epd.drawRoundRect(10, 28, 180, 32, 5, GxEPD_BLACK);
        g_epd.drawRoundRect(11, 29, 178, 30, 4, GxEPD_BLACK);
        drawCenteredText(51, badgeText, &FreeSansBold12pt7b, GxEPD_BLACK);
    }

    // --- Body Info (y = 66..144) ---
    g_epd.setFont(nullptr);
    g_epd.setTextSize(1);
    g_epd.setTextColor(GxEPD_BLACK);

    if (snap.state == AppState::ERROR) {
        g_epd.setCursor(10, 78);
        g_epd.print("Error:");
        g_epd.setCursor(10, 94);
        g_epd.print(snap.errorMsg.substr(0, 28).c_str());
    } else if (snap.presetCount == 0 && snap.state != AppState::RECEIVING) {
        if (!snap.bleActive) {
            g_epd.setCursor(12, 78);
            g_epd.print("No presets saved yet.");
            g_epd.setCursor(12, 96);
            g_epd.print("Hold TOP button (1.5s)");
            g_epd.setCursor(12, 112);
            g_epd.print("to turn Bluetooth ON.");
        } else {
            g_epd.setCursor(12, 78);
            g_epd.print("Bluetooth Ready!");
            g_epd.setCursor(12, 96);
            g_epd.print("Device: " BLE_DEVICE_NAME);
            g_epd.setCursor(12, 112);
            g_epd.print("Send .txt from Web Page");
            g_epd.setCursor(12, 128);
            g_epd.print("Hold TOP to turn BLE OFF");
        }
    } else {
        // Active slot header strip: "[2/5] My Title"
        g_epd.fillRect(10, 66, 180, 16, GxEPD_BLACK);
        g_epd.setTextColor(GxEPD_WHITE);
        g_epd.setCursor(14, 70);
        unsigned shownIdx = (snap.presetIndex >= 0) ? static_cast<unsigned>(snap.presetIndex + 1) : 1;
        g_epd.printf("[%u/%u] %s",
                     shownIdx,
                     static_cast<unsigned>(snap.presetCount),
                     snap.title.substr(0, 20).c_str());

        g_epd.setTextColor(GxEPD_BLACK);
        g_epd.setCursor(10, 88);
        g_epd.printf("Size: %u chars (%u B)",
                     static_cast<unsigned>(snap.loadedChars),
                     static_cast<unsigned>(snap.loadedBytes));

        // Progress Bar
        int pct = 0;
        if (snap.loadedChars > 0) {
            pct = static_cast<int>((snap.typedChars * 100) / snap.loadedChars);
            if (pct > 100) pct = 100;
        }
        g_epd.drawRect(10, 102, 146, 13, GxEPD_BLACK);
        int fillW = (142 * pct) / 100;
        if (fillW > 0) {
            g_epd.fillRect(12, 104, fillW, 9, GxEPD_BLACK);
        }
        g_epd.setCursor(162, 105);
        g_epd.printf("%3d%%", pct);

        // Preview snippet
        g_epd.setCursor(10, 122);
        if (!snap.preview.empty()) {
            g_epd.print("> ");
            g_epd.print(snap.preview.substr(0, 27).c_str());
        }
    }

    // --- Divider & Dynamic Button Legend (y = 148..199) ---
    g_epd.drawFastHLine(0, 148, 200, GxEPD_BLACK);
    g_epd.drawFastHLine(0, 149, 200, GxEPD_BLACK);

    const bool showNext = (snap.state != AppState::INJECTING && snap.presetCount > 1);

    // Top button row
    g_epd.fillTriangle(12, 166, 17, 157, 22, 166, GxEPD_BLACK);
    g_epd.setFont(&FreeSansBold9pt7b);
    g_epd.setCursor(28, 167);
    g_epd.print("START");
    g_epd.setFont(nullptr);
    g_epd.setCursor(98, 159);
    g_epd.print(snap.bleActive ? "Hold:BLE OFF" : "Hold:BLE ON");

    // Bottom button row: STOP while injecting, NEXT when idle with >1 presets
    g_epd.fillTriangle(12, 181, 22, 181, 17, 190, GxEPD_BLACK);
    g_epd.setFont(&FreeSansBold9pt7b);
    g_epd.setCursor(28, 191);
    g_epd.print(showNext ? "NEXT" : "STOP");
    g_epd.setFont(nullptr);
    g_epd.setCursor(98, 183);
    g_epd.print(snap.state == AppState::INJECTING ? "Press:STOP" : "Hold:OFF");
}

void EpaperUi::showPowerOff() {
    if (!initialized_) return;
    g_epd.setFullWindow();
    g_epd.firstPage();
    do {
        g_epd.fillScreen(GxEPD_WHITE);
        drawCenteredText(95, "POWER OFF", &FreeSansBold12pt7b, GxEPD_BLACK);
        g_epd.setFont(nullptr);
        g_epd.setTextSize(1);
        g_epd.setCursor(32, 118);
        g_epd.print("Hold PWR to turn on");
    } while (g_epd.nextPage());
    g_epd.hibernate();
}
