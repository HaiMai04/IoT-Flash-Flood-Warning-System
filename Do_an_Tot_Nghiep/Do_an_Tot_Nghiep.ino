#include <Arduino.h>
#include <Wire.h>
#include <HardwareSerial.h>
#include <math.h>
#include "soil_calibration.h"

// ============================================================================
// PROJECT: FLASH-FLOOD & LANDSLIDE MONITORING SYSTEM (DATN)
// NODE:    N01 — UPSTREAM / SLOPE MONITORING NODE
// TARGET:  ESP32 DevKit V1 / ESP32-WROOM-32
// ROLE:    Physical parameter sensing (Rain, Soil ADC/Dielectric, Slope Tilt)
//          LoRa telemetry via E32-433T20D UART transparent mode.
// NOTE:    NO warning decision on N01. Warning engine resides at Gateway.
//          R19 Ultrasonic has been migrated to Node N02.
// ============================================================================

// ============================================================================
// 1. PIN MAPPING (PROVEN HARDWARE)
// ============================================================================
#define RAIN_PIN        27   // Hall A3144 digital output (Tipping Bucket Rain Gauge)
#define SOIL_PIN        35   // Capacitive Soil Moisture V1.2 analog output (ADC1)

#define I2C_SDA         21   // ADXL345 SDA
#define I2C_SCL         22   // ADXL345 SCL

#define LORA_RX         16   // ESP32 RX2 <- E32 TXD
#define LORA_TX         17   // ESP32 TX2 -> E32 RXD

// GPIO25 and GPIO26 were previously used for R19 ultrasonic.
// R19 is NO LONGER part of N01. GPIO25 and GPIO26 are intentionally unassigned.

// ============================================================================
// 2. RAIN GAUGE CONFIGURATION
// ============================================================================
// Physical calibration:
//   Funnel area A = 9498.5 mm^2, bucket volume V = 6 mL = 6000 mm^3
//   RAIN_MM_PER_TIP = V / A = 6000 / 9498.5 = 0.63168 mm/tip
#define RAIN_MM_PER_TIP             0.63168f

// Rolling 10-minute time window for rain intensity (600 seconds)
#define RAIN_WINDOW_SEC             600
#define RAIN_BIN_DURATION_MS        60000UL   // 1 minute per bin
#define RAIN_NUM_BINS               10        // 10 bins x 60s = 600s

// Hall sensor interrupt edge and mechanical bounce dead-time filter
#define RAIN_INT_EDGE               FALLING
#define TIP_DEAD_TIME_MS            350UL     // Hardware-proven debounce dead-time

// Quản lý lượng mưa phiên làm việc trong RAM thuần túy (Volatile Session Rain)
// KHÔNG lưu Flash / NVS, tự động reset về 0 mỗi khi Node N01 khởi động lại

// ============================================================================
// 3. SOIL SENSOR CONFIGURATION & MODES
// ============================================================================
// Compile-time flag for laboratory soil calibration mode:
// 0 = Normal N01 sensing & LoRa telemetry
// 1 = Laboratory CSV output over Serial (millis,soil_adc_raw,soil_adc_filtered)
#define SOIL_CALIBRATION_MODE       0

// Moving average sample depth for analog dielectric response filtering
#define SOIL_OVERSAMPLE_COUNT       16        // Instantaneous oversampling
#define SOIL_FILTER_SAMPLES         4         // Fast 4-sample moving average (4 x 100ms = 400ms)

// ============================================================================
// 4. ADXL345 CONFIGURATION (SLOPE TILT / DEFORMATION SENSOR)
// ============================================================================
#define ADXL345_ADDR                0x53
#define ADXL_LSB_TO_G               0.0039f   // Full resolution: ~3.9 mg/LSB

#define ADXL_SAMPLE_INTERVAL_MS     20UL      // Fast sampling at 50 Hz
#define ADXL_SETTLE_MS              200UL     // Startup stabilization delay
#define ADXL_BASELINE_SAMPLES       250       // 250 samples @ 50 Hz = 5.0 seconds baseline

// Exponential Low-Pass Filter coefficient for gravity vector extraction:
// G[k] = alpha * G[k-1] + (1 - alpha) * A[k]
// alpha = 0.78f at 50 Hz settles in ~120 ms while isolating gravity for tilt
#define ADXL_GRAVITY_LPF_ALPHA      0.78f

// ============================================================================
// GLOBAL STATE & DATA STRUCTURES
// ============================================================================

// --- Rainfall Variables (ISR & Thread-Safe Copy — RAM-Only Session) ---
portMUX_TYPE rainMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t isr_rain_tip_total        = 0;
volatile uint32_t isr_rain_last_tip_ms      = 0;
volatile uint32_t isr_rain_pending_window   = 0;
volatile uint32_t isr_rain_rejected_pulses  = 0;
volatile bool     isr_candidate_pending     = false;
volatile uint32_t isr_candidate_start_us    = 0;
volatile uint32_t isr_candidate_start_ms    = 0;

