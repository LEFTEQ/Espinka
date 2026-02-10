# Tado Integration

> ESP32-S3 integration with Tado X thermostats via OAuth2 Device Flow and HOPS API.

## Find It Fast

| Looking for...                   | Go to                                        |
|----------------------------------|----------------------------------------------|
| Service class                    | `src/tado/tado_service.cpp`                  |
| Header/interface                 | `include/tado/tado_service.h`                |
| Types (TadoZoneData, TadoDevice) | `include/tado/tado_types.h`                  |
| Auto-adjust class                | `src/tado/tado_auto_adjust.cpp`              |
| Auto-adjust header               | `include/tado/tado_auto_adjust.h`            |
| Queue message types              | `include/core/service_queue.h`               |
| Config constants                 | `include/core/config.h` -> `namespace tado`  |
| I/O task integration             | `src/main.cpp` - search `tadoService`        |
| UI screen                        | `src/ui/screens/tado_control.cpp`            |

## Architecture Overview

```
┌─────────────────────────────────────────────────────────────────────────┐
│                              Core 0 (I/O)                               │
│                                                                         │
│   TadoService                                                           │
│   ├── OAuth2 Device Flow (HTTPS)                                        │
│   ├── HOPS API for zone polling (HTTPS)                                 │
│   ├── Token management (NVS storage)                                    │
│   └── Callbacks → tadoQueue.send()                                      │
│                      │                                                  │
│   tadoCmdQueue ◄─────┼───────────────────────────────────────┐         │
│        │             │                                       │         │
└────────┼─────────────┼───────────────────────────────────────┼─────────┘
         │             ▼                                       │
         │     ┌───────────────┐                               │
         │     │  tadoQueue    │ TadoZoneUpdate                │
         │     │  (I/O → UI)   │                               │
         │     └───────┬───────┘                               │
         │             │                                       │
┌────────┼─────────────┼───────────────────────────────────────┼─────────┐
│        │             ▼                                       │         │
│        │     UI Task (Core 1)                                │         │
│        │     ├── UIState.tadoZones[] update                  │         │
│        │     ├── renderTadoPage()                            │         │
│        │     └── handleAction() ─────────────────────────────┘         │
│        │             │                                                 │
│        │     ┌───────────────┐                                         │
│        └────►│ tadoCmdQueue  │ TadoCommand                             │
│              │ (UI → I/O)    │                                         │
│              └───────────────┘                                         │
│                                                                         │
│                              Core 1 (UI)                                │
└─────────────────────────────────────────────────────────────────────────┘
```

## OAuth2 Device Flow

Tado uses OAuth2 Device Authorization Grant (RFC 8628) for authentication on limited-input devices.

### Flow Diagram

```
Device                          Tado Auth Server                  User
  │                                    │                           │
  │───POST /device_authorize──────────►│                           │
  │   client_id + scope                │                           │
  │◄──device_code, user_code, URL──────│                           │
  │                                    │                           │
  │──────────────────────────────────────────────────────────────► │
  │   Display: "Go to URL, enter code"                             │
  │                                                                │
  │───POST /token (poll)──────────────►│                           │
  │   device_code + grant_type         │                           │
  │◄──"authorization_pending"──────────│   ◄──────User logs in────┤
  │                                    │                           │
  │───POST /token (poll)──────────────►│                           │
  │◄──access_token, refresh_token──────│                           │
  │                                    │                           │
  ├── Save tokens to NVS               │                           │
  │                                    │                           │
```

### Key Endpoints

| Endpoint | URL | Purpose |
|----------|-----|---------|
| Device Auth | `https://login.tado.com/oauth2/device_authorize` | Get device code |
| Token | `https://login.tado.com/oauth2/token` | Exchange/refresh tokens |
| API | `https://my.tado.com/api/v2` | User info, home ID |
| HOPS | `https://hops.tado.com` | Zone data, control |

### Authentication Code

**Step 1: Request Device Code** (`requestDeviceCode()`)

```cpp
String body = "client_id=" + String(CLIENT_ID) + "&scope=offline_access";
// POST to AUTH_URL
// Response: device_code, user_code, verification_uri_complete, expires_in
```

