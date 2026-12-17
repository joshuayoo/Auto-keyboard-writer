#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

#include "config.h"

struct PresetMeta {
    uint8_t id = 0;           // Stable unique ID (1..255)
    std::string title;        // User-friendly name (UTF-8)
    std::string asciiTitle;   // ASCII-safe title for 200x200 e-Paper GFX font
    std::string preview;      // Short ASCII-safe preview snippet
    size_t bytes = 0;
    size_t chars = 0;
    TypingConfig cfg{};
};

class PresetStore {
public:
    bool begin();

    size_t count() const { return presets_.size(); }
    const std::vector<PresetMeta>& list() const { return presets_; }

    // Active preset selection
    uint8_t activeId() const { return activeId_; }
    int activeIndex() const;  // 0-based index into list(), or -1 if empty
    const PresetMeta* activePreset() const;

    bool selectById(uint8_t id);
    bool selectNext();

    // Save a preset (if requestedId > 0 and exists -> overwrite; else create new slot).
    // Returns assigned preset ID (>0) on success, 0 on failure (e.g. full).
    uint8_t savePreset(uint8_t requestedId,
                       const std::string& title,
                       const std::string& utf8Text,
                       const TypingConfig& cfg,
                       std::string& outErr);

    // Load full UTF-8 text of a preset from LittleFS into outText
    bool loadText(uint8_t id, std::string& outText) const;

    bool deletePreset(uint8_t id);
    void clearAll();

    // Helper: create ASCII-safe label for e-Paper display
    static std::string makeAsciiLabel(const std::string& utf8, size_t maxLen, const char* fallbackKr);

private:
    bool loadIndex();
    bool saveIndex();
    uint8_t allocateNewId() const;
    static std::string textFilePath(uint8_t id);

    std::vector<PresetMeta> presets_;
    uint8_t activeId_ = 0;
    bool mounted_ = false;
};
