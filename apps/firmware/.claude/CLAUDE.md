# PaperHome Firmware - Claude Context

> ESP32-S3 dual-core smart home controller firmware.

## Context Rules

**IMPORTANT:** Before responding to any user request, scan the sections below. If ANY keywords match the user's request, you MUST follow that section's instructions BEFORE answering.

---

### Tado Integration
**When the user asks about:** tado, thermostat, heating, temperature control, OAuth, device flow, token refresh, zone, HOPS, tado auth
**You MUST:** Read `.claude/docs/tado-integration.md`
**Quick reference:** OAuth2 Device Flow auth, NO Basic auth for token refresh. Zones via HOPS API. TadoCommand queue for UI->I/O.

---

### Tado Auto-Adjust / Calibration
**When the user asks about:** auto-adjust, calibration, temperature offset, sensor calibration, offset API, setDeviceOffset, TadoAutoAdjust
**You MUST:** Read `.claude/docs/tado-integration.md` (TadoAutoAdjust section)
**Quick reference:** Uses offset API (not setpoint). Offset = ESP32_temp - Tado_temp. Requires device serial from `fetchDevices()`. 5-min update interval.

---

### Dual-Core Architecture
**When the user asks about:** core 0, core 1, I/O task, UI task, FreeRTOS, task queue, cross-core, queue, ServiceDataQueue
**You MUST:**
1. Read `src/main.cpp` for task definitions
2. Read `include/core/service_queue.h` for queue types
**Quick reference:** Core 0 = I/O (WiFi, MQTT, HTTP, BLE, I2C). Core 1 = UI (Display, Navigation). Communicate via ServiceDataQueue.

---

### Hue Integration
**When the user asks about:** hue, philips, bridge, room, light, brightness, SSDP
**You MUST:**
1. Read `src/hue/hue_service.cpp`
2. Read `include/hue/hue_service.h`
**Quick reference:** SSDP discovery, NVS credential storage. HueCommand queue for control.

---

### Display Rendering
**When the user asks about:** display, e-paper, GxEPD, render, partial refresh, compositor, screen
**You MUST:**
1. Read `src/display/display_driver.cpp`
2. Read `src/display/compositor.cpp` for rendering pipeline
**Quick reference:** GxEPD2 driver, Compositor handles frame buffering. Screens own dirty flags.

---

### Sensor Integration
**When the user asks about:** sensor, STCC4, BME688, CO2, temperature, humidity, IAQ, pressure, I2C
**You MUST:**
1. Read `src/sensors/sensor_manager.cpp`
2. Read `include/sensors/sensor_manager.h` for accessors
**Quick reference:** STCC4 for CO2/temp/humidity. BME688 for IAQ/pressure. 30s read, 60s history sample.

---

### Controller Input
**When the user asks about:** controller, xbox, BLE, input, button, d-pad, trigger, haptic, InputBatcher
**You MUST:**
1. Read `src/controller/xbox_driver.cpp`
2. Read `src/controller/input_handler.cpp`
3. Read `src/input/input_batcher.cpp` for batching logic
**Quick reference:** Xbox Series X via BLE. InputQueue for I/O->UI events. InputBatcher for rate limiting.

---

### Navigation
**When the user asks about:** navigation, screen, page, menu, settings, ScreenId, MainPage, SettingsPage
**You MUST:**
1. Read `src/navigation/navigation_controller.cpp`
2. Read `include/navigation/nav_types.h` for enums
**Quick reference:** NavigationController manages screen switching. ScreenId, MainPage, SettingsPage enums.

---

### MQTT
**When the user asks about:** mqtt, telemetry, command, pubsub, message, publish
**You MUST:**
1. Read `src/connectivity/mqtt_client.cpp`
2. Read `.claude/docs/tado-integration.md` for MQTT command handling
**Quick reference:** PubSubClient. Topics: `paperhome/{deviceId}/telemetry`, `/command`. Exponential backoff.

---

### WiFi/Connectivity
**When the user asks about:** wifi, network, connection, reconnect, WifiManager
**You MUST:** Read `src/connectivity/wifi_manager.cpp`
**Quick reference:** WiFi connection management with reconnection logic. Credentials in config.h.

---

### Status Bar
**When the user asks about:** status bar, StatusBar, StatusBarData
**You MUST:** Read `src/ui/status_bar.cpp`
**Quick reference:** Top status bar showing WiFi, MQTT, battery, sensor states.

