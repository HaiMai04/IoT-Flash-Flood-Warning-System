#include <Arduino.h>
#include <HardwareSerial.h>
#include <math.h>

// ============================================================================
// PROJECT: FLASH-FLOOD & LANDSLIDE MONITORING SYSTEM (DATN)
// NODE:    N02 — UPSTREAM STREAM / GULLY WATER-LEVEL MONITORING NODE
// TARGET:  ESP32 DevKit V1 / ESP32-WROOM-32
// SENSOR:  Waterproof Ultrasonic Sensor AJ-SR04M (Trigger/Echo Mode)
// TELEMETRY: LoRa E32-433T20D (UART2, Transparent Mode, 115200 8N1)
// NOTE:    N02 ONLY measures physical water level (H) from distance (D).
//          Rise rate, rate scoring, and flow trend have been permanently removed.
// ============================================================================

// ============================================================================
// 1. PIN DEFINITIONS (FIXED HARDWARE ASSIGNMENT)
// ============================================================================
#define ULTRASONIC_TRIG_PIN   25   // AJ-SR04M Trigger Pulse Output
#define ULTRASONIC_ECHO_PIN   26   // AJ-SR04M Echo Pulse Input

#define E32_RX_PIN            16   // ESP32 RX2 <- E32 TXD
#define E32_TX_PIN            17   // ESP32 TX2 -> E32 RXD

// ============================================================================
// 2. SENSOR GEOMETRY & PHYSICAL CONFIGURATION
// ============================================================================
// Height of ultrasonic sensor face above the stream bed / model bottom.
// Calibrated for the physical prototype model geometry (400 mm).
constexpr int BOTTOM_REFERENCE_MM     = 400;

// Plausible distance measurement limits for AJ-SR04M demo setup (in mm).
// AJ-SR04M has a blind zone of ~200 mm; demo channel depth is 0 - 100 mm (D: 300-400 mm).
constexpr int DISTANCE_MIN_VALID_MM   = 200;   // Blind zone cutoff
constexpr int DISTANCE_MAX_VALID_MM   = 1000;  // Demo physical ceiling limit

// Pulse echo timeout (microseconds).
// Sound travels 1000 mm round trip (2000 mm) in ~5.8 ms.
// A 25,000 us timeout (~4.3 meters) prevents long blocking if echo is lost.
constexpr unsigned long ECHO_TIMEOUT_US = 25000UL;

// ============================================================================
// 3. TIMING CONSTANTS & FILTER CONFIGURATION
// ============================================================================
constexpr unsigned long SAMPLE_INTERVAL_MS    = 120UL;   // Ultrasonic sampling every 120 ms
constexpr unsigned long LORA_TX_INTERVAL_MS   = 1000UL;  // LoRa telemetry transmission every 1000 ms
constexpr unsigned long SERIAL_DEBUG_MS       = 1000UL;  // Serial monitor diagnostics every 1000 ms
constexpr unsigned long WATER_DATA_TIMEOUT_MS = 3000UL;  // Hold last valid reading up to 3000 ms on echo dropout

// Median filter buffer depth for spike rejection
constexpr uint8_t MEDIAN_WINDOW_SIZE         = 5;

// ============================================================================
// 4. GLOBAL STATE VARIABLES
// ============================================================================

// Distance and water level quantities (mm)
int  distanceRawMm        = -1;
int  distanceFilteredMm   = -1;
int  waterLevelMm         = -1;
bool sensorValid          = false;
int  lastTxWaterLevelMm   = -1;
bool lastTxSensorValid    = false;
bool waterTxPending       = false;
unsigned long lastWaterEventMs = 0;

// Hold last valid reading within timeout window (prevents 40 -> 0 -> 40 oscillation)
bool          hasValidReading       = false;
int           lastValidDistanceMm   = -1;
int           lastValidWaterLevelMm = -1;
unsigned long lastValidReadingMs    = 0;

// Median filter sliding window
int     medianBuffer[MEDIAN_WINDOW_SIZE] = {0};
uint8_t medianHead  = 0;
uint8_t medianCount = 0;

// Non-blocking scheduling timers
unsigned long lastSampleMs          = 0;
unsigned long lastLoraTxMs          = 0;
unsigned long lastSerialDebugMs     = 0;
uint32_t      loraTxCount           = 0;