// Biến lượng mưa phiên làm việc hiện tại (rainTipsSession & rainAccumulatedSession)
uint32_t rain_tip_total                     = 0;
uint32_t rain_rejected_pulses               = 0;
float    rain_total_mm                      = 0.0f;

uint16_t rain_min_bins[RAIN_NUM_BINS]       = {0};
uint8_t  rain_current_bin                   = 0;
unsigned long last_rain_bin_advance_ms      = 0;
uint32_t tips_10min                         = 0;
float    rain_10min_mm                      = 0.0f;
float    rain_intensity_10min_mmh           = 0.0f;

// --- Soil Variables (Relative Soil Wetting Architecture) ---
uint16_t soil_adc_raw                       = 0;
uint16_t soil_adc_filtered                  = 0;
uint16_t prev_soil_adc_filtered             = 0;
uint16_t last_tx_soil_adc                   = 0;
uint16_t soil_history[SOIL_FILTER_SAMPLES]  = {0};
uint8_t  soil_hist_idx                      = 0;
bool     soil_hist_filled                   = false;

bool     soil_cal_valid                     = true;   // New empirical calibration active
float    soil_wetting_pct                   = 0.0f;   // Relative Soil Wetting Index (0.0 - 100.0 %)
uint8_t  soil_score                         = 0;      // 0, 50, 100
uint8_t  soil_candidate_score               = 0;
unsigned long soil_candidate_start_ms       = 0;
bool     soil_score_initialized             = false;

// --- ADXL345 Variables ---
bool     adxl_ok                            = false;
bool     adxl_baseline_ready                = false;
uint8_t  adxl_devid                         = 0;

int16_t  accel_x_raw = 0, accel_y_raw = 0, accel_z_raw = 0;
float    accel_x_g   = 0.0f, accel_y_g = 0.0f, accel_z_g = 0.0f;

// Baseline gravity vector G0 = (gx0, gy0, gz0)
float    gx0_g = 0.0f, gy0_g = 0.0f, gz0_g = 1.0f;
float    g0_norm = 1.0f;

// Filtered gravity vector G = (gx_filt, gy_filt, gz_filt)
float    gx_filt = 0.0f, gy_filt = 0.0f, gz_filt = 1.0f;
float    tilt_change_deg                    = 0.0f;
uint8_t  tilt_score_state                   = 0;
float    last_tx_tilt_deg                   = 0.0f;
uint8_t  last_tx_tilt_score                 = 0;
bool     tilt_motion_active                 = false;
unsigned long tilt_motion_start_ms          = 0;

// --- Scheduling Timers ---
unsigned long last_adxl_sample_ms           = 0;
unsigned long last_soil_sample_ms           = 0;
unsigned long last_lora_tx_ms               = 0;
unsigned long last_serial_debug_ms          = 0;
uint32_t      lora_packet_count             = 0;
char          lora_tx_packet[72]            = {0};
unsigned long last_rain_event_ms            = 0;
unsigned long last_rain_metrics_ready_ms    = 0;
bool          rain_tx_pending               = false;
bool          tilt_tx_pending               = false;
bool          soil_tx_pending               = false;
unsigned long last_sensor_event_ms          = 0;
const char*   last_event_type               = "NONE";

// ============================================================================
// 5. RAINFALL INTERRUPT SERVICE ROUTINE & PROCESSING
// ============================================================================

static volatile uint32_t isr_last_entry_us = 0;

void IRAM_ATTR rainISR() {
  uint32_t now_us = micros();
  if (now_us - isr_last_entry_us < 1000UL) {
    return; // Chặn rung/nhiễu tần số cao (>1 kHz) làm nghẽn CPU và bus I2C
  }
  isr_last_entry_us = now_us;

  // Reject nanosecond EMI/RF glitches where GPIO27 is already HIGH on ISR entry
  if (digitalRead(RAIN_PIN) != LOW) {
    portENTER_CRITICAL_ISR(&rainMux);
    isr_rain_rejected_pulses++;
    portEXIT_CRITICAL_ISR(&rainMux);
    return;
  }
  uint32_t now_ms = millis();
  portENTER_CRITICAL_ISR(&rainMux);
  // Cơ chế dead-time chống dội cơ khí (350 ms) + bắt đầu kiểm tra độ rộng xung LOW thực tế
  if (now_ms - isr_rain_last_tip_ms >= TIP_DEAD_TIME_MS) {
    if (!isr_candidate_pending) {
      isr_candidate_pending  = true;
      isr_candidate_start_us = now_us;
      isr_candidate_start_ms = now_ms;
    }
  } else {
    isr_rain_rejected_pulses++;
  }
  portEXIT_CRITICAL_ISR(&rainMux);
}