**Step 2: Poll for Token** (`pollForToken()`)

```cpp
String body = "client_id=" + String(CLIENT_ID) +
              "&grant_type=urn:ietf:params:oauth:grant-type:device_code" +
              "&device_code=" + _deviceCode;
// POST to TOKEN_URL
// Wait for: access_token, refresh_token
// Handle: authorization_pending, slow_down, expired_token
```

**Step 3: Token Refresh** (`refreshAccessToken()`)

```cpp
// CRITICAL: NO Authorization header! Just form-encoded body.
String body = "client_id=" + String(CLIENT_ID) +
              "&grant_type=refresh_token" +
              "&refresh_token=" + _refreshToken;
// POST to TOKEN_URL with Content-Type: application/x-www-form-urlencoded
```

### Token Refresh - Important Details

The token refresh does NOT use Basic authentication. Unlike many OAuth2 implementations that require `Authorization: Basic base64(client_id:client_secret)`, Tado's public clients only need:

```
POST /oauth2/token HTTP/1.1
Content-Type: application/x-www-form-urlencoded

client_id=1bb50063-6b0c-4d11-bd99-387f4a91cc46
&grant_type=refresh_token
&refresh_token=<stored_refresh_token>
```

This is handled in `httpsPost()` which defaults to form-urlencoded without auth headers.

### NVS Token Storage

| NVS Namespace | Key | Content |
|---------------|-----|---------|
| `tado` | `access` | Access token (JWT, ~10 min expiry) |
| `tado` | `refresh` | Refresh token (long-lived) |
| `home_id` | `home_id` | Cached home ID |

Functions: `loadTokens()`, `saveTokens()`, `clearTokens()` in `tado_service.cpp`

## State Machine

```
              init()
                │
                ▼
        ┌───────────────┐
        │  DISCONNECTED │◄─────────────────────────────────┐
        └───────┬───────┘                                  │
                │ loadTokens() success                     │
                ▼                                          │
        ┌───────────────┐     verify failed (5x)           │
        │   VERIFYING   │──────────────────────────────────┤
        └───────┬───────┘                                  │
                │ fetchHomeId() success                    │
                ▼                                          │
        ┌───────────────┐                                  │
        │   CONNECTED   │◄──────────────────────────┐      │
        └───────────────┘                           │      │
                                                    │      │
        ┌───────────────┐     startAuth()           │      │
        │AWAITING_AUTH  │◄─────────────────(from DISCONNECTED)
        └───────┬───────┘                           │      │
                │ user logs in                      │      │
                ▼                                   │      │
        ┌───────────────┐     pollForToken() ok     │      │
        │AUTHENTICATING │───────────────────────────┘      │
        └───────┬───────┘                                  │
                │ auth_code expired / access_denied        │
                ▼                                          │
        ┌───────────────┐     logout()                     │
        │     ERROR     │──────────────────────────────────┘
        └───────────────┘
```

### State Definitions (`tado_types.h`)

| State | Description |
|-------|-------------|
| `DISCONNECTED` | No tokens stored, waiting for `startAuth()` |
| `AWAITING_AUTH` | Device code generated, showing QR/code to user |
| `AUTHENTICATING` | Polling token endpoint (same handler as AWAITING_AUTH) |
| `VERIFYING` | Stored tokens found, testing with API call |
| `CONNECTED` | Authenticated, polling zones |
| `ERROR` | Auth failed, needs manual intervention |

## Zone Data Structures

**TadoDevice** (device info for offset API - `include/tado/tado_types.h`):
```cpp
struct TadoDevice {
    char serialNumber[24];      // Device serial (e.g., "VA1234567890")
    char type[32];              // Device type (e.g., "RU02", "SU02")
    float temperatureOffset;    // Current temperature offset value
    bool isMeasuringDevice;     // True if this device controls the zone temp
};
```