// Static LoRa transmission test mode (Section 15):
// 0 = Normal operation (measure AJ-SR04M)
// 1 = Static test mode (send N2,D=300,H=100,V=1 every second without sensor)
#define N02_LORA_TEST_MODE 0

// Packet buffer and transmission metrics
char   loraTxPacket[64] = {0};
size_t lastBytesWritten = 0;

// ============================================================================
// 5. ULTRASONIC SENSOR MEASUREMENT (TRIGGER / ECHO MODE)
// ============================================================================

/**
 * @brief Sends a 10 us trigger pulse and measures round-trip echo pulse width.
 * @param[out] raw_mm Calculated distance in mm if measurement valid.
 * @return true if echo received and within plausible range [200, 1000] mm, false otherwise.
 */
bool readUltrasonicRaw(int &raw_mm) {
  // Ensure trigger pin starts LOW
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);
  delayMicroseconds(2);

  // Send standard 10 us ultrasonic trigger pulse
  digitalWrite(ULTRASONIC_TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);

  // Measure echo pulse width (HIGH duration in microseconds)
  unsigned long duration_us = pulseIn(ULTRASONIC_ECHO_PIN, HIGH, ECHO_TIMEOUT_US);

  if (duration_us == 0) {
    raw_mm = -1;
    return false;
  }

  // Physical speed of sound in air at 20°C: v = 343 m/s = 0.343 mm/us
  // Distance D = (duration_us * 0.343 mm/us) / 2 = duration_us * 0.1715 mm
  int dist = (int)lroundf((float)duration_us * 0.1715f);

  // Validate against physical blind zone and demo ceiling
  if (dist < DISTANCE_MIN_VALID_MM || dist > DISTANCE_MAX_VALID_MM) {
    raw_mm = dist;
    return false;
  }

  raw_mm = dist;
  return true;
}

// ============================================================================
// 6. SENSOR FILTERING & WATER LEVEL COMPUTATION (MEDIAN + HOLD LAST VALID)
// ============================================================================

/**
 * @brief Updates the median filter with valid samples and rejects noise spikes.
 *        If single samples drop out, holds last valid reading up to WATER_DATA_TIMEOUT_MS.
 *        Only marks sensor invalid if no valid echo is received for > 3000 ms.
 */
void updateDistanceFilter(bool raw_ok, int raw_mm, unsigned long now_ms) {
  distanceRawMm = raw_mm;

  if (raw_ok && raw_mm >= DISTANCE_MIN_VALID_MM && raw_mm <= DISTANCE_MAX_VALID_MM) {
    // Insert valid reading into circular median buffer
    medianBuffer[medianHead] = raw_mm;
    medianHead = (medianHead + 1) % MEDIAN_WINDOW_SIZE;
    if (medianCount < MEDIAN_WINDOW_SIZE) {
      medianCount++;
    }

    // Copy active samples and perform simple insertion sort to find median
    int temp[MEDIAN_WINDOW_SIZE];
    for (uint8_t i = 0; i < medianCount; i++) {
      temp[i] = medianBuffer[i];
    }

    for (uint8_t i = 1; i < medianCount; i++) {
      int key = temp[i];
      int j = i - 1;
      while (j >= 0 && temp[j] > key) {
        temp[j + 1] = temp[j];
        j--;
      }
      temp[j + 1] = key;
    }

    distanceFilteredMm = temp[medianCount / 2];

    // Compute water level H = constrain(BOTTOM_REFERENCE_MM - distanceFilteredMm, 0, BOTTOM_REFERENCE_MM)
    int h = BOTTOM_REFERENCE_MM - distanceFilteredMm;
    waterLevelMm = constrain(h, 0, BOTTOM_REFERENCE_MM);

    // Save as last valid measurement
    lastValidDistanceMm   = distanceFilteredMm;
    lastValidWaterLevelMm = waterLevelMm;
    lastValidReadingMs    = now_ms;
    hasValidReading       = true;
    sensorValid           = true;
  } else {
    // Current sample timed out, lost echo, or out of range
    // Check if within acceptable grace timeout (hold last valid)
    if (hasValidReading && (now_ms - lastValidReadingMs <= WATER_DATA_TIMEOUT_MS)) {
      distanceFilteredMm = lastValidDistanceMm;
      waterLevelMm       = lastValidWaterLevelMm;
      sensorValid        = true;
    } else {
      // Signal lost for longer than WATER_DATA_TIMEOUT_MS
      sensorValid        = false;
      distanceFilteredMm = -1;
      waterLevelMm       = -1;
      medianCount        = 0;
      medianHead         = 0;
      hasValidReading    = false;
    }
  }

  // Trigger immediate event-driven LoRa TX when water level changes by >= 8 mm or score threshold crossed
  int prevScore = (lastTxWaterLevelMm < 0) ? -1 : ((lastTxWaterLevelMm < 50) ? 0 : ((lastTxWaterLevelMm < 100) ? 50 : 100));
  int curScore  = (!sensorValid || waterLevelMm < 0) ? -1 : ((waterLevelMm < 50) ? 0 : ((waterLevelMm < 100) ? 50 : 100));
  if (sensorValid != lastTxSensorValid || curScore != prevScore || abs(waterLevelMm - lastTxWaterLevelMm) >= 8) {
    waterTxPending   = true;
    lastWaterEventMs = now_ms;
  }
}