void updateRainMetrics(unsigned long now_ms) {
  // 0. Kiểm tra xác nhận độ rộng xung LOW thực tế (loại bỏ hoàn toàn xung nhiễu RF ~8ms sau khi E32 phát LoRa)
  bool cand_active = false;
  uint32_t cand_us = 0;
  uint32_t cand_ms = 0;
  portENTER_CRITICAL(&rainMux);
  cand_active = isr_candidate_pending;
  cand_us     = isr_candidate_start_us;
  cand_ms     = isr_candidate_start_ms;
  portEXIT_CRITICAL(&rainMux);

  if (cand_active) {
    int pin_val = digitalRead(RAIN_PIN);
    // Trong cửa sổ 45ms ngay sau khi phát LoRa E32, yêu cầu xung LOW giữ liên tục >= 4.0ms; bình thường >= 1.8ms
    bool in_lora_rf_window = (cand_ms >= last_lora_tx_ms) && ((cand_ms - last_lora_tx_ms) <= 45UL);
    uint32_t req_hold_us = in_lora_rf_window ? 4000UL : 1800UL;
    uint32_t elapsed_us  = micros() - cand_us;

    if (pin_val != LOW) {
      // Xung kết thúc sớm hơn ngưỡng cơ khí -> nhiễu EMI/RF, loại bỏ!
      portENTER_CRITICAL(&rainMux);
      isr_candidate_pending = false;
      isr_rain_rejected_pulses++;
      portEXIT_CRITICAL(&rainMux);
    } else if (elapsed_us >= req_hold_us) {
      // Xung LOW giữ vững qua ngưỡng -> gầu mưa lật vật lý thật sự!
      portENTER_CRITICAL(&rainMux);
      isr_candidate_pending = false;
      if (cand_ms - isr_rain_last_tip_ms >= TIP_DEAD_TIME_MS) {
        isr_rain_last_tip_ms = cand_ms;
        isr_rain_tip_total++;
        isr_rain_pending_window++;
      } else {
        isr_rain_rejected_pulses++;
      }
      portEXIT_CRITICAL(&rainMux);
    }
  }

  // 1. Thread-safe snapshot from ISR
  uint32_t pending = 0;
  uint32_t total_snap = 0;
  uint32_t rej_snap = 0;
  uint32_t last_tip_snap = 0;

  portENTER_CRITICAL(&rainMux);
  total_snap    = isr_rain_tip_total;
  rej_snap      = isr_rain_rejected_pulses;
  pending       = isr_rain_pending_window;
  last_tip_snap = isr_rain_last_tip_ms;
  isr_rain_pending_window = 0;
  portEXIT_CRITICAL(&rainMux);

  rain_tip_total = total_snap;
  rain_rejected_pulses = rej_snap;

  // 2. Advance 1-minute bins if time has elapsed
  while (now_ms - last_rain_bin_advance_ms >= RAIN_BIN_DURATION_MS) {
    last_rain_bin_advance_ms += RAIN_BIN_DURATION_MS;
    rain_current_bin = (rain_current_bin + 1) % RAIN_NUM_BINS;
    rain_min_bins[rain_current_bin] = 0;
  }

  // 3. Accumulate pending tips in the active 1-minute bin
  if (pending > 0) {
    uint32_t updated = (uint32_t)rain_min_bins[rain_current_bin] + pending;
    rain_min_bins[rain_current_bin] = (updated > 65535U) ? 65535U : (uint16_t)updated;
  }

  // 4. Sum rolling 10-minute window
  uint32_t sum_10m = 0;
  for (uint8_t i = 0; i < RAIN_NUM_BINS; i++) {
    sum_10m += rain_min_bins[i];
  }
  tips_10min = sum_10m;

  // 5. Calculate physical rainfall quantities (phiên làm việc hiện tại)
  rain_total_mm = (float)rain_tip_total * RAIN_MM_PER_TIP;
  rain_10min_mm = (float)tips_10min * RAIN_MM_PER_TIP;
  rain_intensity_10min_mmh = rain_10min_mm * 6.0f; // (rain_10min_mm * 3600s) / 600s = * 6

  if (pending > 0) {
    last_rain_event_ms         = last_tip_snap;
    last_rain_metrics_ready_ms = millis();
    last_sensor_event_ms       = last_tip_snap;
    last_event_type            = "RAIN";
    rain_tx_pending            = true;
  }
}

// ============================================================================
// 6. SOIL SENSOR PROCESSING & FILTERING
// ============================================================================