**TadoZoneData** (API layer - `include/tado/tado_types.h`):
```cpp
struct TadoZoneData {
    int32_t id;              // Zone ID (e.g., 1, 2, 3)
    char name[32];           // Zone name (e.g., "Living Room")
    float currentTemp;       // Current temperature from Tado sensor
    float targetTemp;        // Target/setpoint temperature
    float humidity;          // Humidity percentage from Tado sensor
    bool heating;            // True if heating is active (valve open)
    bool manualOverride;     // True if in manual mode (not schedule)
    uint8_t heatingPower;    // Heating power percentage (0-100)
    TadoDevice device;       // Measuring device for offset API
};
```

**TadoZone** (UI layer - `include/ui/screens/tado_control.h`):
UI-friendly version for display. Converted from TadoZoneData in I/O task callback before sending via ServiceDataQueue.

**Max zones**: `TADO_MAX_ZONES = 8`

## API Integration

### Zone Polling (`fetchZones()`)

```
GET https://hops.tado.com/homes/{homeId}/rooms
Authorization: Bearer {access_token}

Response: Array of room objects with:
- id, name
- sensorDataPoints.insideTemperature.value (current temp)
- sensorDataPoints.humidity.percentage (humidity %)
- setting.power, setting.temperature.value
- manualControlTermination (if manual override active)
- heatingPower.percentage
```

Polling interval: `POLL_INTERVAL_MS = 60000` (1 minute)

### Temperature Control

**Set Temperature** (`sendManualControl()`)

```
POST https://hops.tado.com/homes/{homeId}/rooms/{zoneId}/manualControl
Authorization: Bearer {access_token}
Content-Type: application/json

{
    "setting": {
        "power": "ON",
        "isBoost": false,
        "temperature": { "value": 21.0 }
    },
    "termination": {
        "type": "NEXT_TIME_BLOCK"  // or "TIMER" with durationInSeconds
    }
}
```

**Resume Schedule** (`sendResumeSchedule()`)

```
DELETE https://hops.tado.com/homes/{homeId}/rooms/{zoneId}/manualControl
Authorization: Bearer {access_token}
```

### Temperature Offset API (for Auto-Adjust)

The offset API calibrates Tado's temperature sensor using ESP32's more accurate readings.
This approach lets Tado's schedule continue working correctly.

**Get Device Information** (`fetchDevices()`)

Called on connect to populate `TadoZoneData.device` with serial numbers.

```
GET https://hops.tado.com/homes/{homeId}/roomsAndDevices
Authorization: Bearer {access_token}

Response:
{
    "rooms": [{
        "id": 1,
        "name": "Living Room",
        "devices": [{
            "serialNo": "VA1234567890",
            "deviceType": "RU02",
            "temperatureOffset": 0.0,
            "isMeasuringDevice": true
        }]
    }]
}
```

**Set Device Offset** (`setDeviceOffset()`)

```
PATCH https://hops.tado.com/homes/{homeId}/roomsAndDevices/devices/{deviceSerial}
Authorization: Bearer {access_token}
Content-Type: application/json

{
    "temperatureOffset": 2.5
}
```

**Offset calculation** (in TadoAutoAdjust):
```
offset = ESP32_temp - Tado_temp
```

Example: ESP32 reads 22°C, Tado reads 20°C -> offset = +2°C -> Tado shows 22°C

- Offset range: -10 to +10°C (clamped in `setDeviceOffset()`)
- Hysteresis: 0.5°C default (only update if change > hysteresis)
- Update interval: 5 minutes (`UPDATE_INTERVAL_MS`)

## Cross-Core Communication

### I/O to UI (Zone Updates via ServiceQueue)

```cpp
// In I/O task - when zones callback fires
tadoService->setZonesCallback([]() {
    sendTadoZonesToUI();  // Converts TadoZoneData -> TadoZone and sends via serviceQueue
});
```

### UI to I/O (Commands via TadoCommandQueue)

