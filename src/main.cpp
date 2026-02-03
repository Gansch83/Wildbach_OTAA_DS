#include <algorithm> // Standard C++ sorting
#include <vector>    // Optional, but good for dynamic arrays
#include <Arduino.h>
#include <WiFi.h>  
#include <Wire.h>
#include <SSD1306Wire.h>
#include <lmic.h>
#include <hal/hal.h>
#include <SPI.h>
#include <CayenneLPP.h>

// ==========================================
// CONFIGURATION
// ==========================================

// --- Pins ---
// TTGO LoRa32 V1 specific
#define LED_GREEN 25  // Note: On some boards this is Pin 2
#define OLED_SDA 21
#define OLED_SCL 22
#define LORA_SCK 5
#define LORA_MISO 19
#define LORA_MOSI 27
#define LORA_CS 18
#define LORA_RST 23
#define LORA_DIO0 26
#define LORA_DIO1 33
#define LORA_DIO2 32

// JSN-SR04T Sensor
#define TRIG_PIN 13  // Trigger pin (RX, yellow)  
#define ECHO_PIN 4   // Echo pin (TX, orange) 

// Battery (ADC)
#define BATTERY_PIN 35 
#define BATTERY_VOLTAGE_DIVIDER 2.0 

// --- Settings ---
// Test modes:
// 0 = Production mode: Real sensor data, 15 min interval
// 1 = Test mode 1: LoRa with test data, 30 sec interval
// 2 = Test mode 2: LoRa with real sensor data, 30 sec interval
// 3 = Test mode 3: No LoRa, real sensor data, serial/OLED only, 30 sec interval
const int TEST_MODE = 3;
const int DEEP_SLEEP_SECONDS = (TEST_MODE > 0) ? 30 : 900;  // 30s for testing, 900s (15 min) for production
#define SENSOR_ID 1

// --- LoRaWAN OTAA Credentials ---
// COPY THESE FROM TTN CONSOLE -> DEVICE -> EXPANDED OVERVIEW
// Note: APPEUI and DEVEUI are in LSB format (reverse byte order)
// APPKEY is in MSB format

static const u1_t PROGMEM APPEUI[8] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }; // <--- CHANGE THIS (LSB)
static const u1_t PROGMEM DEVEUI[8] = { 0x90, 0x57, 0x07, 0xD0, 0x7E, 0xD5, 0xB3, 0x70 }; // <--- CHANGE THIS (LSB)
static const u1_t PROGMEM APPKEY[16] = { 0xCA, 0x2B, 0x1B, 0x7B, 0xEC, 0x52, 0x77, 0x70, 0xC9, 0xDA, 0x76, 0x5E, 0x62, 0x47, 0x8B, 0x31 }; // <--- CHANGE THIS (MSB)

// ==========================================
// GLOBAL OBJECTS & VARIABLES
// ==========================================

SSD1306Wire display(0x3c, OLED_SDA, OLED_SCL);
CayenneLPP lpp(51);
static osjob_t sendjob;

// RTC Memory (Survives Deep Sleep)
RTC_DATA_ATTR int bootCount = 0;
RTC_DATA_ATTR bool hasJoined = false;

// Variables
float waterLevel = 0.0;
float voltage = 0.0;

// LMIC Pin Mapping
const lmic_pinmap lmic_pins = { 
  .nss = LORA_CS, 
  .rxtx = LMIC_UNUSED_PIN, 
  .rst = LORA_RST, 
  .dio = { LORA_DIO0, LORA_DIO1, LORA_DIO2 } 
};

// OTAA Callbacks
void os_getArtEui (u1_t* buf) { memcpy_P(buf, APPEUI, 8); }
void os_getDevEui (u1_t* buf) { memcpy_P(buf, DEVEUI, 8); }
void os_getDevKey (u1_t* buf) { memcpy_P(buf, APPKEY, 16); }

// ==========================================
// HELPER FUNCTIONS
// ==========================================

void displayUpdate(String line1, String line2) {
  display.clear();
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 0, "Water Monitor #" + String(SENSOR_ID));
  display.drawString(0, 15, "Boot: " + String(bootCount));
  display.drawString(0, 30, line1);
  display.drawString(0, 45, line2);
  display.display();
}

float getBatteryVoltage() {
  // Take multiple samples for stability
  float total = 0;
  for(int i=0; i<10; i++) {
    total += analogRead(BATTERY_PIN);
    delay(10);
  }
  float raw = total / 10.0;
  // Calibrate 3.3V reference and divider
  return (raw / 4095.0) * 3.3 * BATTERY_VOLTAGE_DIVIDER; 
}