void readSoil() {
  unsigned long now_ms = millis();
  prev_soil_adc_filtered = soil_adc_filtered;

  // 1. Oversample GPIO35 to suppress immediate ADC noise
  uint32_t sum = 0;
  for (int i = 0; i < SOIL_OVERSAMPLE_COUNT; i++) {
    sum += analogRead(SOIL_PIN);
  }
  soil_adc_raw = (uint16_t)(sum / SOIL_OVERSAMPLE_COUNT);

  // 2. Push into moving average circular buffer
  soil_history[soil_hist_idx] = soil_adc_raw;
  soil_hist_idx = (soil_hist_idx + 1) % SOIL_FILTER_SAMPLES;
  if (soil_hist_idx == 0) {
    soil_hist_filled = true;
  }

  uint8_t count = soil_hist_filled ? SOIL_FILTER_SAMPLES : soil_hist_idx;
  if (count == 0) count = 1;

  uint32_t filt_sum = 0;
  for (uint8_t i = 0; i < count; i++) {
    filt_sum += soil_history[i];
  }
  soil_adc_filtered = (uint16_t)(filt_sum / count);

  // 3. Compute Relative Soil Wetting Index (0.0 - 100.0%) for display & telemetry
  soil_wetting_pct = computeSoilWettingPercent(soil_adc_filtered);

  // 4. Evaluate Target SoilScore directly from filtered ADC with empirical bands & hysteresis
  uint8_t target = evaluateTargetScore(soil_adc_filtered, soil_score);

  // 5. Non-blocking confirmation stability window (SOIL_STATE_CONFIRM_MS = 200 ms)
  if (!soil_score_initialized) {
    soil_score              = target;
    soil_candidate_score    = target;
    soil_candidate_start_ms = now_ms;
    last_tx_soil_adc        = soil_adc_filtered;
    soil_score_initialized  = true;
  } else {
    if (target != soil_score) {
      if (target != soil_candidate_score) {
        soil_candidate_score    = target;
        soil_candidate_start_ms = now_ms;
      } else if (now_ms - soil_candidate_start_ms >= SOIL_STATE_CONFIRM_MS) {
        if (soil_score != soil_candidate_score) {
          soil_score           = soil_candidate_score;
          soil_tx_pending      = true;
          last_sensor_event_ms = now_ms;
          last_event_type      = "SOIL";
        }
      }
    } else {
      soil_candidate_score    = soil_score;
      soil_candidate_start_ms = now_ms;
    }

    // Gửi tức thời khi ADC độ ẩm đất thay đổi đáng kể (>= 65 counts) và đã ổn định bước lọc
    int diff_from_tx   = abs((int)soil_adc_filtered - (int)last_tx_soil_adc);
    int step_variation = abs((int)soil_adc_filtered - (int)prev_soil_adc_filtered);
    if (diff_from_tx >= 65 && step_variation <= 25) {
      soil_tx_pending      = true;
      last_sensor_event_ms = now_ms;
      last_event_type      = "SOIL";
    }
  }
}

// ============================================================================
// 7. ADXL345 SAMPLING & TILT CHANGE CALCULATION
// ============================================================================

bool readADXL345RawSample() {
  if (!adxl_ok) return false;

  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(0x32); // DATAX0 register
  if (Wire.endTransmission() != 0) {
    return false;
  }

  uint8_t bytes = Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)6);
  if (bytes < 6) {
    return false;
  }

  uint8_t x0 = Wire.read();
  uint8_t x1 = Wire.read();
  uint8_t y0 = Wire.read();
  uint8_t y1 = Wire.read();
  uint8_t z0 = Wire.read();
  uint8_t z1 = Wire.read();

  accel_x_raw = (int16_t)((x1 << 8) | x0);
  accel_y_raw = (int16_t)((y1 << 8) | y0);
  accel_z_raw = (int16_t)((z1 << 8) | z0);

  accel_x_g = (float)accel_x_raw * ADXL_LSB_TO_G;
  accel_y_g = (float)accel_y_raw * ADXL_LSB_TO_G;
  accel_z_g = (float)accel_z_raw * ADXL_LSB_TO_G;
  return true;
}

