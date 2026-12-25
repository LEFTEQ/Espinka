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

### Key Config (include/core/config.h)

| Namespace | Constant | Value | Purpose |
|-----------|----------|-------|---------|
| `mqtt` | `BROKER` / `PORT` | paperhome.lovinka.com:1884 | Closed: the server publishes no MQTT port until its TLS listener is set up |
| `sensors::stcc4` | `READ_INTERVAL_MS` | 30000 | Sensor read interval |
| `sensors::stcc4` | `SAMPLE_INTERVAL_MS` | 60000 | History sample interval |
| `hue` | `POLL_INTERVAL_MS` | 5000 | Room state polling |
| `tado` | `POLL_INTERVAL_MS` | 60000 | Thermostat polling |
| `tado` | `TOKEN_REFRESH_MS` | 540000 | OAuth token refresh (9 min) |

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