---

### Configuration
**When the user asks about:** config, pins, constants, timing, intervals, namespace
**You MUST:** Read `include/core/config.h`
**Quick reference:** All constants in `paperhome::config` namespace. Pin definitions, timing intervals, NVS keys.

---

## Quick Navigation

### Source Files

| Path | Purpose |
|------|---------|
| `src/main.cpp` | Entry point, task definitions, queue setup, service callbacks |
| `src/tado/tado_service.cpp` | Tado OAuth + HOPS API integration |
| `src/tado/tado_auto_adjust.cpp` | ESP32 sensor-based Tado calibration (offset API) |
| `src/hue/hue_service.cpp` | Philips Hue integration |
| `src/sensors/sensor_manager.cpp` | STCC4 + BME688 manager |
| `src/sensors/stcc4_driver.cpp` | STCC4 CO2 sensor driver |
| `src/sensors/bme688_driver.cpp` | BME688 IAQ sensor driver |
| `src/display/display_driver.cpp` | GxEPD2 e-paper driver |
| `src/display/compositor.cpp` | Frame buffer and rendering pipeline |
| `src/navigation/navigation_controller.cpp` | Screen switching logic |
| `src/controller/xbox_driver.cpp` | Xbox BLE driver |
| `src/controller/input_handler.cpp` | Controller polling, edge detection |
| `src/input/input_batcher.cpp` | Input batching and rate limiting |
| `src/connectivity/mqtt_client.cpp` | MQTT client |
| `src/connectivity/wifi_manager.cpp` | WiFi connection management |
| `src/ui/status_bar.cpp` | Top status bar |
| `src/ui/screen.cpp` | Base screen class |
| `src/ui/screens/*.cpp` | Individual screen implementations |

### Header Files

| Path | Purpose |
|------|---------|
| `include/core/config.h` | All configuration constants |
| `include/core/input_queue.h` | Cross-core input queue |
| `include/core/service_queue.h` | I/O -> UI data queue, command queues |
| `include/core/state_machine.h` | Generic state machine template |
| `include/core/ring_buffer.h` | Ring buffer template for sensor history |
| `include/tado/tado_types.h` | TadoState, TadoZoneData, TadoDevice structs |
| `include/tado/tado_service.h` | TadoService interface |
| `include/tado/tado_auto_adjust.h` | TadoAutoAdjust, AutoAdjustConfig, AutoAdjustStatus |
| `include/hue/hue_types.h` | HueState, HueRoom structs |
| `include/hue/hue_service.h` | HueService interface |
| `include/navigation/nav_types.h` | ScreenId, MainPage, SettingsPage, NavEvent enums |
| `include/sensors/sensor_manager.h` | SensorManager accessors |
| `include/sensors/sensor_types.h` | SensorSample, SensorStats structs |

### Key Patterns

**Cross-Core Communication:**
```cpp
// I/O core sends data to UI via ServiceDataQueue
serviceQueue.sendTadoZones(uiZones);
serviceQueue.sendStatus(statusData);
serviceQueue.sendHueRooms(rooms);

// UI core receives
ServiceUpdate update;
while (serviceQueue.receive(update)) {
    switch (update.type) {
        case ServiceDataType::TADO_ZONES:
            auto zones = serviceQueue.getTadoZones();
            break;
    }
}

// UI sends commands to I/O via command queues
tadoCommandQueue.send(TadoCommand::adjustTemp(zoneId, 0.5f));
hueCommandQueue.send(HueCommand::toggle(roomId));
```

**State Machine:**
```cpp
StateMachine<TadoState> _stateMachine;
_stateMachine.setState(TadoState::CONNECTED, "Connected");
if (_stateMachine.isInState(TadoState::CONNECTED)) { ... }
```

**Sensor Access:**
```cpp
// Primary readings (STCC4 preferred)
uint16_t co2 = sensorManager.getCO2();
float temp = sensorManager.getTemperature();

// Specific sensor readings
float stcc4Temp = sensorManager.getSTCC4Temperature();
float bme688Temp = sensorManager.getBME688Temperature();

// State checks
if (sensorManager.isSTCC4Ready()) { ... }
SensorState state = sensorManager.getSTCC4State();
```

## Build Commands

```bash
cd apps/firmware
pio run              # Build
pio run -t upload    # Flash
pio device monitor   # Serial monitor (115200)
```