void initADXL345() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000); // 400 kHz Fast I2C

  // Check DEVID
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(0x00);
  uint8_t err = Wire.endTransmission();

  if (err == 0 && Wire.requestFrom((uint8_t)ADXL345_ADDR, (uint8_t)1) == 1) {
    adxl_devid = Wire.read();
    if (adxl_devid == 0xE5) {
      adxl_ok = true;
    } else {
      adxl_ok = false;
      Serial.printf("[ERROR] ADXL345 DEVID MISMATCH: 0x%02X (expected 0xE5)\n", adxl_devid);
    }
  } else {
    adxl_ok = false;
    Serial.println("[ERROR] ADXL345 NOT RESPONDING ON I2C");
  }

  if (!adxl_ok) {
    tilt_change_deg = -1.0f;
    return;
  }

  // BW_RATE (0x2C): 0x0A = 100 Hz ODR
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(0x2C);
  Wire.write(0x0A);
  Wire.endTransmission();

  // DATA_FORMAT (0x31): 0x08 = Full Resolution (3.9 mg/LSB), +/-2g
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(0x31);
  Wire.write(0x08);
  Wire.endTransmission();

  // POWER_CTL (0x2D): 0x08 = Measurement Mode
  Wire.beginTransmission(ADXL345_ADDR);
  Wire.write(0x2D);
  Wire.write(0x08);
  Wire.endTransmission();

  // Stabilization wait
  delay(ADXL_SETTLE_MS);
  for (int i = 0; i < 10; i++) {
    readADXL345RawSample();
    delay(5);
  }

  // Baseline gravity vector calibration: average 250 samples @ 50 Hz = 5.0 seconds
  Serial.printf("[ADXL345] Calibrating baseline gravity vector (%d samples, ~5s)... Keep station still.\n",
                ADXL_BASELINE_SAMPLES);

  double sum_x = 0.0, sum_y = 0.0, sum_z = 0.0;
  int valid_samples = 0;

  for (int i = 0; i < ADXL_BASELINE_SAMPLES; i++) {
    unsigned long t0 = millis();
    if (readADXL345RawSample()) {
      sum_x += accel_x_g;
      sum_y += accel_y_g;
      sum_z += accel_z_g;
      valid_samples++;
    }
    while (millis() - t0 < ADXL_SAMPLE_INTERVAL_MS) {
      yield();
    }
  }

  if (valid_samples > 0) {
    gx0_g = (float)(sum_x / valid_samples);
    gy0_g = (float)(sum_y / valid_samples);
    gz0_g = (float)(sum_z / valid_samples);
    g0_norm = sqrtf(gx0_g * gx0_g + gy0_g * gy0_g + gz0_g * gz0_g);
    if (g0_norm < 0.001f) g0_norm = 1.0f;

    // Seed low-pass filter with baseline vector
    gx_filt = gx0_g;
    gy_filt = gy0_g;
    gz_filt = gz0_g;

    adxl_baseline_ready = true;
    tilt_change_deg = 0.0f;

    Serial.printf("[ADXL345] Baseline calibrated: G0 = [%.4f, %.4f, %.4f] g, |G0| = %.4f g\n",
                  gx0_g, gy0_g, gz0_g, g0_norm);
  } else {
    adxl_ok = false;
    adxl_baseline_ready = false;
    tilt_change_deg = -1.0f;
    Serial.println("[ERROR] ADXL345 baseline calibration FAILED");
  }
}

static uint8_t evaluateTiltScoreHyst(float deg, uint8_t curScore) {
  if (curScore == 0) {
    if (deg >= 10.0f) return 100;
    if (deg >= 5.0f)  return 50;
    return 0;
  } else if (curScore == 50) {
    if (deg >= 10.0f) return 100;
    if (deg < 4.7f)   return 0;   // Hysteresis 0.3 deg around 5.0 deg
    return 50;
  } else {
    if (deg < 4.7f)   return 0;
    if (deg < 9.7f)   return 50;  // Hysteresis 0.3 deg around 10.0 deg
    return 100;
  }
}

static float median3f(float a, float b, float c) {
  if (a > b) { float t = a; a = b; b = t; }
  if (b > c) { float t = b; b = c; c = t; }
  if (a > b) { float t = a; a = b; b = t; }
  return b;
}

static float adxl_hist_x[3] = {0.0f, 0.0f, 0.0f};
static float adxl_hist_y[3] = {0.0f, 0.0f, 0.0f};
static float adxl_hist_z[3] = {0.0f, 0.0f, 1.0f};
static uint8_t adxl_hist_idx = 0;
static bool adxl_hist_init = false;