```cpp
// In UI task - when user adjusts temperature
tadoCommandQueue.send(TadoCommand::adjustTemp(zoneId, 0.5f));  // +0.5C

// In I/O task - process commands
TadoCommand tadoCmd;
while (tadoCommandQueue.receive(tadoCmd)) {
    switch (tadoCmd.type) {
        case TadoCommandType::SET_TEMPERATURE:
            tadoService->setZoneTemperature(tadoCmd.zoneId, tadoCmd.value);
            break;
        case TadoCommandType::ADJUST_TEMPERATURE:
            tadoService->adjustZoneTemperature(tadoCmd.zoneId, tadoCmd.value);
            break;
        case TadoCommandType::RESUME_SCHEDULE:
            tadoService->resumeSchedule(tadoCmd.zoneId);
            break;
        case TadoCommandType::START_AUTH:
            tadoService->startAuth();
            break;
        case TadoCommandType::SET_AUTO_ADJUST:
            tadoAutoAdjust->setConfig(tadoCmd.zoneId, ...);
            break;
    }
}
```

### Command Types

| Type | Description | value field |
|------|-------------|-------------|
| `START_AUTH` | Start OAuth device flow | Unused |
| `SET_TEMPERATURE` | Set absolute temperature | Target temp (e.g., 21.0) |
| `ADJUST_TEMPERATURE` | Adjust by delta | Delta (e.g., +0.5 or -0.5) |
| `RESUME_SCHEDULE` | Cancel manual override | Unused |
| `SET_AUTO_ADJUST` | Configure ESP32 auto-adjust | Target temp |
| `SYNC_MAPPING` | Sync zone mapping config | Target temp |

## MQTT Integration

### Outgoing State

Tado zone states are published via MQTT on topic `paperhome/{deviceId}/tado/state`:

```cpp
// In sendTadoZonesToUI() - publishes whenever zones change
String json = "[";
for (uint8_t i = 0; i < count; i++) {
    json += "{\"id\":" + String(zones[i].id) + ",";
    json += "\"name\":\"" + String(zones[i].name) + "\",";
    json += "\"currentTemp\":" + String(zones[i].currentTemp, 1) + ",";
    json += "\"targetTemp\":" + String(zones[i].targetTemp, 1) + ",";
    json += "\"humidity\":" + String(zones[i].humidity, 0) + ",";
    json += "\"isHeating\":" + String(zones[i].heating ? "true" : "false") + ",";
    json += "\"heatingPower\":" + String(zones[i].heatingPower) + "}";
}
json += "]";
mqttClient->publishTadoState(json);
```

### Incoming Commands

MQTT commands received on topic `paperhome/{deviceId}/command` with type `TADO_SET_TEMP`:

```json
{
    "zoneId": 1,
    "temperature": 22.0
}
```

## Configuration Constants

From `include/core/config.h` -> `namespace tado`:

| Constant | Value | Description |
|----------|-------|-------------|
| `CLIENT_ID` | `1bb50063-6b0c-4d11-bd99-387f4a91cc46` | OAuth client ID |
| `AUTH_URL` | `https://login.tado.com/oauth2/device_authorize` | Device auth endpoint |
| `TOKEN_URL` | `https://login.tado.com/oauth2/token` | Token endpoint |
| `API_URL` | `https://my.tado.com/api/v2` | API base URL |
| `HOPS_URL` | `https://hops.tado.com` | HOPS API (zone control) |
| `POLL_INTERVAL_MS` | `60000` | Zone polling interval (1 min) |
| `TOKEN_REFRESH_MS` | `540000` | Token refresh interval (9 min) |
| `AUTH_POLL_MS` | `5000` | Auth polling interval (5 sec) |
| `REQUEST_TIMEOUT_MS` | `10000` | HTTP request timeout |
| `NVS_NAMESPACE` | `"tado"` | NVS namespace for tokens |

## Error Handling

### Token Verification Retries

On startup, if tokens exist but verification fails:
- Retries up to `MAX_VERIFY_RETRIES = 5` times
- Interval: `VERIFY_RETRY_INTERVAL_MS = 10000` (10 sec)
- After max retries: clears tokens, transitions to `DISCONNECTED`

### Auth Polling Errors

| Error Code | Handling |
|------------|----------|
| `authorization_pending` | Normal - user hasn't logged in yet, continue polling |
| `slow_down` | Increase poll interval by 1 second |
| `expired_token` | Transition to ERROR state |
| `access_denied` | Transition to ERROR state |

### HTTP Error Handling