// ============================================================================
// 7. LORA PACKET BUILDER & TRANSMITTER
// ============================================================================

/**
 * @brief Formats compact newline-terminated ASCII packet:
 *        N2,D=<distance_mm>,H=<water_level_mm>,V=<valid>\n
 */
void buildPacket(char* buf, size_t buf_size) {
  if (sensorValid && waterLevelMm >= 0 && distanceFilteredMm > 0) {
    snprintf(buf, buf_size, "N2,D=%d,H=%d,V=1\n", distanceFilteredMm, waterLevelMm);
  } else {
    snprintf(buf, buf_size, "N2,D=-1,H=-1,V=0\n");
  }
}

/**
 * @brief Sends formatted telemetry packet over ESP32 UART2 to LoRa E32-433T20D.
 */
void sendLoRaPacket() {
#if N02_LORA_TEST_MODE
  snprintf(loraTxPacket, sizeof(loraTxPacket), "N2,D=300,H=100,V=1\n");
#else
  buildPacket(loraTxPacket, sizeof(loraTxPacket));
#endif
  lastTxWaterLevelMm = waterLevelMm;
  lastTxSensorValid  = sensorValid;
  size_t pkt_len = strlen(loraTxPacket);
  lastBytesWritten = Serial2.write((const uint8_t*)loraTxPacket, pkt_len);
  Serial2.flush();
  loraTxCount++;
}

// ============================================================================
// 8. SERIAL DEBUGGING & DIAGNOSTICS (SECTION 37 & 38)
// ============================================================================

void printDebug() {
  Serial.println("========================================");
  Serial.println("[N02 WATER]");
  Serial.println("========================================");
  Serial.print("Raw samples: ");
  for (uint8_t i = 0; i < MEDIAN_WINDOW_SIZE; i++) {
    if (i < medianCount) {
      Serial.printf("D%u=%d ", i + 1, medianBuffer[i]);
    } else {
      Serial.printf("D%u=-- ", i + 1);
    }
  }
  Serial.println();
  Serial.printf("ValidSamples     : %u / %u\n", medianCount, MEDIAN_WINDOW_SIZE);
  if (sensorValid) {
    Serial.printf("FilteredDistance : %d mm\n", distanceFilteredMm);
    Serial.printf("WaterLevel       : %d mm (Ref: %d mm)\n", waterLevelMm, BOTTOM_REFERENCE_MM);
    Serial.println("SensorValid      : YES");
  } else {
    Serial.println("FilteredDistance : INVALID (-1)");
    Serial.println("WaterLevel       : INVALID (-1)");
    Serial.println("SensorValid      : NO");
  }

  size_t pkt_len = strlen(loraTxPacket);
  Serial.printf("LoRa TX (#%lu, %u B): %s",
                (unsigned long)loraTxCount, (unsigned)pkt_len, loraTxPacket);

  // SECTION 38: BẮT BUỘC LOG TRUYỀN THÔNG COM DEBUG
  Serial.println("\n[N02 COM DEBUG]");
  Serial.println("UART2 baud = 115200");
  Serial.printf("RX = GPIO%d\n", E32_RX_PIN);
  Serial.printf("TX = GPIO%d\n", E32_TX_PIN);
  Serial.printf("Packet = %s", loraTxPacket);
  Serial.printf("Packet length = %u\n", (unsigned)pkt_len);
  Serial.printf("Serial2 bytes written = %u\n", (unsigned)lastBytesWritten);
  Serial.printf("TX counter = %lu\n", (unsigned long)loraTxCount);
  Serial.println("----------------------------------------");
}