void sampleADXL345Fast() {
  if (!adxl_ok || !adxl_baseline_ready) return;
  if (!readADXL345RawSample()) return;

  // Reject single-sample I2C glitch or mechanical shock outside plausible 1g gravity norm
  float raw_norm = sqrtf(accel_x_g * accel_x_g + accel_y_g * accel_y_g + accel_z_g * accel_z_g);
  if (raw_norm < 0.65f || raw_norm > 1.35f) {
    return;
  }

  if (!adxl_hist_init) {
    for (int i = 0; i < 3; i++) {
      adxl_hist_x[i] = accel_x_g;
      adxl_hist_y[i] = accel_y_g;
      adxl_hist_z[i] = accel_z_g;
    }
    adxl_hist_init = true;
  } else {
    adxl_hist_x[adxl_hist_idx] = accel_x_g;
    adxl_hist_y[adxl_hist_idx] = accel_y_g;
    adxl_hist_z[adxl_hist_idx] = accel_z_g;
    adxl_hist_idx = (adxl_hist_idx + 1) % 3;
  }

  float med_x = median3f(adxl_hist_x[0], adxl_hist_x[1], adxl_hist_x[2]);
  float med_y = median3f(adxl_hist_y[0], adxl_hist_y[1], adxl_hist_y[2]);
  float med_z = median3f(adxl_hist_z[0], adxl_hist_z[1], adxl_hist_z[2]);

  // 1. Exponential Low-Pass Filter on median-filtered gravity vector
  gx_filt = ADXL_GRAVITY_LPF_ALPHA * gx_filt + (1.0f - ADXL_GRAVITY_LPF_ALPHA) * med_x;
  gy_filt = ADXL_GRAVITY_LPF_ALPHA * gy_filt + (1.0f - ADXL_GRAVITY_LPF_ALPHA) * med_y;
  gz_filt = ADXL_GRAVITY_LPF_ALPHA * gz_filt + (1.0f - ADXL_GRAVITY_LPF_ALPHA) * med_z;

  // 2. Compute tilt change angle between baseline G0 and current G:
  //    theta = acos( dot(G0, G) / (|G0| * |G|) )
  float g_norm = sqrtf(gx_filt * gx_filt + gy_filt * gy_filt + gz_filt * gz_filt);
  if (g_norm > 0.001f && g0_norm > 0.001f) {
    float dot = gx0_g * gx_filt + gy0_g * gy_filt + gz0_g * gz_filt;
    float cos_theta = dot / (g0_norm * g_norm);
    if (cos_theta > 1.0f)  cos_theta = 1.0f;
    if (cos_theta < -1.0f) cos_theta = -1.0f;
    float prev_tilt = tilt_change_deg;
    tilt_change_deg = acosf(cos_theta) * (180.0f / (float)M_PI);

    uint8_t new_t_score = evaluateTiltScoreHyst(tilt_change_deg, tilt_score_state);
    tilt_score_state    = new_t_score;

    unsigned long now_ms = millis();
    float step_delta = fabsf(tilt_change_deg - prev_tilt);
    float diff_from_tx = fabsf(tilt_change_deg - last_tx_tilt_deg);

    if (new_t_score != last_tx_tilt_score || diff_from_tx >= 1.2f) {
      if (!tilt_motion_active) {
        tilt_motion_active   = true;
        tilt_motion_start_ms = now_ms;
      }
      // Gửi ngay khi góc nghiêng đã ổn định bước lọc (step_delta <= 0.20 deg) hoặc sau tối đa 180 ms
      if (step_delta <= 0.20f || (now_ms - tilt_motion_start_ms >= 180UL)) {
        tilt_tx_pending      = true;
        tilt_motion_active   = false;
        last_sensor_event_ms = tilt_motion_start_ms;
        last_event_type      = "TILT";
      }
    } else {
      tilt_motion_active = false;
    }
  }
}

// ============================================================================
// 8. LORA PACKET BUILDER (COMPACT, SAFE <= 58 BYTES)
// ============================================================================

static int safeRoundInt(float val, float scale) {
  if (!isfinite(val)) return -1;
  return (int)lroundf(val * scale);
}

void buildLoRaPacket(char* buf, size_t buf_size) {
  // Format: N1,T=%lu,R=%ld,I=%ld,A=%u,V=%d,Q=%d,G=%d,C=%d\n
  unsigned long t_val = (unsigned long)rain_tip_total;
  long r_val = (long)safeRoundInt(rain_total_mm, 100.0f);
  long i_val = (long)safeRoundInt(rain_intensity_10min_mmh, 10.0f);
  uint16_t a_val = soil_adc_filtered;

  // V = Relative Wetting Index * 10 (e.g. 64.5% -> 645)
  int v_val = safeRoundInt(soil_wetting_pct, 10.0f);
  // Q = SoilScore (0, 33, 66, 100)
  int q_val = (int)soil_score;
  int g_val = (adxl_ok && adxl_baseline_ready && isfinite(tilt_change_deg)) ?
              safeRoundInt(tilt_change_deg, 10.0f) : -1;
  // C = 1 (new empirical calibration active)
  int c_val = 1;

  snprintf(buf, buf_size,
           "N1,T=%lu,R=%ld,I=%ld,A=%u,V=%d,Q=%d,G=%d,C=%d\n",
           t_val, r_val, i_val, a_val, v_val, q_val, g_val, c_val);
}

void sendLoRa() {
  buildLoRaPacket(lora_tx_packet, sizeof(lora_tx_packet));
  last_lora_tx_ms   = millis();
  last_tx_soil_adc  = soil_adc_filtered;
  last_tx_tilt_deg  = tilt_change_deg;
  last_tx_tilt_score = tilt_score_state;
  Serial2.print(lora_tx_packet);
  lora_packet_count++;
}

// ============================================================================
// 9. SERIAL DEBUGGING & DIAGNOSTICS
// ============================================================================