- All HTTPS requests use `WiFiClientSecure` with `setInsecure()` (no cert validation)
- Timeout: `REQUEST_TIMEOUT_MS = 10000`
- HTTP 400 responses are returned to caller for OAuth error parsing
- Token refresh failure triggers ERROR state

## UI Integration

### Controller Mapping

| Input | Action |
|-------|--------|
| D-pad Up/Down | Navigate zones |
| LB/RB | Switch main page (Hue/Tado/Sensors) |
| A | Resume schedule (cancel override) |
| LT | Decrease temperature (-0.5C) |
| RT | Increase temperature (+0.5C) |

### Tado Control Screen (`src/ui/screens/tado_control.cpp`)

Layout: 2-column grid with zone cards showing:
- Zone name + heating indicator
- Current temp -> Target temp
- Heating power bar
- Status text: "Heating" / "At target" / "Idle"

### Tado Settings Screen (`src/ui/screens/settings_tado.cpp`)

For OAuth device flow authentication:
- Shows QR code placeholder
- URL: verification_uri_complete from API
- User code display
- Expiration timer

## TadoAutoAdjust

ESP32 sensor-based temperature calibration (`src/tado/tado_auto_adjust.cpp`).

**How it works:**
1. ESP32 sensor (STCC4/BME688) provides accurate room temperature
2. TadoAutoAdjust calculates offset = ESP32_temp - Tado_temp
3. Offset is sent to Tado device via HOPS API
4. Tado schedule continues working with corrected readings

**Key structures** (`include/tado/tado_auto_adjust.h`):

| Struct | Purpose |
|--------|---------|
| `AutoAdjustConfig` | Per-zone config (zoneId, deviceSerial, hysteresis, enabled) |
| `AutoAdjustStatus` | Status for MQTT publishing (temps, offset, lastAdjustTime) |

**API:**
```cpp
TadoAutoAdjust autoAdjust;
autoAdjust.init();  // Load configs from NVS

// Configure zone (called when mapping synced from server)
autoAdjust.setConfig(zoneId, zoneName, deviceSerial, targetTemp, enabled, hysteresis);

// Run control loop (call every 5 min with ESP32 temp and Tado zones)
autoAdjust.update(esp32Temp, tadoZones, zoneCount);

// Callback when offset needs update
autoAdjust.setOffsetCallback([](const char* serial, float offset) {
    tadoService->setDeviceOffset(serial, offset);
});
```

**NVS storage:** Namespace `tado_auto`, keys `zone_0`, `zone_1`, etc.

**Constants:**
- `UPDATE_INTERVAL_MS = 300000` (5 min)
- `MIN_OFFSET = -10.0f`, `MAX_OFFSET = 10.0f`
- `AUTO_ADJUST_MAX_ZONES = 4`

## Gotchas

1. **Token refresh format**: Do NOT use Basic auth header. Send `client_id` in the POST body.

2. **API URLs differ**: User info from `my.tado.com/api/v2`, zone control from `hops.tado.com`.

3. **Temperature clamping**: `adjustZoneTemperature()` clamps to 5-25C range, offset clamps to +/-10C.

4. **Poll interval from server**: Device code response includes `interval` field - must respect it.

5. **WiFi dependency**: All operations check `WiFi.status() == WL_CONNECTED` before proceeding.

6. **State callbacks on I/O core**: Callbacks fire on Core 0; use queues to notify UI on Core 1.

7. **Device serial required for offset**: `fetchDevices()` must be called to populate `TadoZoneData.device.serialNumber`.

8. **Offset vs setpoint**: TadoAutoAdjust uses offset API (calibration), NOT setpoint changes. This preserves Tado schedules.

## Extension Points

### Adding Boost Mode

Modify `sendManualControl()`:
```cpp
doc["setting"]["isBoost"] = true;
doc["termination"]["type"] = "TIMER";
doc["termination"]["durationInSeconds"] = 1800;  // 30 min
```

### Adding Away/Home Mode

New API endpoints needed:
```
PUT /api/v2/homes/{homeId}/presenceLock
{"homePresence": "AWAY" | "HOME"}
```

### Adding Schedule Display

Fetch schedule:
```
GET /api/v2/homes/{homeId}/zones/{zoneId}/schedule/activeTimetable
```