float getWaterLevel() {
  Serial.println(F("[SENSOR] Measuring..."));
  
  const int targetValid = 5;
  const int maxAttempts = 20;
  float validMeasurements[targetValid]; // Raw array
  int validCount = 0;
  
  // 1. Collect Data
  for (int i = 0; i < maxAttempts && validCount < targetValid; i++) {
    digitalWrite(TRIG_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    
    long duration = pulseIn(ECHO_PIN, HIGH, 50000); 
    
    if (duration > 0) {
      float dist = duration * 0.0343 / 2.0;
      if (dist > 2 && dist < 800) { 
         validMeasurements[validCount] = dist;
         validCount++;
         delay(50); 
      }
    }
  }

  if (validCount == 0) return 0.0; // Error

  // 2. SORTING - The Clean Way (std::sort)
  std::sort(validMeasurements, validMeasurements + validCount);

  // 3. Get Median
  float distance;
  if (validCount % 2 == 0) {
    // If even number of samples, average the two middle ones
    distance = (validMeasurements[validCount/2 - 1] + validMeasurements[validCount/2]) / 2.0;
  } else {
    // If odd, take the middle one
    distance = validMeasurements[validCount/2];
  }

  Serial.printf("[SENSOR] Median Distance: %.2f cm (Samples: %d)\n", distance, validCount);

  return distance;
}

void goToDeepSleep() {
  Serial.println(F("[SLEEP] Saving state and sleeping..."));
  
  Serial.printf("[SLEEP] Going to sleep for %d seconds...\n", DEEP_SLEEP_SECONDS);
  Serial.flush(); // Ensure message is sent before sleep
  
  display.displayOff();
  digitalWrite(LED_GREEN, LOW);
  
  esp_sleep_enable_timer_wakeup(DEEP_SLEEP_SECONDS * 1000000ULL);
  esp_deep_sleep_start();
}

void do_send(osjob_t* j) {
  // Check if there is not a current TX/RX job running
  if (LMIC.opmode & OP_TXRXPEND) {
    Serial.println(F("[LORA] OP_TXRXPEND, not sending"));
  } else {
    // Display values before sending
    Serial.println(F("=== SENDING DATA ==="));
    Serial.printf("Water Level: %.2f cm\n", waterLevel);
    Serial.printf("Battery Voltage: %.2f V\n", voltage);
    
    // Prepare Payload
    lpp.reset();
    lpp.addAnalogInput(1, waterLevel);
    lpp.addAnalogInput(2, voltage);
    
    Serial.printf("Payload size: %d bytes\n", lpp.getSize());
    
    // Send
    LMIC_setTxData2(1, lpp.getBuffer(), lpp.getSize(), 0);
    Serial.println(F("[LORA] Packet queued"));
    displayUpdate("Sending...", "Lvl: " + String(waterLevel) + "cm");
  }
}

void onEvent(ev_t ev) {
  Serial.print(F("[LORA] Event: "));
  Serial.println(ev);
  switch(ev) {
    case EV_SCAN_TIMEOUT:
      Serial.println(F("[LORA] EV_SCAN_TIMEOUT"));
      break;
    case EV_BEACON_FOUND:
      Serial.println(F("[LORA] EV_BEACON_FOUND"));
      break;
    case EV_BEACON_MISSED:
      Serial.println(F("[LORA] EV_BEACON_MISSED"));
      break;
    case EV_BEACON_TRACKED:
      Serial.println(F("[LORA] EV_BEACON_TRACKED"));
      break;
    case EV_JOINING:
      Serial.println(F("[LORA] EV_JOINING - Starting join procedure"));
      break;
    case EV_JOINED:
      Serial.println(F("[LORA] EV_JOINED - Network joined!"));
      hasJoined = true;
      LMIC_setLinkCheckMode(0);
      displayUpdate("Joined!", "Sending data...");
      // After join, send the data
      do_send(&sendjob);
      break;
    case EV_JOIN_FAILED:
      Serial.println(F("[LORA] EV_JOIN_FAILED"));
      displayUpdate("Join Failed!", "Retrying...");
      break;
    case EV_REJOIN_FAILED:
      Serial.println(F("[LORA] EV_REJOIN_FAILED"));
      break;
    case EV_TXCOMPLETE:
      Serial.println(F("[LORA] EV_TXCOMPLETE"));
      if (LMIC.txrxFlags & TXRX_ACK)
        Serial.println(F("[LORA] Received ack"));
      if (LMIC.dataLen) {
        Serial.print(F("[LORA] Received "));
        Serial.print(LMIC.dataLen);
        Serial.println(F(" bytes"));
      }
      displayUpdate("Sent!", "Going to Sleep...");
      delay(500); // Allow display to render
      goToDeepSleep();
      break;
    case EV_LOST_TSYNC:
      Serial.println(F("[LORA] EV_LOST_TSYNC"));
      break;
    case EV_RESET:
      Serial.println(F("[LORA] EV_RESET"));
      break;
    case EV_RXCOMPLETE:
      Serial.println(F("[LORA] EV_RXCOMPLETE"));
      break;
    case EV_LINK_DEAD:
      Serial.println(F("[LORA] EV_LINK_DEAD"));
      break;
    case EV_LINK_ALIVE:
      Serial.println(F("[LORA] EV_LINK_ALIVE"));
      break;
    case EV_TXSTART:
      Serial.println(F("[LORA] EV_TXSTART - Transmitting..."));
      break;
    case EV_TXCANCELED:
      Serial.println(F("[LORA] EV_TXCANCELED"));
      break;
    case EV_RXSTART:
      Serial.println(F("[LORA] EV_RXSTART"));
      break;
    case EV_JOIN_TXCOMPLETE:
      Serial.println(F("[LORA] EV_JOIN_TXCOMPLETE - Join request sent, waiting for response"));
      displayUpdate("Join req sent", "Waiting...");
      break;
    default:
      Serial.print(F("[LORA] Unknown event: "));
      Serial.println((unsigned) ev);
      break;
  }
}

// ==========================================
// SETUP & LOOP
// ==========================================

void setup() {
  Serial.begin(115200);
  delay(100); // Allow serial to initialize
  
  // Check wake reason
  esp_sleep_wakeup_cause_t wakeup_reason = esp_sleep_get_wakeup_cause();
  Serial.println(F("\n=== WAKE UP ==="));
  switch(wakeup_reason) {
    case ESP_SLEEP_WAKEUP_TIMER:
      Serial.println(F("[WAKE] Timer wakeup (Deep Sleep worked!)"));
      break;
    case ESP_SLEEP_WAKEUP_EXT0:
      Serial.println(F("[WAKE] External RTC_IO wakeup"));
      break;
    default:
      Serial.println(F("[WAKE] Power on or reset"));
      break;
  }
  
  // Hardware Init
  pinMode(LED_GREEN, OUTPUT);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  
  // Battery
  analogReadResolution(12);
  
  // Display
  display.init();
  display.flipScreenVertically();
  display.setFont(ArialMT_Plain_10);
  
  // Increment Boot Count
  bootCount++;
  Serial.printf("[BOOT] Number: %d\n", bootCount);

  // 1. Measure Sensors
  if (TEST_MODE == 1) {
    // Test mode 1: Use hardcoded test data
    voltage = 9.87;
    waterLevel = 123.4;
    Serial.println(F("[TEST MODE 1] Using test data (LoRa + test values)"));
  } else if (TEST_MODE == 2) {
    // Test mode 2: Use real sensor data with short interval
    voltage = getBatteryVoltage();
    waterLevel = getWaterLevel();
    Serial.println(F("[TEST MODE 2] Using real sensor data (LoRa + real values)"));
  } else if (TEST_MODE == 3) {
    // Test mode 3: Use real sensor data, no LoRa transmission
    voltage = getBatteryVoltage();
    waterLevel = getWaterLevel();
    Serial.println(F("[TEST MODE 3] Using real sensor data (No LoRa, Serial/OLED only)"));
  } else {
    // Production mode: Real sensor data with normal interval
    voltage = getBatteryVoltage();
    waterLevel = getWaterLevel();
    Serial.println(F("[PRODUCTION MODE] Using real sensor data"));
  }
  
  displayUpdate("Lvl: " + String(waterLevel) + " cm", "Bat: " + String(voltage) + " V");

  // 2. Test Mode 3: Skip LoRa, just display and sleep
  if (TEST_MODE == 3) {
    Serial.println(F("\n=== DATA OUTPUT (NO LORA) ==="));
    Serial.printf("Water Level: %.2f cm\n", waterLevel);
    Serial.printf("Battery Voltage: %.2f V\n", voltage);
    Serial.printf("Boot Count: %d\n", bootCount);
    
    displayUpdate("Lvl: " + String(waterLevel) + " cm", "Bat: " + String(voltage) + " V");
    delay(3000); // Show display for 3 seconds
    
    Serial.println(F("[NO LORA MODE] Going to sleep..."));
    goToDeepSleep();
    return; // Exit setup, will never reach loop
  }

  // 2. Setup LoRaWAN (Modes 0, 1, 2)
  Serial.println(F("\n=== LoRaWAN SETUP ==="));
  os_init();
  LMIC_reset();

  Serial.print(F("[LORA] APPEUI: "));
  for (int i = 7; i >= 0; i--) {
    Serial.printf("%02X", pgm_read_byte(&APPEUI[i]));
  }
  Serial.println();
  Serial.print(F("[LORA] DEVEUI: "));
  for (int i = 7; i >= 0; i--) {
    Serial.printf("%02X", pgm_read_byte(&DEVEUI[i]));
  }
  Serial.println();

  // EU868 Configuration
  LMIC_setClockError(MAX_CLOCK_ERROR * 10 / 100);  // Increase clock error tolerance
  
  // Set data rate and TX power for join
  LMIC_setDrTxpow(DR_SF7, 14);
  
  // Disable link check validation
  LMIC_setLinkCheckMode(0);
  
  // Set RX2 data rate
  LMIC.dn2Dr = DR_SF9;
  
  // Enable adaptive data rate
  LMIC_setAdrMode(1);

  // 3. Start Join or Send Data
  if (!hasJoined) {
    Serial.println(F("[LORA] Starting OTAA Join..."));
    displayUpdate("Joining...", "OTAA");
    LMIC_startJoining();
  } else {
    Serial.println(F("[LORA] Already joined, sending data"));
    do_send(&sendjob);
  }
}

void loop() {
  os_runloop_once();
}