// Prototype/demo thresholds only.
// Field deployment requires site-specific calibration.
void printSerialDebug() {
  Serial.println("========================================");
  Serial.println("[N01] UPSTREAM / SLOPE MONITORING NODE");
  Serial.println("========================================");

  // [RAIN DEMO] Demo subscores calculated directly from intensity (mm/h) and accumulated rain (mm)
  uint8_t intScore = (rain_intensity_10min_mmh < 15.0f) ? 0 : ((rain_intensity_10min_mmh < 26.0f) ? 50 : 100);
  uint8_t rain24Score = (rain_total_mm < 5.0f) ? 0 : ((rain_total_mm < 8.0f) ? 50 : 100);
  float rainScore = 0.40f * (float)intScore + 0.60f * (float)rain24Score;
  uint8_t soilScore = (soil_adc_filtered >= 1500) ? 0 : ((soil_adc_filtered >= 800) ? 50 : 100);
  float deltaTilt = (adxl_ok && adxl_baseline_ready && isfinite(tilt_change_deg)) ? tilt_change_deg : 0.0f;
  uint8_t tiltScore = (deltaTilt < 5.0f) ? 0 : ((deltaTilt < 10.0f) ? 50 : 100);

  Serial.println("[RAIN DEMO]");
  Serial.printf("Intensity Window Tips = %lu\n", (unsigned long)tips_10min);
  Serial.printf("Intensity Score = %u\n", (unsigned)intScore);
  Serial.printf("Rain24 Tips Equivalent = %lu\n", (unsigned long)rain_tip_total);
  Serial.printf("Rain24 mm = %.2f\n", rain_total_mm);
  Serial.printf("Rain24 Score = %u\n", (unsigned)rain24Score);
  Serial.printf("RainScore = %.1f\n", rainScore);
  Serial.printf("Soil ADC = %u\n", soil_adc_filtered);
  Serial.printf("SoilScore = %u\n", (unsigned)soilScore);
  Serial.printf("Tilt = %.1f deg\n", deltaTilt);
  Serial.printf("TiltScore = %u\n\n", (unsigned)tiltScore);

  // Rainfall (Phiên hiện tại)
  Serial.println("RAIN:");
  Serial.printf("Tips = %lu\n", (unsigned long)rain_tip_total);
  Serial.printf("Accumulated = %.3f mm\n", rain_total_mm);
  Serial.printf("Intensity = %.1f mm/h\n", rain_intensity_10min_mmh);

  // Soil (Relative Soil Wetting Architecture)
  Serial.printf("Soil ADC raw      : %u\n", soil_adc_raw);
  Serial.printf("Soil ADC filtered : %u\n", soil_adc_filtered);
  Serial.printf("Wetting index     : %.1f %%\n", soil_wetting_pct);
  Serial.printf("Soil state        : %s\n", getSoilStateStr(soil_score));
  Serial.printf("Soil score        : %u\n", (unsigned)soil_score);

  // Tilt
  if (adxl_ok && adxl_baseline_ready) {
    Serial.printf("Tilt change: %.1f deg (X=%.3fg, Y=%.3fg, Z=%.3fg)\n",
                  tilt_change_deg, accel_x_g, accel_y_g, accel_z_g);
  } else {
    Serial.println("Tilt change: INVALID");
  }

  // LoRa Telemetry
  size_t pkt_len = strlen(lora_tx_packet);
  Serial.printf("LoRa: TX OK (#%lu, %u B)\n", (unsigned long)lora_packet_count, (unsigned)pkt_len);
  Serial.printf("Packet: %s", lora_tx_packet); // includes \n
  Serial.println("----------------------------------------");
}

// ============================================================================
// 10. SETUP & MAIN LOOP
// ============================================================================

