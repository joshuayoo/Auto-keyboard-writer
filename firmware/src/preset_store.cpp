#include "preset_store.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>

#include "keymap.h"

namespace {

constexpr const char* PRESETS_DIR   = "/presets";
constexpr const char* INDEX_PATH    = "/presets/index.json";

}  // namespace

std::string PresetStore::textFilePath(uint8_t id) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%s/%u.txt", PRESETS_DIR, static_cast<unsigned>(id));
    return std::string(buf);
}

std::string PresetStore::makeAsciiLabel(const std::string& utf8, size_t maxLen, const char* fallbackKr) {
    std::string out;
    bool hasNonAscii = false;
    size_t offset = 0;
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(utf8.data());
    while (offset < utf8.size() && out.size() < maxLen) {
        uint32_t cp = nextUtf8Codepoint(ptr, utf8.size(), offset);
        if (cp == '\r' || cp == '\n' || cp == '\t') {
            if (!out.empty() && out.back() != ' ') out.push_back(' ');
        } else if (cp >= 0x20 && cp <= 0x7E) {
            out.push_back(static_cast<char>(cp));
        } else if (cp > 0x7F) {
            hasNonAscii = true;
        }
    }
    // Trim trailing spaces
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    if (out.empty()) {
        return hasNonAscii ? std::string(fallbackKr) : std::string("");
    }
    if (hasNonAscii && out.size() + 5 <= maxLen) {
        return "[KR] " + out;
    }
    return out;
}

bool PresetStore::begin() {
    if (!LittleFS.begin(true)) {
        Serial.println("[FS] LittleFS mount failed!");
        mounted_ = false;
        return false;
    }
    mounted_ = true;
    if (!LittleFS.exists(PRESETS_DIR)) {
        LittleFS.mkdir(PRESETS_DIR);
    }
    loadIndex();
    Serial.printf("[FS] LittleFS ready: %u presets loaded, activeId=%u\n",
                  static_cast<unsigned>(presets_.size()),
                  static_cast<unsigned>(activeId_));
    return true;
}

int PresetStore::activeIndex() const {
    for (size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].id == activeId_) {
            return static_cast<int>(i);
        }
    }
    return presets_.empty() ? -1 : 0;
}

const PresetMeta* PresetStore::activePreset() const {
    int idx = activeIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= presets_.size()) {
        return nullptr;
    }
    return &presets_[idx];
}

bool PresetStore::selectById(uint8_t id) {
    for (const auto& p : presets_) {
        if (p.id == id) {
            activeId_ = id;
            saveIndex();
            return true;
        }
    }
    return false;
}

bool PresetStore::selectNext() {
    if (presets_.empty()) {
        activeId_ = 0;
        return false;
    }
    int idx = activeIndex();
    size_t nextIdx = (idx < 0) ? 0 : (static_cast<size_t>(idx) + 1) % presets_.size();
    activeId_ = presets_[nextIdx].id;
    saveIndex();
    return true;
}

uint8_t PresetStore::allocateNewId() const {
    for (uint16_t candidate = 1; candidate <= 250; ++candidate) {
        bool used = false;
        for (const auto& p : presets_) {
            if (p.id == candidate) {
                used = true;
                break;
            }
        }
        if (!used) {
            return static_cast<uint8_t>(candidate);
        }
    }
    return 0;
}

uint8_t PresetStore::savePreset(uint8_t requestedId,
                                const std::string& title,
                                const std::string& utf8Text,
                                const TypingConfig& cfg,
                                std::string& outErr) {
    if (!mounted_) {
        outErr = "LittleFS not mounted";
        return 0;
    }
    if (utf8Text.empty() || utf8Text.size() > MAX_PAYLOAD_BYTES) {
        outErr = "Invalid payload size";
        return 0;
    }

    int existingIdx = -1;
    if (requestedId > 0) {
        for (size_t i = 0; i < presets_.size(); ++i) {
            if (presets_[i].id == requestedId) {
                existingIdx = static_cast<int>(i);
                break;
            }
        }
    }

    if (existingIdx < 0 && presets_.size() >= MAX_PRESETS) {
        outErr = "Max 16 presets reached";
        return 0;
    }

    uint8_t id = (existingIdx >= 0) ? requestedId : allocateNewId();
    if (id == 0) {
        outErr = "No slot ID available";
        return 0;
    }

    // Write full text body to /presets/<id>.txt
    std::string path = textFilePath(id);
    File f = LittleFS.open(path.c_str(), FILE_WRITE);
    if (!f) {
        outErr = "Failed to open flash file";
        return 0;
    }
    size_t written = f.write(reinterpret_cast<const uint8_t*>(utf8Text.data()), utf8Text.size());
    f.close();
    if (written != utf8Text.size()) {
        LittleFS.remove(path.c_str());
        outErr = "Flash write incomplete (full?)";
        return 0;
    }

    // Build metadata entry
    PresetMeta meta;
    meta.id = id;
    std::string cleanTitle = title;
    if (cleanTitle.size() > MAX_TITLE_BYTES) {
        cleanTitle.resize(MAX_TITLE_BYTES);
    }
    if (cleanTitle.empty()) {
        char defTitle[24];
        snprintf(defTitle, sizeof(defTitle), "Preset #%u", static_cast<unsigned>(id));
        cleanTitle = defTitle;
    }
    meta.title = cleanTitle;

    char krTitleFallback[24];
    snprintf(krTitleFallback, sizeof(krTitleFallback), "KR Preset #%u", static_cast<unsigned>(id));
    meta.asciiTitle = makeAsciiLabel(cleanTitle, 18, krTitleFallback);
    meta.preview    = makeAsciiLabel(utf8Text, 26, "[Korean UTF-8 Text]");
    meta.bytes      = utf8Text.size();
    meta.chars      = countUtf8Chars(reinterpret_cast<const uint8_t*>(utf8Text.data()), utf8Text.size());
    meta.cfg        = cfg;

    if (existingIdx >= 0) {
        presets_[existingIdx] = meta;
    } else {
        presets_.push_back(meta);
    }
    activeId_ = id;

    if (!saveIndex()) {
        outErr = "Failed to save preset index";
        return 0;
    }

    return id;
}

