#ifndef PAPERHOME_TADO_AUTO_ADJUST_H
#define PAPERHOME_TADO_AUTO_ADJUST_H

#include <Arduino.h>
#include <functional>
#include "tado/tado_types.h"

namespace paperhome {

/**
 * @brief Configuration for a single auto-adjust zone
 */
struct AutoAdjustConfig {
    int32_t zoneId;             // Tado zone ID
    char zoneName[32];          // Zone name for logging
    char deviceSerial[24];      // Device serial for offset API
    float targetTemp;           // User's desired room temperature (for reference)
    float hysteresis;           // Temperature threshold (default 0.5°C)
    bool enabled;               // Auto-adjust enabled
    float lastOffset;           // Last offset we set on Tado device
    float lastTadoTemp;         // Last Tado temperature reading
    uint32_t lastAdjustTime;    // When we last adjusted Tado
    bool valid;                 // Config slot is in use

    AutoAdjustConfig() :
        zoneId(0), targetTemp(21.0f), hysteresis(0.5f),
        enabled(false), lastOffset(0.0f), lastTadoTemp(0.0f),
        lastAdjustTime(0), valid(false) {
        zoneName[0] = '\0';
        deviceSerial[0] = '\0';
    }
};

/**
 * @brief Auto-adjust status for MQTT publishing
 */
struct AutoAdjustStatus {
    int32_t zoneId;
    char deviceSerial[24];      // Device serial for offset API
    bool enabled;
    float targetTemp;           // User's desired temp (for reference)
    float esp32Temp;            // Current ESP32 sensor reading
    float tadoTemp;             // Current Tado sensor reading
    float currentOffset;        // Current offset applied to device
    uint32_t lastAdjustTime;    // millis() of last adjustment
    float offsetDelta;          // How much we adjusted offset (+/- or 0)
};

/**
 * @brief Maximum number of zones for auto-adjust
 */
constexpr uint8_t AUTO_ADJUST_MAX_ZONES = 4;

/**
 * @brief Tado auto-adjust control loop using temperature offset API
 *
 * Uses ESP32's accurate temperature sensors (STCC4/BME688) to calibrate
 * Tado thermostats via the temperature offset API. This approach lets
 * Tado's schedule continue working while using the ESP32 sensor.
 *
 * Algorithm:
 *   - Calculate offset = ESP32_temp - Tado_temp
 *   - If |new_offset - last_offset| > hysteresis: Update offset on device
 *   - Otherwise: No adjustment needed
 *
 * The control loop runs every 5 minutes to avoid API rate limits.
 *
 * Usage:
 *   TadoAutoAdjust autoAdjust;
 *   autoAdjust.init();
 *
 *   // When zone mapping synced from server:
 *   autoAdjust.setConfig(zoneId, zoneName, deviceSerial, targetTemp, enabled, hysteresis);
 *
 *   // In I/O loop (every 5 min):
 *   autoAdjust.update(esp32Temp, tadoZones);
 *
 *   // Set callback to set offset on Tado device
 *   autoAdjust.setOffsetCallback([](const char* serial, float offset) {
 *       tadoService->setDeviceOffset(serial, offset);
 *   });
 */
class TadoAutoAdjust {
public:
    TadoAutoAdjust();

    /**
     * @brief Initialize the auto-adjust system
     *
     * Loads saved configurations from NVS.
     */
    void init();

    /**
     * @brief Run the control loop
     *
     * Call this periodically (e.g., every 5 minutes) with the current
     * ESP32 temperature and Tado zone data.
     *
     * @param esp32Temp Current temperature from ESP32 sensor (°C)
     * @param zones Array of Tado zones with current temperatures
     * @param zoneCount Number of zones in array
     */
    void update(float esp32Temp, const TadoZoneData* zones, uint8_t zoneCount);

    /**
     * @brief Set or update zone configuration
     *
     * @param zoneId Tado zone ID
     * @param zoneName Zone name for logging
     * @param deviceSerial Device serial number for offset API
     * @param targetTemp User's desired room temperature (for reference)
     * @param enabled Enable auto-adjust for this zone
     * @param hysteresis Offset change threshold (default 0.5°C)
     * @return true if config was set, false if no slot available
     */
    bool setConfig(int32_t zoneId, const char* zoneName, const char* deviceSerial,
                   float targetTemp, bool enabled, float hysteresis = 0.5f);

    /**
     * @brief Remove zone configuration
     *
     * @param zoneId Tado zone ID
     */
    void removeConfig(int32_t zoneId);

    /**
     * @brief Get configuration for a zone
     *
     * @param zoneId Tado zone ID
     * @return Pointer to config or nullptr if not found
     */
    const AutoAdjustConfig* getConfig(int32_t zoneId) const;

    /**
     * @brief Get all configurations
     */
    const AutoAdjustConfig* getConfigs() const { return _configs; }

    /**
     * @brief Get number of active configurations
     */
    uint8_t getActiveCount() const;

    /**
     * @brief Get status for a zone (for MQTT publishing)
     *
     * @param zoneId Tado zone ID
     * @param currentTemp Current ESP32 temperature
     * @param status Output status struct
     * @return true if zone exists and status was filled
     */
    bool getStatus(int32_t zoneId, float currentTemp, AutoAdjustStatus& status) const;

    /**
     * @brief Force save configurations to NVS
     */
    void saveToNVS();

    // Callbacks

    /**
     * @brief Callback when device offset needs adjustment
     *
     * @param deviceSerial Device serial number
     * @param offset New temperature offset to set on device
     */
    using OffsetCallback = std::function<void(const char* deviceSerial, float offset)>;
    void setOffsetCallback(OffsetCallback callback) { _offsetCallback = callback; }

    /**
     * @brief Callback when status changes (for MQTT publishing)
     *
     * @param status Current status for the zone
     */
    using StatusCallback = std::function<void(const AutoAdjustStatus& status)>;
    void setStatusCallback(StatusCallback callback) { _statusCallback = callback; }

private:
    AutoAdjustConfig _configs[AUTO_ADJUST_MAX_ZONES];
    OffsetCallback _offsetCallback;
    StatusCallback _statusCallback;

    uint32_t _lastUpdateTime;

    // Control interval (5 minutes)
    static constexpr uint32_t UPDATE_INTERVAL_MS = 5 * 60 * 1000;

    // Min/max temperature offset (Tado API limits)
    static constexpr float MIN_OFFSET = -10.0f;
    static constexpr float MAX_OFFSET = 10.0f;

    // NVS namespace
    static constexpr const char* NVS_NAMESPACE = "tado_auto";
    static constexpr const char* NVS_KEY_PREFIX = "zone_";

    /**
     * @brief Find config slot for zone (or first empty slot)
     */
    int findConfigSlot(int32_t zoneId) const;

    /**
     * @brief Calculate offset for a zone
     *
     * @param config Zone configuration
     * @param esp32Temp Current ESP32 temperature
     * @param tadoTemp Current Tado temperature reading
     * @param newOffset Output: new offset value
     * @return true if offset should be updated
     */
    bool calculateOffset(const AutoAdjustConfig& config, float esp32Temp,
                         float tadoTemp, float& newOffset) const;

    /**
     * @brief Load configurations from NVS
     */
    void loadFromNVS();

    void log(const char* msg);
    void logf(const char* fmt, ...);
};

} // namespace paperhome

#endif // PAPERHOME_TADO_AUTO_ADJUST_H