void setup() {
  Serial.begin(115200);
  delay(100);

#if SOIL_CALIBRATION_MODE
  // CSV header for laboratory calibration mode
  Serial.println("millis,soil_adc_raw,soil_adc_filtered");
#else
  Serial.println("\n\n========================================");
  Serial.println("=== N01 BOOT ===");
  Serial.println("========================================");
  Serial.println("RAIN SESSION RESET");
  Serial.println("Tips = 0");
  Serial.println("Accumulated = 0.000 mm");
  Serial.printf("RAIN_MM_PER_TIP: %.5f mm/tip\n", RAIN_MM_PER_TIP);
  Serial.println("========================================");
#endif

  // 1. Khởi tạo cảm biến mưa Hall A3144 trên GPIO27 với pull-up nội
  pinMode(RAIN_PIN, INPUT_PULLUP);
  delay(10); // Cho điện áp kéo lên 3.3V ổn định, loại bỏ hoàn toàn xung giả khi boot
  attachInterrupt(digitalPinToInterrupt(RAIN_PIN), rainISR, RAIN_INT_EDGE);

  // Khởi tạo toàn bộ biến đếm mưa phiên làm việc trong RAM (hoàn toàn không dùng Flash/NVS)
  portENTER_CRITICAL(&rainMux);
  isr_rain_tip_total       = 0;
  isr_rain_last_tip_ms     = millis(); // Kích hoạt ngay dead-time 350ms từ thời điểm boot
  isr_rain_pending_window  = 0;
  isr_rain_rejected_pulses = 0;
  isr_candidate_pending    = false;
  isr_candidate_start_us   = 0;
  isr_candidate_start_ms   = 0;
  portEXIT_CRITICAL(&rainMux);

  rain_tip_total           = 0;
  rain_rejected_pulses     = 0;
  rain_total_mm            = 0.0f;
  tips_10min               = 0;
  rain_10min_mm            = 0.0f;
  rain_intensity_10min_mmh = 0.0f;
  rain_current_bin         = 0;
  for (uint8_t i = 0; i < RAIN_NUM_BINS; i++) {
    rain_min_bins[i] = 0;
  }
#if !SOIL_CALIBRATION_MODE
  Serial.println("[RAIN] Volatile session counter initialized (RAM only). Tips start at 0.");
#endif

  // 2. Initialize Soil Sensor on GPIO35 (ADC input)
  pinMode(SOIL_PIN, INPUT);

  // 3. Initialize LoRa E32 Serial2 (115200 8N1, RX=16, TX=17)
  Serial2.begin(115200, SERIAL_8N1, LORA_RX, LORA_TX);

  // 4. Initialize ADXL345
#if !SOIL_CALIBRATION_MODE
  initADXL345();
#endif

  // 5. Initial sensor reads & timer synchronization
  unsigned long now = millis();
  last_rain_bin_advance_ms = now;
  last_adxl_sample_ms      = now;
  last_soil_sample_ms      = now;
  last_lora_tx_ms          = now;
  last_serial_debug_ms     = now;

  readSoil();
  updateRainMetrics(now);
  sampleADXL345Fast();
  rain_tx_pending = false;
  tilt_tx_pending = false;
  soil_tx_pending = false;
  sendLoRa();

#if !SOIL_CALIBRATION_MODE
  Serial.println("[SETUP] Node N01 initialization complete. Running non-blocking scheduler.");
#endif
}

void loop() {
  unsigned long now = millis();

#if SOIL_CALIBRATION_MODE
  // In laboratory calibration mode, focus on high-fidelity ADC output
  if (now - last_soil_sample_ms >= 100UL) {
    last_soil_sample_ms = now;
    readSoil();
    Serial.printf("%lu,%u,%u\n", now, soil_adc_raw, soil_adc_filtered);
  }
  return;
#endif

  // 1. Update Rain Metrics first (fast non-blocking LOW pulse width verification)
  updateRainMetrics(now);

  // 2. FAST LOOP: ADXL345 50 Hz sampling (every 20 ms)
  if (now - last_adxl_sample_ms >= ADXL_SAMPLE_INTERVAL_MS) {
    last_adxl_sample_ms += ADXL_SAMPLE_INTERVAL_MS;
    if (now - last_adxl_sample_ms >= ADXL_SAMPLE_INTERVAL_MS) {
      last_adxl_sample_ms = now; // Prevent catch-up loop overrun
    }
    sampleADXL345Fast();
  }

  // 3. PERIODIC LOOP: Read Soil Moisture every 100 ms (4 samples = 400 ms filter window)
  if (now - last_soil_sample_ms >= 100UL) {
    last_soil_sample_ms = now;
    readSoil();
  }

  // 4. TELEMETRY LOOP: Event-driven TX for RAIN / TILT / SOIL (min 150ms spacing) or periodic 950 ms
  bool any_event_pending = (rain_tx_pending || tilt_tx_pending || soil_tx_pending);
  if ((any_event_pending && (now - last_lora_tx_ms >= 150UL)) || (now - last_lora_tx_ms >= 950UL)) {
    bool was_rain_event = rain_tx_pending;
    bool was_tilt_event = tilt_tx_pending;
    bool was_soil_event = soil_tx_pending;
    rain_tx_pending = false;
    tilt_tx_pending = false;
    soil_tx_pending = false;
    unsigned long txStartMs = millis();
    sendLoRa();
    unsigned long txEndMs = millis();
    if (was_rain_event || was_tilt_event || was_soil_event) {
      const char* trig = was_rain_event ? "RAIN" : (was_tilt_event ? "TILT" : "SOIL");
      unsigned long evMs = was_rain_event ? last_rain_event_ms : last_sensor_event_ms;
      Serial.printf("[LAT][N01] sensor=%s tip=%lu adc=%u tilt=%.1f eventMs=%lu txStartMs=%lu txEndMs=%lu nodeLatMs=%lu rejected=%lu\n",
                    trig,
                    (unsigned long)rain_tip_total,
                    (unsigned)soil_adc_filtered,
                    tilt_change_deg,
                    evMs,
                    txStartMs,
                    txEndMs,
                    (txStartMs >= evMs) ? (txStartMs - evMs) : 0UL,
                    (unsigned long)rain_rejected_pulses);
    }
  }

  // 5. DIAGNOSTICS LOOP: Print USB Serial debug every 1000 ms
  if (now - last_serial_debug_ms >= 1000UL) {
    last_serial_debug_ms = now;
    printSerialDebug();
  }
}