bool PresetStore::loadText(uint8_t id, std::string& outText) const {
    outText.clear();
    if (!mounted_ || id == 0) return false;

    std::string path = textFilePath(id);
    File f = LittleFS.open(path.c_str(), FILE_READ);
    if (!f) return false;

    size_t sz = f.size();
    if (sz == 0 || sz > MAX_PAYLOAD_BYTES) {
        f.close();
        return false;
    }
    outText.resize(sz);
    size_t readLen = f.read(reinterpret_cast<uint8_t*>(&outText[0]), sz);
    f.close();
    if (readLen != sz) {
        outText.clear();
        return false;
    }
    return true;
}

bool PresetStore::deletePreset(uint8_t id) {
    if (!mounted_) return false;
    for (size_t i = 0; i < presets_.size(); ++i) {
        if (presets_[i].id == id) {
            LittleFS.remove(textFilePath(id).c_str());
            presets_.erase(presets_.begin() + i);
            if (activeId_ == id) {
                if (presets_.empty()) {
                    activeId_ = 0;
                } else {
                    size_t newIdx = (i < presets_.size()) ? i : (presets_.size() - 1);
                    activeId_ = presets_[newIdx].id;
                }
            }
            saveIndex();
            return true;
        }
    }
    return false;
}

void PresetStore::clearAll() {
    if (!mounted_) return;
    for (const auto& p : presets_) {
        LittleFS.remove(textFilePath(p.id).c_str());
    }
    presets_.clear();
    activeId_ = 0;
    LittleFS.remove(INDEX_PATH);
}

bool PresetStore::loadIndex() {
    presets_.clear();
    activeId_ = 0;
    if (!mounted_ || !LittleFS.exists(INDEX_PATH)) {
        return false;
    }

    File f = LittleFS.open(INDEX_PATH, FILE_READ);
    if (!f) return false;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) {
        Serial.printf("[FS] index.json parse error: %s\n", err.c_str());
        return false;
    }

    activeId_ = doc["activeId"] | 0;
    JsonArray arr = doc["items"].as<JsonArray>();
    for (JsonObject obj : arr) {
        PresetMeta m;
        m.id         = obj["id"] | 0;
        m.title      = obj["title"] | "";
        m.asciiTitle = obj["asciiTitle"] | "";
        m.preview    = obj["preview"] | "";
        m.bytes      = obj["bytes"] | 0;
        m.chars      = obj["chars"] | 0;
        m.cfg.keyDelayMs           = obj["delay"] | DEFAULT_KEY_DELAY_MS;
        m.cfg.keyHoldMs            = obj["hold"]  | DEFAULT_KEY_HOLD_MS;
        m.cfg.imeMode              = static_cast<ImeToggleMode>(obj["ime"] | 1);
        m.cfg.startInKorean        = (obj["startKr"] | 0) != 0;
        m.cfg.shiftEnterForNewline = (obj["enterMode"] | 0) != 0;

        if (m.id > 0 && LittleFS.exists(textFilePath(m.id).c_str())) {
            presets_.push_back(m);
        }
        if (presets_.size() >= MAX_PRESETS) break;
    }

    // Ensure activeId points to an existing preset
    if (!presets_.empty()) {
        bool found = false;
        for (const auto& p : presets_) {
            if (p.id == activeId_) { found = true; break; }
        }
        if (!found) activeId_ = presets_[0].id;
    } else {
        activeId_ = 0;
    }
    return true;
}

bool PresetStore::saveIndex() {
    if (!mounted_) return false;
    JsonDocument doc;
    doc["activeId"] = activeId_;
    JsonArray arr = doc["items"].to<JsonArray>();
    for (const auto& m : presets_) {
        JsonObject obj = arr.add<JsonObject>();
        obj["id"]         = m.id;
        obj["title"]      = m.title;
        obj["asciiTitle"] = m.asciiTitle;
        obj["preview"]    = m.preview;
        obj["bytes"]      = m.bytes;
        obj["chars"]      = m.chars;
        obj["delay"]      = m.cfg.keyDelayMs;
        obj["hold"]       = m.cfg.keyHoldMs;
        obj["ime"]        = static_cast<uint8_t>(m.cfg.imeMode);
        obj["startKr"]    = m.cfg.startInKorean ? 1 : 0;
        obj["enterMode"]  = m.cfg.shiftEnterForNewline ? 1 : 0;
    }

    File f = LittleFS.open(INDEX_PATH, FILE_WRITE);
    if (!f) return false;
    size_t n = serializeJson(doc, f);
    f.close();
    return n > 0;
}