// ============================================================================
// 9. SETUP & MAIN LOOP
// ============================================================================

void setup() {
  // 1. Initialize USB Serial for diagnostics
  Serial.begin(115200);
  delay(100);

  Serial.println("\n\n========================================");
  Serial.println("BOOTING NODE N02 — WATER-LEVEL MONITOR");
  Serial.printf("BOTTOM_REFERENCE_MM : %d mm\n", BOTTOM_REFERENCE_MM);
  Serial.printf("VALIDITY RANGE      : [%d, %d] mm\n", DISTANCE_MIN_VALID_MM, DISTANCE_MAX_VALID_MM);
  Serial.printf("ULTRASONIC PINS     : TRIG=GPIO%d, ECHO=GPIO%d\n", ULTRASONIC_TRIG_PIN, ULTRASONIC_ECHO_PIN);
  Serial.printf("LORA E32 UART2 PINS : RX=GPIO%d, TX=GPIO%d (115200 8N1)\n", E32_RX_PIN, E32_TX_PIN);
  Serial.println("========================================");

  // 2. Initialize AJ-SR04M Ultrasonic GPIOs
  pinMode(ULTRASONIC_TRIG_PIN, OUTPUT);
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);
  pinMode(ULTRASONIC_ECHO_PIN, INPUT);

  // 3. Initialize LoRa E32-433T20D UART2
  Serial2.begin(115200, SERIAL_8N1, E32_RX_PIN, E32_TX_PIN);

  // 4. Clear filter buffers and state
  medianCount = 0;
  medianHead = 0;
  hasValidReading = false;
  lastValidDistanceMm = -1;
  lastValidWaterLevelMm = -1;

  // 5. Initialize non-blocking timers
  unsigned long now = millis();
  lastSampleMs = now;
  lastLoraTxMs = now;
  lastSerialDebugMs = now;

  // 6. Perform initial sample and build first packet
  int initial_raw = -1;
  bool ok = readUltrasonicRaw(initial_raw);
  updateDistanceFilter(ok, initial_raw, now);
  sendLoRaPacket();

  Serial.println("[SETUP] Node N02 initialized. Scheduler active.\n");
}

void loop() {
  unsigned long now = millis();

  // 1. FAST SENSOR LOOP: Sample ultrasonic distance every 200 ms
  if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    lastSampleMs = now;
    int raw_mm = -1;
    bool ok = readUltrasonicRaw(raw_mm);
    updateDistanceFilter(ok, raw_mm, now);
  }

  // 2. TELEMETRY LOOP: Event-driven LoRa TX (min 200ms spacing) or periodic every 1000 ms
  if ((waterTxPending && (now - lastLoraTxMs >= 200UL)) || (now - lastLoraTxMs >= LORA_TX_INTERVAL_MS)) {
    bool wasEvent  = waterTxPending;
    waterTxPending = false;
    lastLoraTxMs   = now;
    unsigned long txStartMs = millis();
    sendLoRaPacket();
    unsigned long txEndMs = millis();
    if (wasEvent) {
      Serial.printf("[LAT][N02] waterMm=%d distMm=%d eventMs=%lu txStartMs=%lu txEndMs=%lu nodeLatMs=%lu\n",
                    waterLevelMm, distanceFilteredMm, lastWaterEventMs, txStartMs, txEndMs,
                    (txStartMs >= lastWaterEventMs) ? (txStartMs - lastWaterEventMs) : 0UL);
    }
  }

  // 3. DIAGNOSTICS LOOP: Print USB Serial debug every 1000 ms
  if (now - lastSerialDebugMs >= SERIAL_DEBUG_MS) {
    lastSerialDebugMs = now;
    printDebug();
  }
}
