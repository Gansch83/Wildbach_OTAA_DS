# Wildbach Water Level Monitor - OTAA

LoRaWAN water level monitoring system using **OTAA (Over-The-Air Activation)** for ESP32 TTGO LoRa32 V1 boards with JSN-SR04T ultrasonic sensor.

## Features

- 🌊 Water level measurement using JSN-SR04T ultrasonic sensor
- 🔋 Battery voltage monitoring
- 📡 LoRaWAN connectivity using OTAA
- 💤 Deep sleep mode for power efficiency
- 📊 Data transmission via Cayenne LPP format
- 🖥️ OLED display for status updates

## Hardware Requirements

- **ESP32 TTGO LoRa32 V1** board
- **JSN-SR04T** ultrasonic distance sensor
- **SSD1306 OLED** display (128x64)
- Battery with voltage divider for monitoring

## Pin Configuration

| Component | Pin |
|-----------|-----|
| LED Green | GPIO 25 |
| OLED SDA | GPIO 21 |
| OLED SCL | GPIO 22 |
| LoRa SCK | GPIO 5 |
| LoRa MISO | GPIO 19 |
| LoRa MOSI | GPIO 27 |
| LoRa CS | GPIO 18 |
| LoRa RST | GPIO 23 |
| LoRa DIO0 | GPIO 26 |
| LoRa DIO1 | GPIO 33 |
| LoRa DIO2 | GPIO 32 |
| Sensor TRIG | GPIO 13 |
| Sensor ECHO | GPIO 4 |
| Battery ADC | GPIO 35 |

## LoRaWAN Configuration (OTAA)

### 1. Create a Device in The Things Network

1. Go to [The Things Network Console](https://console.thethingsnetwork.org/)
2. Create a new application or select an existing one
3. Add a new device with **OTAA** activation method
4. Note down the credentials (you'll need them in the next step)

### 2. Configure Credentials in Code

Open `src/main.cpp` and update the following credentials around line 48:

```cpp
// APPEUI (JoinEUI) - in LSB format (reverse byte order from TTN)
static const u1_t PROGMEM APPEUI[8] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

// DEVEUI - in LSB format (reverse byte order from TTN)
static const u1_t PROGMEM DEVEUI[8] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

// APPKEY - in MSB format (same as shown in TTN)
static const u1_t PROGMEM APPKEY[16] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
```

#### Important: Byte Order Conversion

**APPEUI and DEVEUI** must be in **LSB (Least Significant Byte)** format:
- TTN shows: `70B3D57ED0068D06`
- Enter in code: `{ 0x06, 0x8D, 0x06, 0xD0, 0x7E, 0xD5, 0xB3, 0x70 }`

**APPKEY** stays in **MSB (Most Significant Byte)** format:
- TTN shows: `A1B2C3D4E5F6071829AA3B4C5D6E7F80`
- Enter in code: `{ 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6, 0x07, 0x18, 0x29, 0xAA, 0x3B, 0x4C, 0x5D, 0x6E, 0x7F, 0x80 }`

## Installation & Upload

### 1. Install PlatformIO

If you haven't already, install [PlatformIO](https://platformio.org/) or use the VS Code extension.

### 2. Build and Upload

```bash
# Build the project
pio run

# Upload to device
pio run --target upload

# Monitor serial output
pio device monitor
```

Or use VS Code PlatformIO tasks:
- **Build**: PlatformIO: Build
- **Upload**: PlatformIO: Upload
- **Monitor**: PlatformIO: Monitor

## Configuration Options

Edit `src/main.cpp` to customize settings:

```cpp
// Test modes:
// 0 = Production mode: Real sensor data, 15 min interval
// 1 = Test mode 1: LoRa with test data, 30 sec interval
// 2 = Test mode 2: LoRa with real sensor data, 30 sec interval
// 3 = Test mode 3: No LoRa, real sensor data, serial/OLED only, 30 sec interval
const int TEST_MODE = 1;
const int DEEP_SLEEP_SECONDS = (TEST_MODE > 0) ? 30 : 900;
#define SENSOR_ID 1  // Unique ID for this sensor
```

### Test Modes Explained

- **Mode 0 (Production)**: Uses real sensor measurements with 15-minute deep sleep intervals for battery-efficient deployment
- **Mode 1 (Test - Fake Data)**: Sends hardcoded test values (9.87V, 123.4cm) via LoRa every 30 seconds - ideal for testing LoRaWAN connectivity without sensor
- **Mode 2 (Test - Real Data with LoRa)**: Uses actual sensor readings and transmits via LoRa every 30 seconds - useful for validating sensor functionality and data transmission together
- **Mode 3 (Sensor Test Only)**: Uses real sensor data but **skips LoRa** entirely - displays values on serial monitor and OLED only, 30 second interval - perfect for testing sensors without network dependency

## Data Payload

Data is sent using **Cayenne LPP** format:

| Channel | Type | Description |
|---------|------|-------------|
| 1 | Analog Input | Water level (cm) |
| 2 | Analog Input | Battery voltage (V) |

## Operation Flow

1. **Wake up** from deep sleep (or power on)
2. **Measure** water level and battery voltage
3. **LoRaWAN Join** (OTAA) - first time only, remembered after join
4. **Send data** via LoRaWAN
5. **Deep sleep** for configured duration
6. Repeat from step 1

## OTAA vs ABP

This project uses **OTAA** which:
- ✅ Is more secure (keys derived during join)
- ✅ Automatically handles session management
- ✅ Better for production deployments
- ✅ Complies with LoRaWAN best practices
- ⚠️ Requires initial join (may take 5-10 seconds)

For the ABP version, see the [Wildbach_ABP_DS](../Wildbach_ABP_DS/) project.

## Troubleshooting

### Device won't join network

1. **Check APPEUI**: Verify it's not all zeros `00:00:00:00:00:00:00:00`
2. **Verify byte order**: APPEUI and DEVEUI must be reversed from TTN
3. **Check APPKEY**: Must match TTN exactly (MSB format)
4. **Gateway coverage**: Ensure you're in range of a TTN gateway
5. **TTN device status**: Check your device is active in TTN console

### Serial output shows "Unknown event"

- The code now includes comprehensive event logging
- Check the event number and refer to LMIC documentation

### No data in TTN console

- Verify the device joined successfully (look for `EV_JOINED` in serial output)
- Check payload format matches your TTN decoder
- Ensure gateway is receiving and forwarding messages

## Dependencies

Automatically installed via PlatformIO:

- `mcci-catena/MCCI LoRaWAN LMIC library` (v4.1.1+)
- `electroniccats/CayenneLPP` (v1.5.0+)
- `thingpulse/ESP8266 and ESP32 OLED driver for SSD1306 displays` (v4.4.0+)

## License

This project is provided as-is for educational and research purposes.

## Author

Created for wildbach water level monitoring research project.
