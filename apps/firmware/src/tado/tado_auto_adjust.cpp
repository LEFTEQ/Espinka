#include "tado/tado_auto_adjust.h"
#include <Preferences.h>
#include <stdarg.h>
#include <cmath>
#include "core/config.h"

namespace paperhome {

TadoAutoAdjust::TadoAutoAdjust()
    : _offsetCallback(nullptr)
    , _statusCallback(nullptr)
    , _lastUpdateTime(0) {
    // Initialize all config slots as invalid
    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        _configs[i] = AutoAdjustConfig();
    }
}

void TadoAutoAdjust::init() {
    log("Initializing Tado auto-adjust...");
    loadFromNVS();

    uint8_t activeCount = getActiveCount();
    if (activeCount > 0) {
        logf("Loaded %d zone configurations from NVS", activeCount);
    } else {
        log("No saved zone configurations found");
    }
}

void TadoAutoAdjust::update(float esp32Temp, const TadoZoneData* zones, uint8_t zoneCount) {
    uint32_t now = millis();

    // Only run control loop at configured interval
    if (now - _lastUpdateTime < UPDATE_INTERVAL_MS) {
        return;
    }
    _lastUpdateTime = now;

    // Process each enabled zone
    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        AutoAdjustConfig& config = _configs[i];

        if (!config.valid || !config.enabled) {
            continue;
        }

        // Skip if no device serial configured
        if (strlen(config.deviceSerial) == 0) {
            logf("Zone %s: No device serial configured, skipping", config.zoneName);
            continue;
        }

        // Find matching Tado zone to get current temperature
        float tadoTemp = 0;
        bool zoneFound = false;
        for (uint8_t z = 0; z < zoneCount; z++) {
            if (zones[z].id == config.zoneId) {
                tadoTemp = zones[z].currentTemp;
                zoneFound = true;
                break;
            }
        }

        if (!zoneFound || tadoTemp == 0) {
            logf("Zone %s: No Tado temperature data available", config.zoneName);
            continue;
        }

        // Calculate new offset
        float newOffset;
        if (calculateOffset(config, esp32Temp, tadoTemp, newOffset)) {
            // Need to adjust offset
            float oldOffset = config.lastOffset;
            logf("Zone %s: ESP32=%.1f°C, Tado=%.1f°C, Offset: %.1f -> %.1f°C",
                 config.zoneName, esp32Temp, tadoTemp, oldOffset, newOffset);

            // Update last values
            config.lastOffset = newOffset;
            config.lastTadoTemp = tadoTemp;
            config.lastAdjustTime = now;

            // Save to NVS (to survive reboot)
            saveToNVS();

            // Call callback to set offset on device
            if (_offsetCallback) {
                _offsetCallback(config.deviceSerial, newOffset);
            }

            // Publish status update
            if (_statusCallback) {
                AutoAdjustStatus status;
                status.zoneId = config.zoneId;
                strncpy(status.deviceSerial, config.deviceSerial, sizeof(status.deviceSerial) - 1);
                status.enabled = config.enabled;
                status.targetTemp = config.targetTemp;
                status.esp32Temp = esp32Temp;
                status.tadoTemp = tadoTemp;
                status.currentOffset = newOffset;
                status.lastAdjustTime = now;
                status.offsetDelta = newOffset - oldOffset;
                _statusCallback(status);
            }
        } else {
            // No adjustment needed, but still publish status periodically
            if (_statusCallback) {
                AutoAdjustStatus status;
                status.zoneId = config.zoneId;
                strncpy(status.deviceSerial, config.deviceSerial, sizeof(status.deviceSerial) - 1);
                status.enabled = config.enabled;
                status.targetTemp = config.targetTemp;
                status.esp32Temp = esp32Temp;
                status.tadoTemp = tadoTemp;
                status.currentOffset = config.lastOffset;
                status.lastAdjustTime = config.lastAdjustTime;
                status.offsetDelta = 0;
                _statusCallback(status);
            }
        }
    }
}

bool TadoAutoAdjust::setConfig(int32_t zoneId, const char* zoneName, const char* deviceSerial,
                                float targetTemp, bool enabled, float hysteresis) {
    int slot = findConfigSlot(zoneId);

    if (slot < 0) {
        // No existing slot, find empty one
        for (int i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
            if (!_configs[i].valid) {
                slot = i;
                break;
            }
        }
    }

    if (slot < 0) {
        log("ERROR: No available config slot for zone");
        return false;
    }

    AutoAdjustConfig& config = _configs[slot];
    config.zoneId = zoneId;
    strncpy(config.zoneName, zoneName, sizeof(config.zoneName) - 1);
    config.zoneName[sizeof(config.zoneName) - 1] = '\0';

    // Copy device serial if provided
    if (deviceSerial && strlen(deviceSerial) > 0) {
        strncpy(config.deviceSerial, deviceSerial, sizeof(config.deviceSerial) - 1);
        config.deviceSerial[sizeof(config.deviceSerial) - 1] = '\0';
    }

    config.targetTemp = targetTemp;
    config.hysteresis = hysteresis;
    config.enabled = enabled;
    config.valid = true;

    logf("Config set: Zone %s (ID: %ld), Device=%s, Enabled=%s, Hysteresis=%.1f°C",
         config.zoneName, config.zoneId, config.deviceSerial,
         config.enabled ? "yes" : "no", config.hysteresis);

    saveToNVS();
    return true;
}

