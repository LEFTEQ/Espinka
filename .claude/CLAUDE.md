# PaperHome

Smart home IoT system: ESP32-S3 e-paper controller + NestJS API + React dashboard.

## Quick Start

```bash
pnpm install            # Install dependencies
pnpm docker:up          # Start Postgres + Mosquitto
pnpm dev                # Start API + Web
```

**Firmware:**
```bash
cd apps/firmware
pio run                 # Build
pio run -t upload       # Flash
pio device monitor      # Serial (115200)
```

## Project Structure

| Path | Purpose |
|------|---------|
| `apps/firmware/` | ESP32-S3 PlatformIO project |
| `apps/api/` | NestJS backend (Fastify) |
| `apps/web/` | React 19 + Vite + TailwindCSS 4 |
| `packages/shared/` | Shared types and MQTT topic constants |
| `infrastructure/docker/` | Docker Compose (Postgres/TimescaleDB, Mosquitto) |

## Firmware (`apps/firmware/`)

### Hardware

| Component | Model |
|-----------|-------|
| Board | LaskaKit ESPink v3.5 (ESP32-S3, 16MB Flash, 8MB PSRAM) |
| Display | Good Display GDEQ0426T82 (800x480, 4.26", BW) |
| Controller | Xbox Series X (BLE) |
| CO2 Sensor | Sensirion STCC4 (CO2, Temp, Humidity via I2C) |
| Air Quality Sensor | Bosch BME688 (IAQ, Temp, Humidity, Pressure via I2C) |

### Source Files

| File | Purpose |
|------|---------|
| `src/main.cpp` | Entry point, dual-core tasks, service callbacks |
| `src/display/display_driver.cpp` | GxEPD2 e-paper driver |
| `src/display/compositor.cpp` | Frame buffer and rendering pipeline |
| `src/hue/hue_service.cpp` | Philips Hue: SSDP discovery, auth, room polling |
| `src/tado/tado_service.cpp` | Tado X: OAuth device flow, HOPS API, offset API |
| `src/tado/tado_auto_adjust.cpp` | ESP32 sensor-based Tado calibration via offset API |
| `src/connectivity/mqtt_client.cpp` | MQTT: telemetry, Hue/Tado state publishing |
| `src/connectivity/wifi_manager.cpp` | WiFi connection management |
| `src/navigation/navigation_controller.cpp` | Screen switching logic |
| `src/controller/xbox_driver.cpp` | Xbox BLE connection |
| `src/controller/input_handler.cpp` | Controller polling, edge detection |
| `src/input/input_batcher.cpp` | Input batching and rate limiting |
| `src/sensors/sensor_manager.cpp` | STCC4 + BME688 manager, ring buffer |
| `src/sensors/stcc4_driver.cpp` | STCC4 CO2 sensor driver |
| `src/sensors/bme688_driver.cpp` | BME688 IAQ sensor driver |
| `src/ui/status_bar.cpp` | Top status bar rendering |
| `src/ui/screen.cpp` | Base screen class |
| `src/ui/screens/*.cpp` | Individual screen implementations |
| `include/core/config.h` | Pins, WiFi, MQTT, Tado config |
| `include/core/service_queue.h` | Cross-core queue types and command queues |
| `include/navigation/nav_types.h` | ScreenId, MainPage, SettingsPage enums |

### Architecture

```
main.cpp (Dual-Core)
    Core 0 (I/O Task):
    +-- wifiManager           --> WiFi connection
    +-- xboxDriver            --> Xbox Series X BLE
    +-- inputHandler          --> Controller polling, InputQueue
    +-- hueService            --> Philips Hue HTTP API (SSDP, NVS)
    +-- tadoService           --> Tado X OAuth + HOPS API (NVS tokens)
    +-- tadoAutoAdjust        --> ESP32 sensor-based Tado calibration (offset API)
    +-- sensorManager         --> STCC4 + BME688 (30s sampling)
    +-- mqttClient            --> PubSubClient (telemetry, Hue/Tado state)

    Core 1 (UI Task):
    +-- displayDriver         --> GxEPD2 e-paper
    +-- compositor            --> Frame buffer rendering
    +-- statusBar             --> Top status bar
    +-- navController         --> Screen switching
    +-- screens               --> HueDashboard, TadoControl, SensorDashboard, Settings*

    Cross-Core Queues (ServiceDataQueue):
    +-- serviceQueue          --> I/O -> UI data (status, rooms, zones, sensors)
    +-- hueCommandQueue       --> UI -> I/O Hue commands
    +-- tadoCommandQueue      --> UI -> I/O Tado commands
```

### UI Screens

| Screen | Purpose | Navigation |
|--------|---------|------------|
| HUE_DASHBOARD | Hue room tiles (grid) | D-pad: navigate, A: toggle, LT/RT: brightness |
| SENSOR_DASHBOARD | 5 metric panels | D-pad: select, A: detail, B: back |
| TADO_CONTROL | Tado zone tiles | D-pad: navigate, LT/RT: temp adjust |
| SETTINGS_INFO | Device stats | D-pad: navigate, B: back |
| SETTINGS_TADO | Tado OAuth auth | A: start auth, B: back |
| SETTINGS_HUE | Hue connection | A: reconnect, B: back |
| SETTINGS_HOMEKIT | HomeKit QR | B: back |
| SETTINGS_ACTIONS | Device actions | D-pad: select, A: execute, B: back |

### Controller Mapping

| Input | Action |
|-------|--------|
| D-pad / Left Stick | Navigate |
| A | Accept/Select/Toggle |
| B | Back (pop navigation stack) |
| Y | Quick action: Sensors (from main windows) |
| Menu | Quick action: Settings (from main windows) |
| LT/RT | Adjust values (brightness in Hue, temperature in Tado) |
| LB/RB | Cycle main windows (Hue / Sensors / Tado) |

### Key Config (include/core/config.h)

| Namespace | Constant | Value | Purpose |
|-----------|----------|-------|---------|
| `mqtt` | `BROKER` | paperhome.lovinka.com | MQTT server |
| `mqtt` | `PORT` | 1884 | External port |
| `sensors::stcc4` | `READ_INTERVAL_MS` | 30000 | Sensor read interval |
| `sensors::stcc4` | `SAMPLE_INTERVAL_MS` | 60000 | History sample interval |
| `hue` | `POLL_INTERVAL_MS` | 5000 | Room state polling |
| `tado` | `POLL_INTERVAL_MS` | 60000 | Thermostat polling |
| `tado` | `TOKEN_REFRESH_MS` | 540000 | OAuth token refresh (9 min) |

### Dependencies (platformio.ini)

- GxEPD2 (e-paper)
- ArduinoJson
- XboxSeriesXControllerESP32_asukiaaa (Xbox BLE)
- Sensirion I2C STCC4 (CO2 sensor)
- Adafruit BME680 Library (IAQ sensor)
- PubSubClient (MQTT)
- HomeSpan (Apple HomeKit)
- QRCode (HomeKit pairing QR)

### Sensor Data Structures

**SensorManager accessors** (`include/sensors/sensor_manager.h`):
- `getCO2()`, `getTemperature()`, `getHumidity()` - Primary readings (STCC4 preferred)
- `getIAQ()`, `getIAQAccuracy()`, `getPressure()` - BME688 readings
- `getBME688Temperature()`, `getBME688Humidity()` - BME688 temp/humidity
- `getSTCC4Temperature()`, `getSTCC4Humidity()` - STCC4 temp/humidity
- `isSTCC4Ready()`, `isBME688Ready()` - Sensor ready state
- `getSTCC4State()`, `getBME688State()` - Sensor connection state enum

### Navigation Architecture

**NavigationController** (`include/navigation/navigation_controller.h`):
- Manages screen switching via ScreenId enum
- Handles Menu button for settings access
- LB/RB for cycling main screens (Hue/Sensors/Tado)

**Navigation Types** (`include/navigation/nav_types.h`):
- `MainPage` enum: HUE_DASHBOARD, SENSOR_DASHBOARD, TADO_CONTROL
- `SettingsPage` enum: DEVICE_INFO, TADO, HUE, HOMEKIT, ACTIONS
- `ScreenId` enum: All screen identifiers
- `NavEvent` enum: Navigation event types

## API (`apps/api/`)

NestJS + Fastify + TypeORM + PostgreSQL/TimescaleDB.

### Modules

| Module | Purpose | Key Files |
|--------|---------|-----------|
| auth | JWT auth (login, register, refresh) | `modules/auth/` |
| devices | Device CRUD, claiming, online status | `modules/devices/` |
| telemetry | Sensor data storage (TimescaleDB), aggregation | `modules/telemetry/` |
| commands | Device commands (reboot, Hue/Tado control) | `modules/commands/` |
| hue | Hue room state storage | `modules/hue/` |
| tado | Tado room state storage, zone mapping | `modules/tado/` |
| mqtt | MQTT broker integration | `modules/mqtt/` |
| websocket | Real-time WebSocket updates | `modules/websocket/` |

### Entities

| Entity | Purpose |
|--------|---------|
| User | Authentication |
| RefreshToken | JWT refresh tokens |
| Device | ESP32 devices (with ownership) |
| Telemetry | CO2, temp, humidity, battery, IAQ, pressure, BME688 readings |
| TelemetryHourly | Hourly aggregated telemetry (min/max/avg) |
| HueState | Hue room snapshots |
| TadoState | Tado room snapshots |
| TadoZoneMapping | ESP32 sensor to Tado zone mapping for auto-adjust |
| Command | Device commands queue |

### MQTT Topics (`packages/shared/src/constants/mqtt-topics.ts`)

Pattern: `paperhome/{deviceId}/{topic}`

| Topic | Direction | Purpose |
|-------|-----------|---------|
| `telemetry` | ESP32 -> Server | CO2, temp, humidity, battery, IAQ, pressure, BME688 temp/humidity |
| `status` | ESP32 -> Server | Online/offline heartbeat |
| `hue/state` | ESP32 -> Server | Hue room states JSON |
| `tado/state` | ESP32 -> Server | Tado room states JSON |
| `command/ack` | ESP32 -> Server | Command acknowledgment |
| `command` | Server -> ESP32 | Commands to execute |

**Telemetry JSON payload**:
```json
{
  "co2": 650,
  "temperature": 22.5,
  "humidity": 45,
  "battery": 85,
  "charging": false,
  "iaq": 42,
  "iaqAccuracy": 3,
  "pressure": 1013.2,
  "bme688Temperature": 23.1,
  "bme688Humidity": 43,
  "timestamp": 123456789
}
```

### API Endpoints

```
POST /auth/register       # Create account
POST /auth/login          # Get tokens
POST /auth/refresh        # Refresh token
GET  /devices             # List devices (owned + unclaimed)
GET  /devices/:id         # Device detail
PATCH /devices/:id        # Update device (name)
POST /devices/:id/claim   # Claim unclaimed device
GET  /telemetry/:deviceId # Device telemetry
GET  /telemetry/:deviceId/aggregates  # Aggregated telemetry
POST /commands            # Send command to device
GET  /hue/:deviceId       # Get Hue room states
POST /hue/:deviceId/room/:roomId  # Control Hue room
GET  /tado/:deviceId      # Get Tado room states
POST /tado/:deviceId/room/:roomId # Control Tado room
GET  /tado/:deviceId/zone-mappings  # Get zone mappings
POST /tado/:deviceId/zone-mappings  # Create/update zone mapping
```

## Web (`apps/web/`)

React 19 + Vite + TailwindCSS 4 + React Router 6 + React Query.

### Routes

| Route | Component | Purpose |
|-------|-----------|---------|
| `/login` | LoginPage | Public login |
| `/register` | RegisterPage | Public registration |
| `/` | - | Redirects to /dashboard |
| `/dashboard` | DashboardPage | Device overview with sensor grid |
| `/device/:id` | DeviceDetailPage | Device detail + telemetry charts |
| `/settings` | SettingsPage | User settings |

### Key Files

| File | Purpose |
|------|---------|
| `src/App.tsx` | Routes, ProtectedRoute wrapper |
| `src/context/auth-context.tsx` | Auth state, JWT storage |
| `src/context/toast-context.tsx` | Toast notifications |
| `src/hooks/use-devices.ts` | Device CRUD hooks |
| `src/hooks/use-realtime-updates.ts` | WebSocket real-time updates |
| `src/hooks/use-zone-mappings.ts` | Tado zone mapping hooks |
| `src/components/ui/` | UI components (Card, Button, Badge, etc.) |
| `src/components/widgets/` | Dashboard widgets |
| `src/components/layout/` | Layout components (TopNavLayout, backgrounds) |
| `src/pages/` | Page components |
| `src/styles.css` | Global styles, sensor-grid layout, glassmorphism |

### Widgets

| Widget | Purpose |
|--------|---------|
| `sensor-widget.tsx` | Unified sensor metric display |
| `hue-widget.tsx` | Hue room control |
| `tado-widget.tsx` | Tado zone control |
| `device-summary-card.tsx` | Device overview card |
| `stat-card.tsx` | Statistics card |
| `zone-mapping-section.tsx` | Sensor Calibration - ESP32 to Tado offset config |

### Dashboard Architecture

**SensorWidget** (`src/components/widgets/sensor-widget.tsx`):
Unified component for all sensor metrics with consistent styling.

| Prop | Type | Description |
|------|------|-------------|
| `metricType` | `'co2' \| 'temperature' \| 'humidity' \| 'pressure' \| 'battery' \| 'iaq'` | Metric type for styling |
| `sensorSource` | `'STCC4' \| 'BME688'` | Optional sensor label |
| `value` | `number \| null` | Current reading |
| `unit` | `string` | Unit display (ppm, C, %, hPa) |
| `chartData` | `number[]` | Sparkline data |
| `stats` | `SensorStats \| null` | Min/max/avg |
| `bentoSize` | `'1x1' \| '2x1' \| '1x2' \| '2x2'` | Grid cell size |
| `iaqAccuracy` | `number` | Optional accuracy dots (0-3) |

**Dashboard Grid Layout** (`src/styles.css`):
Fixed 4x3 bento grid with CSS Grid positioning.

```
+------------------+--------+--------+
|                  | Temp   | Temp   |
|   CO2 (2x2)      | STCC4  | BME688 |
|                  +--------+--------+
|                  | Humid  | Humid  |
|                  | STCC4  | BME688 |
+------------------+--------+--------+
| Pressure (2x1)   | Battery| IAQ    |
+------------------+--------+--------+
```

### Real-Time Updates

The dashboard uses WebSocket for real-time telemetry updates:
- `useRealtimeUpdates()` hook connects to WebSocket gateway
- WebSocket path: `/ws` with JWT token auth
- Events: `telemetry`, `status`, `hue_state`, `tado_state`, `notification`, `command_ack`
- React Query caches are invalidated on WebSocket messages

## Infrastructure

### Docker Services (`infrastructure/docker/docker-compose.yml`)

| Service | Image | Ports | Purpose |
|---------|-------|-------|---------|
| postgres | timescale/timescaledb-ha:pg16 | 5433:5432 | TimescaleDB |
| mosquitto | eclipse-mosquitto:2 | 1883, 9001 | MQTT broker |
| pgadmin | dpage/pgadmin4 | 5050 | DB admin (optional, `--profile tools`) |

### Commands

```bash
pnpm docker:up          # Start Postgres + Mosquitto
pnpm docker:up:tools    # + pgAdmin
pnpm docker:down        # Stop all
pnpm docker:logs        # View logs
pnpm docker:restart     # Restart services
pnpm migration:run      # Run DB migrations
pnpm migration:generate # Generate new migration
pnpm generate-api       # Generate API client from OpenAPI spec
```

## Pin Configuration

| Bus | Pins |
|-----|------|
| E-Paper SPI | MOSI=11, CLK=12, CS=10, DC=48, RST=45, BUSY=38, PWR=47 |
| I2C (uSup) | SDA=42, SCL=2 |
| Battery ADC | GPIO 9 (1.769 voltage divider) |

## State Machines

| Service | States |
|---------|--------|
| HueService | DISCONNECTED -> DISCOVERING -> WAITING_FOR_BUTTON -> CONNECTED |
| TadoService | DISCONNECTED -> AWAITING_AUTH -> AUTHENTICATING -> VERIFYING -> CONNECTED |
| XboxDriver | DISCONNECTED -> SCANNING -> CONNECTED |
| SensorManager | DISCONNECTED -> INITIALIZING -> WARMING_UP -> ACTIVE -> ERROR |
| MqttClient | (reconnects automatically on disconnect) |

## MQTT Commands

Commands sent from server to device via `paperhome/{deviceId}/command` topic:

| Command Type | Payload | Description |
|--------------|---------|-------------|
| `HUE_SET_ROOM` | `{ roomId, isOn?, brightness? }` | Control Hue room |
| `TADO_SET_TEMP` | `{ roomId, temperature }` | Set Tado temperature |
| `DEVICE_REBOOT` | `{}` | Reboot device |
| `DEVICE_OTA_UPDATE` | `{ url }` | Trigger OTA update (not implemented) |

## Gotchas

- WiFi credentials in `include/core/config.h`
- Hue credentials: NVS namespace "hue"
- Tado tokens: NVS namespace "tado" (NO Basic auth for token refresh!)
- Tado auto-adjust configs: NVS namespace "tado_auto"
- BME688 BSEC state: NVS namespace "bsec" (auto-saved every 4 hours)
- Display power must be enabled (GPIO 47) before init
- STCC4 sensor requires 2-hour warmup for accurate CO2
- BME688 IAQ requires ~5 hours for full calibration (accuracy 0->3)
- Controller: press Xbox button to start BLE scanning
- Tado auth flow is initiated from Settings > Tado page
- Tado HOPS API uses `sensorDataPoints.insideTemperature.value` (not `currentTemperature`)
- Tado auto-adjust uses offset API (calibration), NOT setpoint changes - preserves schedules
- Tado offset API requires device serial from `fetchDevices()` endpoint
- Hue/Tado states now published to MQTT on state change
- WebSocket connection required for real-time dashboard updates
- TadoZoneData (API struct) vs TadoZone (UI struct) - convert in callback