void TadoAutoAdjust::removeConfig(int32_t zoneId) {
    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        if (_configs[i].valid && _configs[i].zoneId == zoneId) {
            logf("Removing config for zone %s (ID: %ld)", _configs[i].zoneName, zoneId);
            _configs[i] = AutoAdjustConfig();  // Reset to default
            saveToNVS();
            return;
        }
    }
}

const AutoAdjustConfig* TadoAutoAdjust::getConfig(int32_t zoneId) const {
    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        if (_configs[i].valid && _configs[i].zoneId == zoneId) {
            return &_configs[i];
        }
    }
    return nullptr;
}

uint8_t TadoAutoAdjust::getActiveCount() const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        if (_configs[i].valid) {
            count++;
        }
    }
    return count;
}

bool TadoAutoAdjust::getStatus(int32_t zoneId, float currentTemp, AutoAdjustStatus& status) const {
    const AutoAdjustConfig* config = getConfig(zoneId);
    if (!config) {
        return false;
    }

    status.zoneId = config->zoneId;
    strncpy(status.deviceSerial, config->deviceSerial, sizeof(status.deviceSerial) - 1);
    status.enabled = config->enabled;
    status.targetTemp = config->targetTemp;
    status.esp32Temp = currentTemp;
    status.tadoTemp = config->lastTadoTemp;
    status.currentOffset = config->lastOffset;
    status.lastAdjustTime = config->lastAdjustTime;
    status.offsetDelta = 0;

    return true;
}

int TadoAutoAdjust::findConfigSlot(int32_t zoneId) const {
    for (int i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        if (_configs[i].valid && _configs[i].zoneId == zoneId) {
            return i;
        }
    }
    return -1;
}

bool TadoAutoAdjust::calculateOffset(const AutoAdjustConfig& config, float esp32Temp,
                                      float tadoTemp, float& newOffset) const {
    float hysteresis = config.hysteresis;
    float lastOffset = config.lastOffset;

    // Calculate what offset would make Tado read the same as ESP32
    // If ESP32 reads 22°C and Tado reads 20°C:
    //   offset = ESP32 - Tado = 22 - 20 = +2
    //   Tado will then show 20 + 2 = 22°C
    float calculatedOffset = esp32Temp - tadoTemp;

    // Clamp to Tado limits (-10 to +10)
    if (calculatedOffset < MIN_OFFSET) {
        calculatedOffset = MIN_OFFSET;
    }
    if (calculatedOffset > MAX_OFFSET) {
        calculatedOffset = MAX_OFFSET;
    }

    // Only update if change exceeds hysteresis
    float offsetChange = calculatedOffset - lastOffset;
    if (fabsf(offsetChange) > hysteresis) {
        newOffset = calculatedOffset;
        return true;
    }

    // No adjustment needed
    return false;
}

void TadoAutoAdjust::loadFromNVS() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        log("Failed to open NVS for reading");
        return;
    }

    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%d", NVS_KEY_PREFIX, i);

        // Try to load config blob
        size_t len = prefs.getBytesLength(key);
        if (len == sizeof(AutoAdjustConfig)) {
            prefs.getBytes(key, &_configs[i], sizeof(AutoAdjustConfig));
        }
    }

    prefs.end();
}

void TadoAutoAdjust::saveToNVS() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        log("Failed to open NVS for writing");
        return;
    }

    for (uint8_t i = 0; i < AUTO_ADJUST_MAX_ZONES; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%d", NVS_KEY_PREFIX, i);

        if (_configs[i].valid) {
            prefs.putBytes(key, &_configs[i], sizeof(AutoAdjustConfig));
        } else {
            // Remove key if slot is now invalid
            prefs.remove(key);
        }
    }

    prefs.end();
    log("Configurations saved to NVS");
}

void TadoAutoAdjust::log(const char* msg) {
    if (config::debug::TADO_DBG) {
        Serial.printf("[TadoAuto] %s\n", msg);
    }
}

void TadoAutoAdjust::logf(const char* fmt, ...) {
    if (config::debug::TADO_DBG) {
        char buffer[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, sizeof(buffer), fmt, args);
        va_end(args);
        Serial.printf("[TadoAuto] %s\n", buffer);
    }
}

} // namespace paperhome
