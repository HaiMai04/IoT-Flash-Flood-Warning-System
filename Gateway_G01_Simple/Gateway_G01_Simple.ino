#include <Arduino.h>
#include <HardwareSerial.h>
#include <Preferences.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gateway_config.h"

// ============================================================================
// GATEWAY G01 (RISK ENGINE V2) — TRẠM TRUNG TÂM LORA, CẢNH BÁO TẠI CHỖ & 4G FIREBASE
// Đồ án: "Thiết kế hệ thống giám sát và cảnh báo lũ quét dựa trên nền tảng IoT và WSN"
//
// Luồng thực thi chính trong loop():
//   readLoRa() -> checkHourRoll() -> updateNodeStatus() -> calculateRisk()
//   -> updateLedAndBuzzer() -> serviceModem() -> uploadLiveData() -> printDebug()
// ============================================================================

// --- Sơ đồ chân phần cứng cố định trên Gateway G01 ---
#define E32_RX_PIN          16   // ESP32 RX2 <- E32 TXD (M0=GND, M1=GND)
#define E32_TX_PIN          17   // ESP32 TX2 -> E32 RXD
#define E32_BAUD            115200

#define MODEM_RX_PIN        26   // ESP32 RX1 <- A7680C TXD (3.3V logic, chung GND)
#define MODEM_TX_PIN        27   // ESP32 TX1 -> A7680C RXD

#define LED_GREEN_PIN       18   // Mức AN TOÀN
#define LED_YELLOW_PIN      19   // Mức CẢNH BÁO
#define LED_RED_PIN         32   // Mức NGUY HIỂM
#define BUZZER_PIN          33   // Còi báo động chủ động (active-HIGH, dùng millis)

// --- Hằng số đo mưa & Cửa sổ 24 giờ cuốn chiếu (Rolling 24h Buffer) ---
#define RAIN_MM_PER_TIP             0.63168f  // mm/lần lật gầu (V=6mL, A=9498.5mm2)
constexpr unsigned long RAIN24_HOUR_MS             = 3600000UL; // 1 giờ = 3.600.000 ms
constexpr unsigned long RAIN24_NVS_SAVE_INTERVAL_MS = 60000UL;   // Lưu NVS tối đa 1 lần/phút khi có xung mưa mới
constexpr uint32_t      RAIN24_NVS_MAGIC           = 0xA7680C24;

// Chiều cao tham chiếu lòng suối / kênh mô hình của trạm N02
constexpr int           BOTTOM_REFERENCE_MM        = 400;

// --- Chu kỳ thời gian hệ thống ---
constexpr unsigned long NODE_TIMEOUT_MS             = 12000UL; // 12s để tránh đánh dấu STALE giả khi va chạm gói LoRa ngắn
constexpr unsigned long DEBUG_INTERVAL_MS           = 2000UL;
constexpr unsigned long FIREBASE_UPLOAD_INTERVAL_MS = 10000UL; // 10s heartbeat (nhỏ hơn ngưỡng 15s của Dashboard)
constexpr unsigned long FIREBASE_REAUTH_MS          = 3000000UL; // Đăng nhập lại sau 50 phút (trước hạn 60 phút của JWT)
constexpr unsigned long MODEM_RETRY_MS              = 10000UL;
constexpr unsigned long NET_POLL_INTERVAL_MS        = 2000UL;

// Chu kỳ còi báo động không chặn (millis) cho mức NGUY HIỂM (DANGER)
constexpr unsigned long BUZZER_DANGER_ON_MS          = 300UL;   // Kêu 300 ms
constexpr unsigned long BUZZER_DANGER_OFF_MS         = 1200UL;  // Tắt 1200 ms
constexpr unsigned long BUZZER_DANGER_PERIOD_MS      = BUZZER_DANGER_ON_MS + BUZZER_DANGER_OFF_MS; // 1500 ms

// ============================================================================
// 1. TRẠNG THÁI HỆ THỐNG TỐI GIẢN
// ============================================================================

enum NodeStatus {
  NODE_NEVER,
  NODE_ONLINE,
  NODE_STALE
};

enum WarningLevel {
  LEVEL_INVALID,   // Chưa đủ dữ liệu hợp lệ (không phải mức cảnh báo thứ tư)
  LEVEL_SAFE,      // Risk < 40
  LEVEL_WARNING,   // 40 <= Risk < 70
  LEVEL_DANGER     // Risk >= 70
};

enum ModemState {
  MODEM_INIT,
  MODEM_WAIT_NETWORK,
  MODEM_ONLINE,
  MODEM_FIREBASE_READY,
  MODEM_RETRY
};

struct NodeN01State {
  NodeStatus    status                   = NODE_NEVER;
  unsigned long lastRxMs                 = 0;
  uint32_t      packetCount              = 0;
  uint32_t      rainTips                 = 0;     // Số lần lật gầu phiên hiện tại (tương thích ngược)
  uint32_t      rainTipsSession          = 0;     // Số lần lật gầu phiên hiện tại
  float         rainAccumulatedMm        = 0.0f;  // Lượng mưa phiên hiện tại (mm)
  float         rainAccumulatedSessionMm = 0.0f;  // Lượng mưa phiên hiện tại (mm)
  float         rainIntensityMmh         = 0.0f;  // Cường độ mưa tức thời (mm/h)
  float         rain24hMm                = 0.0f;  // Lượng mưa tích lũy cuốn chiếu 24h (mm)
  uint16_t      soilAdc                  = 0;
  bool          soilWetnessValid         = false;
  float         soilWetnessPct           = 0.0f;
  int           soilScore                = -1;
  bool          tiltValid                = false;
  float         tiltDeg                  = 0.0f;
};

struct NodeN02State {
  NodeStatus    status          = NODE_NEVER;
  unsigned long lastRxMs        = 0;
  uint32_t      packetCount     = 0;
  bool          sensorValid     = false;
  int           distanceMm      = -1;
  int           waterLevelMm    = -1;
};

struct RiskResult {
  bool         valid          = false;
  int          intensityScore = -1;      // Điểm cường độ mưa (0, 33, 66, 100)
  int          rain24Score    = -1;      // Điểm mưa 24h tích lũy (0, 33, 66, 100)
  float        rainScore      = -1.0f;   // 0.40 * intensity + 0.60 * rain24h
  int          soilScore      = -1;      // Điểm ẩm đất (0, 33, 66, 100)
  int          tiltScore      = -1;      // Điểm góc nghiêng (0, 33, 66, 100)
  int          waterScore     = -1;      // Điểm mực nước quy đổi trực tiếp (0, 33, 66, 100)
  float        rainContrib    = 0.0f;    // 0.45 * rainScore
  float        soilContrib    = 0.0f;    // 0.25 * soilScore
  float        tiltContrib    = 0.0f;    // 0.15 * tiltScore
  float        waterContrib   = 0.0f;    // 0.15 * waterScore
  float        risk           = 0.0f;    // 0.45*Rain + 0.25*Soil + 0.15*Tilt + 0.15*Water
  WarningLevel level          = LEVEL_INVALID;
};

static NodeN01State n1;
static NodeN02State n2;
static RiskResult   risk;
static WarningLevel lastReportedLevel = LEVEL_INVALID;
static bool         levelChangedFlag  = false;
static bool         liveDirty         = false;
static uint32_t     loraMalformedCount = 0;

// Bộ đệm nhận từng dòng ASCII từ E32 UART2
static char   loraLineBuf[128];
static size_t loraLineLen = 0;

// Biến đo độ trễ (Latency Instrumentation & Snapshot Versioning)
static unsigned long lastN1RxMs            = 0;
static unsigned long lastN1ParseDoneMs     = 0;
static uint32_t      lastN1RxTips          = 0;
static unsigned long lastRainTipChangeMs   = 0;
static unsigned long lastSensorActivityMs  = 0;
static unsigned long lastSensorEventRxMs   = 0;
static const char*   lastTriggerSensor     = "NONE";
static uint32_t      sensorStateVersion    = 0;
static uint32_t      lastUploadedVersion   = 0;
static bool          inModemUpload         = false;

// Lưu vết giá trị đã thực sự gửi thành công lên Firebase (cập nhật từ UploadSnapshot)
static bool          hasFullLiveUploaded   = false;
static unsigned long lastFullLiveMs        = 0;
static NodeStatus    lastSentN1Status      = NODE_NEVER;
static NodeStatus    lastSentN2Status      = NODE_NEVER;
static uint32_t      lastSentTips          = 0xFFFFFFFFUL;
static float         lastSentIntMmh        = -999.0f;
static uint16_t      lastSentSoilAdc       = 0xFFFFU;
static int           lastSentSoilScore     = -99;
static float         lastSentTiltDeg       = -999.0f;
static int           lastSentTiltScore     = -99;
static int           lastSentWaterMm       = -9999;
static int           lastSentDistMm        = -9999;
static int           lastSentWaterScore    = -99;
static float         lastSentRiskVal       = -999.0f;
static WarningLevel  lastSentLevel         = LEVEL_INVALID;

// Quản lý mốc đếm mưa phiên làm việc (Session Rain Reset): luôn bắt đầu từ 0 khi Gateway khởi động
static uint32_t n1RainTipsBaseline  = 0;
static float    n1RainAccBaselineMm = 0.0f;
static bool     n1RainBaselineInit  = false;

// --- Bộ nhớ lưu trữ lượng mưa 24 giờ cuốn chiếu (24 Hourly Buckets) ---
static Preferences   rain24Prefs;
static float         hourlyRain[24]       = {0.0f};
static uint8_t       currentHourIndex     = 0;
static unsigned long lastHourAdvanceMs    = 0;
static unsigned long lastRain24NvsSaveMs  = 0;
static bool          rain24Dirty          = false;
static uint32_t      prevRawRainTips      = 0;
static bool          prevRawRainTipsInit  = false;
static float         rain24hTotalMm       = 0.0f;

// Trạng thái kết nối 4G & Firebase
static ModemState    modemState        = MODEM_INIT;
static unsigned long modemTimerMs      = 0;
static unsigned long lastNetPollMs     = 0;
static unsigned long lastUploadMs      = 0;
static unsigned long tokenObtainedMs   = 0;
static unsigned long lastDebugMs       = 0;
static bool          configWarnPrinted = false;

static bool uartOk        = false;
static bool simReady      = false;
static bool netRegistered = false;
static int  modemRssi     = -1;
static char modemIp[24]   = "0.0.0.0";
static char firebaseStat[28] = "--";
static char modemErr[48]     = "";

// Ảnh chụp bất biến (Immutable Snapshot) tại thời điểm bắt đầu đóng gói JSON để tránh Race Condition khi có gói LoRa mới đến trong lúc 4G đang gửi
struct UploadSnapshot {
  uint32_t      version;
  NodeStatus    n1Status;
  unsigned long n1LastRxMs;
  uint32_t      tips;
  float         rainAccMm;
  float         intMmh;
  uint16_t      soilAdc;
  bool          soilWetValid;
  float         soilWetPct;
  int           soilScore;
  bool          tiltValid;
  float         tiltDeg;
  int           tiltScore;
  NodeStatus    n2Status;
  unsigned long n2LastRxMs;
  bool          n2Valid;
  int           distMm;
  int           waterMm;
  int           waterScore;
  bool          riskValid;
  int           intScore;
  int           rain24Score;
  float         rainScore;
  float         rainContrib;
  float         soilContrib;
  float         tiltContrib;
  float         waterContrib;
  float         riskVal;
  WarningLevel  level;
};

// Bộ đệm tĩnh cho JWT và phản hồi HTTPS (tránh cấp phát động gây phân mảnh heap)
static char firebaseIdToken[1400] = "";
static char modemRxBuf[2048]      = "";
static char jsonPayloadBuf[1536]  = "";

// --- Hàm hỗ trợ quản lý bộ đệm mưa cuốn chiếu 24h ---
static float calculateRain24hTotal() {
  float sum = 0.0f;
  for (int i = 0; i < 24; i++) {
    sum += hourlyRain[i];
  }
  return sum;
}

static void saveRain24ToNvs() {
  // Không lưu giá trị cũ vào NVS để mỗi lần khởi động luôn reset về 0 phục vụ demo
  rain24Dirty = false;
}

static void loadRain24FromNvs() {
  // Xóa sạch NVS cũ nếu có để không bị kẹt 156mm từ các lần test trước
  if (rain24Prefs.begin("g01_rain24", false)) {
    rain24Prefs.clear();
    rain24Prefs.end();
  }
  memset(hourlyRain, 0, sizeof(hourlyRain));
  currentHourIndex = 0;
  rain24hTotalMm = 0.0f;
  prevRawRainTips = 0;
  prevRawRainTipsInit = false;
  n1RainTipsBaseline = 0;
  n1RainAccBaselineMm = 0.0f;
  n1RainBaselineInit = false;
  rain24Dirty = false;
  Serial.println("[RAIN] All rain memory & NVS cleared to 0.00 mm. Fresh demo session initialized.");
}

static void checkHourRoll(unsigned long now) {
  if (lastHourAdvanceMs == 0) {
    lastHourAdvanceMs = now;
    return;
  }
  if (now - lastHourAdvanceMs >= RAIN24_HOUR_MS) {
    unsigned long hoursPassed = (now - lastHourAdvanceMs) / RAIN24_HOUR_MS;
    lastHourAdvanceMs += hoursPassed * RAIN24_HOUR_MS;
    if (hoursPassed >= 24) {
      memset(hourlyRain, 0, sizeof(hourlyRain));
      currentHourIndex = 0;
    } else {
      for (unsigned long h = 0; h < hoursPassed; h++) {
        currentHourIndex = (currentHourIndex + 1) % 24;
        hourlyRain[currentHourIndex] = 0.0f;
      }
    }
    rain24hTotalMm = calculateRain24hTotal();
    saveRain24ToNvs();
    Serial.printf("[RAIN24] Advanced %lu hour(s) -> New currentHourIndex=%u | Rain24h=%.2f mm\n",
                  hoursPassed, currentHourIndex, rain24hTotalMm);
  }
}

static void recordN01RainTips(uint32_t rawTips) {
  if (!prevRawRainTipsInit) {
    prevRawRainTips = rawTips;
    prevRawRainTipsInit = true;
    return;
  }

  if (rawTips > prevRawRainTips) {
    uint32_t delta = rawTips - prevRawRainTips;
    prevRawRainTips = rawTips;
    float deltaMm = (float)delta * RAIN_MM_PER_TIP;
    hourlyRain[currentHourIndex] += deltaMm;
    rain24hTotalMm = calculateRain24hTotal();
    rain24Dirty = true;
  } else if (rawTips < prevRawRainTips) {
    // Trạm N01 khởi động lại: đồng bộ lại mốc đếm xung thô mà KHÔNG làm mất lượng mưa 24h tích lũy
    Serial.printf("[RAIN24] Node N01 reboot detected (%lu -> %lu). Re-syncing raw tips without losing 24h rain (Rain24h=%.2f mm).\n",
                  (unsigned long)prevRawRainTips, (unsigned long)rawTips, rain24hTotalMm);
    prevRawRainTips = rawTips;
  }
}

// Khai báo trước để vòng chờ modem vẫn phục vụ thời gian thực cho LoRa và cảnh báo tại chỗ
void readLoRa();
void updateNodeStatus(unsigned long now);
void calculateRisk();
void updateLedAndBuzzer(unsigned long now);

static void serviceRealtimeTasks() {
  readLoRa();
  unsigned long now = millis();
  updateNodeStatus(now);
  calculateRisk();
  updateLedAndBuzzer(now);
}

// ============================================================================
// 2. NHẬN DỮ LIỆU LORA E32 & PARSE GÓI TIN N01 / N02
// ============================================================================

static bool parseN01Packet(const char* line, unsigned long now) {
  // Định dạng gốc từ Do_an_Tot_Nghiep.ino:
  // N1,T=<tips>,R=<rain_x100>,I=<intensity_x10>,A=<soil_adc>,V=<vwc_x10>,Q=<si_x1000>,G=<tilt_x10>,C=<cal>
  unsigned long tips = 0;
  long rainX100 = 0;
  long intensityX10 = 0;
  unsigned int adc = 0;
  int vwcUnused = -1;
  int siUnused  = -1;
  int tiltX10   = -1;
  int calUnused = 0;
  char extra    = '\0';

  int matched = sscanf(line,
                       "N1,T=%lu,R=%ld,I=%ld,A=%u,V=%d,Q=%d,G=%d,C=%d%c",
                       &tips, &rainX100, &intensityX10, &adc,
                       &vwcUnused, &siUnused, &tiltX10, &calUnused, &extra);
  // V và Q chỉ đọc để tương thích gói tin N01 hiện có; Soil Wetness V1 tính trực tiếp từ ADC tại Gateway.
  (void)vwcUnused;
  (void)siUnused;
  (void)calUnused;

  if (matched != 8 || rainX100 < 0 || intensityX10 < 0 || adc > 4095U) {
    return false;
  }

  uint32_t rawTips  = (uint32_t)tips;
  float    rawAccMm = (float)rainX100 / 100.0f;

  if (!n1RainBaselineInit || rawTips < n1RainTipsBaseline) {
    n1RainTipsBaseline  = rawTips;
    n1RainAccBaselineMm = rawAccMm;
    n1RainBaselineInit  = true;
    Serial.printf("[G01] Rain session zero-point set: RawTips=%lu (%.2f mm) -> Session starts at 0 tips (0.00 mm)\n",
                  (unsigned long)rawTips, rawAccMm);
  }

  uint32_t sessionTips = (rawTips >= n1RainTipsBaseline) ? (rawTips - n1RainTipsBaseline) : 0;
  float sessionAccMm   = (rawAccMm >= n1RainAccBaselineMm) ? (rawAccMm - n1RainAccBaselineMm) : 0.0f;

  // Ghi nhận xung vào bộ đệm cuốn chiếu 24h (độc lập với chu kỳ reset phiên làm việc)
  recordN01RainTips(rawTips);

  bool     wasOnline     = (n1.status == NODE_ONLINE);
  uint32_t prevTips      = n1.rainTipsSession;
  float    prevIntensity = n1.rainIntensityMmh;
  uint16_t prevAdc       = n1.soilAdc;
  int      prevSoilScore = n1.soilScore;
  bool     prevTiltValid = n1.tiltValid;
  float    prevTiltDeg   = n1.tiltDeg;

  n1.status                   = NODE_ONLINE;
  n1.lastRxMs                 = now;
  n1.packetCount++;
  n1.rainTips                 = sessionTips;
  n1.rainTipsSession          = sessionTips;
  n1.rainAccumulatedMm        = sessionAccMm;
  n1.rainAccumulatedSessionMm = sessionAccMm;
  n1.rainIntensityMmh         = (float)intensityX10 / 10.0f;
  n1.rain24hMm                = rain24hTotalMm;
  n1.soilAdc                  = (uint16_t)adc;

  // Sử dụng trực tiếp SoilScore từ N01 (Q) nếu là 0, 50, 100 hoặc tính trực tiếp từ ADC lọc
  if (siUnused == 0 || siUnused == 50 || siUnused == 100) {
    n1.soilScore = siUnused;
  } else if (adc > 0 && adc <= 4095) {
    if (adc >= 1500)      n1.soilScore = 0;
    else if (adc >= 800)  n1.soilScore = 50;
    else                  n1.soilScore = 100;
  } else {
    n1.soilScore = -1;
  }

  // Độ ẩm đất / chỉ số ướt hóa tương đối (%) từ N01 (V = wetting * 10) hoặc hiệu chuẩn ADC
  if (vwcUnused >= 0) {
    n1.soilWetnessPct   = (float)vwcUnused / 10.0f;
    n1.soilWetnessValid = true;
  } else if (SOIL_CAL_VALID && (SOIL_ADC_DRY_REF != SOIL_ADC_WET_REF)) {
    float pct = 100.0f * (float)(SOIL_ADC_DRY_REF - (int)adc) /
                (float)(SOIL_ADC_DRY_REF - SOIL_ADC_WET_REF);
    if (pct < 0.0f)   pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    n1.soilWetnessPct   = pct;
    n1.soilWetnessValid = true;
  } else {
    n1.soilWetnessPct   = 0.0f;
    n1.soilWetnessValid = false;
  }

  if (tiltX10 >= 0) {
    n1.tiltDeg   = (float)tiltX10 / 10.0f;
    n1.tiltValid = true;
  } else {
    n1.tiltDeg   = 0.0f;
    n1.tiltValid = false;
  }

  if (n1.rainTipsSession != prevTips) {
    lastRainTipChangeMs = now;
  }

  static uint16_t lastTrigSoilAdc = 0xFFFFU;
  static float    lastTrigTiltDeg = -999.0f;

  bool rainChanged = (n1.rainTipsSession != prevTips || fabsf(n1.rainIntensityMmh - prevIntensity) >= 0.2f);
  bool soilChanged = (n1.soilScore != prevSoilScore ||
                      abs((int)n1.soilAdc - (int)prevAdc) >= 55 ||
                      (lastTrigSoilAdc != 0xFFFFU && abs((int)n1.soilAdc - (int)lastTrigSoilAdc) >= 55));
  int prevTScore   = prevTiltValid ? ((prevTiltDeg < 5.0f) ? 0 : ((prevTiltDeg < 10.0f) ? 50 : 100)) : -1;
  int curTScore    = n1.tiltValid  ? ((n1.tiltDeg  < 5.0f) ? 0 : ((n1.tiltDeg  < 10.0f) ? 50 : 100)) : -1;
  bool tiltChanged = (n1.tiltValid != prevTiltValid ||
                      curTScore != prevTScore ||
                      (n1.tiltValid && (fabsf(n1.tiltDeg - prevTiltDeg) >= 1.0f ||
                                        (lastTrigTiltDeg > -900.0f && fabsf(n1.tiltDeg - lastTrigTiltDeg) >= 1.0f))));

  if (!wasOnline || rainChanged || soilChanged || tiltChanged) {
    lastTrigSoilAdc      = n1.soilAdc;
    lastTrigTiltDeg      = n1.tiltValid ? n1.tiltDeg : -999.0f;
    sensorStateVersion++;
    liveDirty            = true;
    lastSensorActivityMs = now;
    lastSensorEventRxMs  = now;
    lastTriggerSensor    = rainChanged ? "RAIN" : (tiltChanged ? "TILT" : (soilChanged ? "SOIL" : "N1_STATUS"));
    Serial.printf("[GATEWAY SENSOR EVENT] Sensor=%s | StateVer=%lu | UploadedVer=%lu | ModemBusy=%s | Tips=%lu | ADC=%u | Tilt=%.1f\n",
                  lastTriggerSensor,
                  (unsigned long)sensorStateVersion,
                  (unsigned long)lastUploadedVersion,
                  inModemUpload ? "YES" : "NO",
                  (unsigned long)n1.rainTipsSession,
                  (unsigned)n1.soilAdc,
                  n1.tiltDeg);
  }
  return true;
}

static bool parseN02Packet(const char* line, unsigned long now) {
  // Định dạng chuẩn từ Node_N02: N2,D=<distance_mm>,H=<water_level_mm>,V=<valid>
  int distMm = -1;
  int levelMm = -1;
  int validFlag = 0;
  char extra = '\0';

  int matched = sscanf(line, "N2,D=%d,H=%d,V=%d%c", &distMm, &levelMm, &validFlag, &extra);
  if (matched < 3) {
    // Tương thích ngược nếu gặp gói tin có trường R: N2,D=%d,H=%d,R=%*d,V=%d
    int dummyRate = 0;
    matched = sscanf(line, "N2,D=%d,H=%d,R=%d,V=%d%c", &distMm, &levelMm, &dummyRate, &validFlag, &extra);
    if (matched < 4) {
      return false;
    }
  }

  if (validFlag != 0 && validFlag != 1) {
    return false;
  }
  if (validFlag == 1 && (distMm <= 0 || levelMm < 0)) {
    return false;
  }

  bool wasOnline   = (n2.status == NODE_ONLINE);
  bool prevValid   = n2.sensorValid;
  int  prevDistMm  = n2.distanceMm;
  int  prevWaterMm = n2.waterLevelMm;
  (void)prevDistMm;

  n2.status       = NODE_ONLINE;
  n2.lastRxMs     = now;
  n2.packetCount++;
  n2.sensorValid  = (validFlag == 1);
  n2.distanceMm   = (validFlag == 1) ? distMm : -1;
  n2.waterLevelMm = (validFlag == 1) ? levelMm : -1;

  static int lastTrigWaterMm = -9999;
  int prevWScore = (prevValid && prevWaterMm >= 0) ? ((prevWaterMm < 50) ? 0 : ((prevWaterMm < 100) ? 50 : 100)) : -1;
  int curWScore  = (n2.sensorValid && n2.waterLevelMm >= 0) ? ((n2.waterLevelMm < 50) ? 0 : ((n2.waterLevelMm < 100) ? 50 : 100)) : -1;

  bool waterChanged = (!wasOnline ||
                       n2.sensorValid != prevValid ||
                       curWScore != prevWScore ||
                       abs(n2.waterLevelMm - prevWaterMm) >= 8 ||
                       (lastTrigWaterMm > -9000 && abs(n2.waterLevelMm - lastTrigWaterMm) >= 8));
  if (waterChanged) {
    lastTrigWaterMm      = n2.waterLevelMm;
    sensorStateVersion++;
    liveDirty            = true;
    lastSensorActivityMs = now;
    lastSensorEventRxMs  = now;
    lastTriggerSensor    = "WATER";
    Serial.printf("[GATEWAY SENSOR EVENT] Sensor=WATER | StateVer=%lu | UploadedVer=%lu | ModemBusy=%s | WaterMm=%d | DistMm=%d\n",
                  (unsigned long)sensorStateVersion,
                  (unsigned long)lastUploadedVersion,
                  inModemUpload ? "YES" : "NO",
                  n2.waterLevelMm,
                  n2.distanceMm);
  }

  return true;
}

static void processIncomingLoRaChar(char c) {
  if (c == '\r') return;

  if (c == '\n') {
    loraLineBuf[loraLineLen] = '\0';
    if (loraLineLen > 0) {
      unsigned long rxCompleteMs = millis();
      bool ok = false;
      const char* nodeName = "UNKNOWN";

      if (strncmp(loraLineBuf, "N1,", 3) == 0) {
        nodeName = "N01";
        unsigned long rawTipsPreview = 0;
        sscanf(loraLineBuf, "N1,T=%lu", &rawTipsPreview);
        Serial.printf("[LAT][G01-RX] node=N1 rawTips=%lu rxCompleteMs=%lu\n",
                      rawTipsPreview, rxCompleteMs);
        ok = parseN01Packet(loraLineBuf, rxCompleteMs);
        if (ok) {
          unsigned long parseDoneMs = millis();
          lastN1RxMs        = rxCompleteMs;
          lastN1ParseDoneMs = parseDoneMs;
          lastN1RxTips      = n1.rainTipsSession;
          Serial.printf("[LAT][G01-PARSE] tips=%lu rxCompleteMs=%lu parseDoneMs=%lu parseLatMs=%lu\n",
                        (unsigned long)n1.rainTipsSession, rxCompleteMs, parseDoneMs, parseDoneMs - rxCompleteMs);
        }
      } else if (strncmp(loraLineBuf, "N2,", 3) == 0) {
        nodeName = "N02";
        Serial.printf("[LAT][G01-RX] node=N2 rxCompleteMs=%lu\n", rxCompleteMs);
        ok = parseN02Packet(loraLineBuf, rxCompleteMs);
      }

      // SECTION 39: BẮT BUỘC LOG GATEWAY E32 DEBUG
      Serial.println("\n[G01 E32 DEBUG]");
      Serial.printf("RAW RX = %s\n", loraLineBuf);
      Serial.printf("RAW length = %u\n", (unsigned)loraLineLen);
      Serial.printf("Detected node = %s\n", nodeName);
      Serial.printf("Parser result = %s\n", ok ? "PASS" : "FAIL");
      if (strcmp(nodeName, "N02") == 0) {
        Serial.printf("N02 packet count = %lu\n", (unsigned long)n2.packetCount);
        Serial.printf("N02 lastRxMs = %lu\n", (unsigned long)n2.lastRxMs);

        // SECTION 24: LOG N02 WATER SCORE
        int wScore = (n2.sensorValid && n2.waterLevelMm >= 0) ? getWaterLevelScore((float)n2.waterLevelMm) : -1;
        float wContrib = (wScore >= 0) ? ((float)wScore * 0.15f) : 0.0f;
        Serial.println("\n[N02 WATER SCORE]");
        if (n2.sensorValid && n2.waterLevelMm >= 0) {
          Serial.printf("Distance       = %d mm\n", n2.distanceMm);
          Serial.printf("WaterLevel     = %d mm\n", n2.waterLevelMm);
          Serial.println("SensorValid    = YES");
          Serial.printf("WaterScore     = %d\n", wScore);
          Serial.printf("Contribution   = %.2f\n", wContrib);
        } else {
          Serial.printf("Distance       = %d mm\n", n2.distanceMm);
          Serial.printf("WaterLevel     = %d mm\n", n2.waterLevelMm);
          Serial.println("SensorValid    = NO");
          Serial.println("WaterScore     = INVALID");
          Serial.println("Contribution   = --");
        }
      }

      if (!ok) {
        loraMalformedCount++;
      }
    }
    loraLineLen = 0;
  } else if (loraLineLen < (sizeof(loraLineBuf) - 1)) {
    if (c >= 32 && c <= 126) {
      loraLineBuf[loraLineLen++] = c;
    }
  } else {
    // Dòng quá dài do nhiễu UART/RF -> xóa bộ đệm để tránh tràn
    loraLineLen = 0;
    loraMalformedCount++;
  }
}

void readLoRa() {
  while (Serial2.available() > 0) {
    processIncomingLoRaChar((char)Serial2.read());
  }
  while (Serial.available() > 0) {
    processIncomingLoRaChar((char)Serial.read());
  }
}

void updateNodeStatus(unsigned long now) {
  if (n1.status == NODE_ONLINE && now >= n1.lastRxMs && (now - n1.lastRxMs > NODE_TIMEOUT_MS)) {
    n1.status = NODE_STALE;
    sensorStateVersion++;
    liveDirty = true;
  }
  if (n2.status == NODE_ONLINE && now >= n2.lastRxMs && (now - n2.lastRxMs > NODE_TIMEOUT_MS)) {
    n2.status = NODE_STALE;
    sensorStateVersion++;
    liveDirty = true;
  }
}

// ============================================================================
// 3. RISK ENGINE: TÍNH ĐIỂM CẢM BIẾN, 4 ĐIỂM THÀNH PHẦN & RISK DUY NHẤT
// ============================================================================

// Prototype/demo thresholds only.
// Field deployment requires site-specific calibration.

// 1. Cường độ mưa: tính trực tiếp theo đơn vị mm/h (quy đổi từ mốc demo: 1 tip/10p = 3.79 mm/h)
//    < 15.0 mm/h        (tương đương 0–3 tips: 0.0 – 11.4 mm/h)  => 0 điểm
//    15.0 – < 26.0 mm/h (tương đương 4–6 tips: 15.2 – 22.7 mm/h) => 50 điểm
//    >= 26.0 mm/h       (tương đương >= 7 tips: >= 26.5 mm/h)    => 100 điểm
int getIntensityScore(float intensityMmh) {
  if (intensityMmh < 15.0f) return 0;
  if (intensityMmh < 26.0f) return 50;
  return 100;
}

// 2. Lượng mưa tích lũy: tính trực tiếp theo đơn vị mm của rolling Rain24h (1 tip = 0.63168 mm)
//    < 5.0 mm         (tương đương 0–7 tips: 0.00 – 4.42 mm)  => 0 điểm
//    5.0 – < 8.0 mm   (tương đương 8–12 tips: 5.05 – 7.58 mm) => 50 điểm
//    >= 8.0 mm        (tương đương >= 13 tips: >= 8.21 mm)    => 100 điểm
int getRainAccumScore(float accumMm) {
  if (accumMm < 5.0f) return 0;
  if (accumMm < 8.0f) return 50;
  return 100;
}

// Giữ tên hàm getRain24Score để tương thích ngược
int getRain24Score(float accumMm) {
  return getRainAccumScore(accumMm);
}

// 3. RainScore tổng hợp: 40% Trigger ngắn hạn + 60% Mưa tích lũy
float calculateRainScore(int intensityScore, int rainAccumScore) {
  return 0.40f * (float)intensityScore + 0.60f * (float)rainAccumScore;
}

// 4. Độ ẩm đất: Filtered ADC (Demo 3 mức: 0 / 50 / 100)
//    ADC >= 1700          => 0 điểm
//    800 <= ADC < 1500    => 50 điểm
//    ADC < 800            => 100 điểm
int getSoilScore(int filteredAdc) {
  if (filteredAdc >= 1500) return 0;
  if (filteredAdc >= 800)  return 50;
  return 100;
}

// 5. Biến dạng sườn dốc: ΔTilt (độ) so với baseline ban đầu (có trễ hysteresis 0.3° khi hồi phục để chống dao động tại biên 5.0°/10.0°)
//    ΔTilt < 5.0°          => 0 điểm
//    5.0° <= ΔTilt < 10.0° => 50 điểm
//    ΔTilt >= 10.0°        => 100 điểm
int getTiltScore(float tiltDeg) {
  if (risk.tiltScore == 50) {
    if (tiltDeg >= 10.0f) return 100;
    if (tiltDeg < 4.7f)   return 0;
    return 50;
  } else if (risk.tiltScore == 100) {
    if (tiltDeg < 4.7f)   return 0;
    if (tiltDeg < 9.7f)   return 50;
    return 100;
  }
  if (tiltDeg < 5.0f) return 0;
  if (tiltDeg < 10.0f) return 50;
  return 100;
}

// 6. Mực nước mô hình H (mm) (Reference lòng suối: 400 mm)
// WaterScore quy đổi trực tiếp từ mực nước hiện tại theo 3 mức DEMO:
//   H < 50 mm           => 0 điểm   (Bình thường: 0 - <5 cm)
//   50 mm <= H < 100 mm => 50 điểm  (Cảnh báo thành phần: 5 - <10 cm)
//   H >= 100 mm         => 100 điểm (Nguy hiểm thành phần: >= 10 cm)
// Ngưỡng thử nghiệm của mô hình prototype. Không phải ngưỡng cảnh báo thực địa.
int getWaterLevelScore(float levelMm) {
  if (levelMm < 0.0f)   return -1;
  if (levelMm < 50.0f)  return 0;
  if (levelMm < 100.0f) return 50;
  return 100;
}

// 7. Công thức Risk duy nhất từ 4 nhóm thành phần
float calculateRisk(float rainScore, float soilScore, float tiltScore, float waterScore) {
  return 0.45f * rainScore + 0.25f * soilScore + 0.15f * tiltScore + 0.15f * waterScore;
}

static const char* levelToCode(WarningLevel lv) {
  switch (lv) {
    case LEVEL_SAFE:    return "AN_TOAN";
    case LEVEL_WARNING: return "CANH_BAO";
    case LEVEL_DANGER:  return "NGUY_HIEM";
    default:            return "CHUA_DU_DU_LIEU";
  }
}

static const char* levelToLabel(WarningLevel lv) {
  switch (lv) {
    case LEVEL_SAFE:    return "AN TOÀN";
    case LEVEL_WARNING: return "CẢNH BÁO";
    case LEVEL_DANGER:  return "NGUY HIỂM";
    default:            return "CHƯA ĐỦ DỮ LIỆU";
  }
}

// Khung thời gian nguy cơ tham chiếu chỉ phụ thuộc mức Risk
static const char* levelToRefWindow(WarningLevel lv) {
  switch (lv) {
    case LEVEL_SAFE:    return "Chưa ghi nhận nguy cơ gần";
    case LEVEL_WARNING: return "Tham chiếu khoảng 2–6 giờ";
    case LEVEL_DANGER:  return "Tham chiếu khoảng <=2 giờ";
    default:            return "CHƯA ĐỦ DỮ LIỆU";
  }
}

void calculateRisk() {
  if (n1.status == NODE_ONLINE) {
    risk.intensityScore = getIntensityScore(n1.rainIntensityMmh);
    risk.rain24Score    = getRainAccumScore(rain24hTotalMm);
    risk.rainScore      = calculateRainScore(risk.intensityScore, risk.rain24Score);
    risk.soilScore      = (n1.soilScore >= 0) ? n1.soilScore : getSoilScore((int)n1.soilAdc);
    risk.tiltScore      = (n1.tiltValid && n1.tiltDeg >= 0.0f) ? getTiltScore(n1.tiltDeg) : -1;
  } else {
    risk.intensityScore = -1;
    risk.rain24Score    = -1;
    risk.rainScore      = -1.0f;
    risk.soilScore      = -1;
    risk.tiltScore      = -1;
  }

  if (n2.status == NODE_ONLINE && n2.sensorValid && n2.waterLevelMm >= 0) {
    risk.waterScore = getWaterLevelScore((float)n2.waterLevelMm);
  } else {
    risk.waterScore = -1;
  }

  // Cần đủ cả 4 thành phần hợp lệ; không thay cảm biến thiếu bằng Score = 0
  if (risk.rainScore >= 0.0f && risk.soilScore >= 0 &&
      risk.tiltScore >= 0 && risk.waterScore >= 0) {
    risk.valid = true;
    risk.rainContrib  = 0.45f * risk.rainScore;
    risk.soilContrib  = 0.25f * (float)risk.soilScore;
    risk.tiltContrib  = 0.15f * (float)risk.tiltScore;
    risk.waterContrib = 0.15f * (float)risk.waterScore;

    // Tính Risk bằng công thức duy nhất
    risk.risk = calculateRisk(risk.rainScore, (float)risk.soilScore, (float)risk.tiltScore, (float)risk.waterScore);

    // Phân loại 3 mức cảnh báo (không guardrail, không ép mức)
    if (risk.risk < 40.0f) {
      risk.level = LEVEL_SAFE;
    } else if (risk.risk < 70.0f) {
      risk.level = LEVEL_WARNING;
    } else {
      risk.level = LEVEL_DANGER;
    }
  } else {
    risk.valid        = false;
    risk.rainContrib  = 0.0f;
    risk.soilContrib  = 0.0f;
    risk.tiltContrib  = 0.0f;
    risk.waterContrib = 0.0f;
    risk.risk         = 0.0f;
    risk.level        = LEVEL_INVALID;
  }

  if (risk.level != lastReportedLevel) {
    lastReportedLevel = risk.level;
    levelChangedFlag  = true;
  }
}

// ============================================================================
// 4. ĐIỀU KHIỂN 3 LED & BUZZER BẰNG MILLIS()
// ============================================================================

void updateLedAndBuzzer(unsigned long now) {
  bool greenOn  = (risk.level == LEVEL_SAFE);
  bool yellowOn = (risk.level == LEVEL_WARNING);
  bool redOn    = (risk.level == LEVEL_DANGER);
  bool buzzerOn = false;

  static WarningLevel prevBuzzerLevel = LEVEL_INVALID;
  static unsigned long dangerStartMs  = 0;

  // SAFE & WARNING: buzzer OFF
  // DANGER: buzzer kêu ngắt quãng (ON 300ms, OFF 1200ms)
  // Khi vừa chuyển sang DANGER -> kêu ngay lập tức
  // Khi rời DANGER -> tắt ngay lập tức
  if (risk.level == LEVEL_DANGER) {
    if (prevBuzzerLevel != LEVEL_DANGER) {
      dangerStartMs = now;
    }
    unsigned long elapsed = now - dangerStartMs;
    buzzerOn = ((elapsed % BUZZER_DANGER_PERIOD_MS) < BUZZER_DANGER_ON_MS);
  }

  prevBuzzerLevel = risk.level;

  digitalWrite(LED_GREEN_PIN,  greenOn  ? HIGH : LOW);
  digitalWrite(LED_YELLOW_PIN, yellowOn ? HIGH : LOW);
  digitalWrite(LED_RED_PIN,    redOn    ? HIGH : LOW);
  digitalWrite(BUZZER_PIN,     buzzerOn ? HIGH : LOW);
}

// ============================================================================
// 5. KẾT NỐI 4G SIMCOM A7680C & GỬI /live.json LÊN FIREBASE
// ============================================================================

static bool isConfiguredValue(const char* val) {
  return (val != nullptr &&
          val[0] != '\0' &&
          strncmp(val, "CONFIGURE_", 10) != 0 &&
          strncmp(val, "EXACT_URL", 9) != 0);
}

static bool isFirebaseConfigComplete() {
  return isConfiguredValue(FIREBASE_API_KEY) &&
         isConfiguredValue(FIREBASE_DATABASE_URL) &&
         isConfiguredValue(FIREBASE_EMAIL) &&
         isConfiguredValue(FIREBASE_PASSWORD);
}

static void clearModemRx() {
  while (Serial1.available() > 0) {
    Serial1.read();
  }
}

// Chờ phản hồi từ A7680C theo từng dòng hoàn chỉnh nhưng vẫn liên tục đọc LoRa & cập nhật cảnh báo
static bool waitForModemResponse(const char* expected,
                                 unsigned long timeoutMs,
                                 char* outBuf = nullptr,
                                 size_t outSize = 0) {
  char* buf = (outBuf != nullptr && outSize > 1) ? outBuf : modemRxBuf;
  size_t cap = (outBuf != nullptr && outSize > 1) ? outSize : sizeof(modemRxBuf);
  size_t len = 0;
  buf[0] = '\0';

  unsigned long startMs = millis();
  while ((millis() - startMs) < timeoutMs) {
    serviceRealtimeTasks();

    bool gotNewline = false;
    while (Serial1.available() > 0) {
      char c = (char)Serial1.read();
      if (len < (cap - 1)) {
        buf[len++] = c;
        buf[len] = '\0';
      }
      if (c == '\n') {
        gotNewline = true;
      }
    }

    if (gotNewline) {
      const char* matchPtr = strstr(buf, expected);
      if (matchPtr != nullptr && strchr(matchPtr, '\n') != nullptr) {
        return true;
      }
      if (strstr(buf, "\nERROR\r\n") != nullptr || strstr(buf, "\nERROR\n") != nullptr ||
          strncmp(buf, "ERROR\r\n", 7) == 0 || strstr(buf, "+CME ERROR:") != nullptr) {
        return false;
      }
    }
    delay(1);
  }
  return (strstr(buf, expected) != nullptr);
}

static void sendModemPaced(const char* str) {
  size_t len = strlen(str);
  if (len <= 64) {
    Serial1.write((const uint8_t*)str, len);
    return;
  }
  size_t sent = 0;
  while (sent < len) {
    size_t chunk = len - sent;
    if (chunk > 48) chunk = 48;
    Serial1.write((const uint8_t*)(str + sent), chunk);
    Serial1.flush();
    sent += chunk;
    if (sent < len) {
      delay(2); // Giúp UART FIFO của modem A7680C không bị tràn khi truyền chuỗi URL dài
    }
  }
}

static bool sendATAndWait(const char* cmd,
                          const char* expected,
                          unsigned long timeoutMs,
                          char* outBuf = nullptr,
                          size_t outSize = 0) {
  clearModemRx();
  sendModemPaced(cmd);
  Serial1.print("\r\n");
  return waitForModemResponse(expected, timeoutMs, outBuf, outSize);
}

// Quản lý phiên HTTP/TLS bền vững (Persistent HTTP/TLS Keep-Alive Session) trên A7680C
static bool httpSessionActive = false;
static int  httpLastPatchMode = -1; // -1: chưa thiết lập, 0: POST, 1: PATCH
static char httpLastUrl[280]  = "";

static void resetHttpSession() {
  char termBuf[64];
  sendATAndWait("AT+HTTPTERM", "OK", 500, termBuf, sizeof(termBuf));
  httpSessionActive = false;
  httpLastPatchMode = -1;
  httpLastUrl[0]    = '\0';
}

static void enterModemRetry(const char* errText) {
  resetHttpSession();
  snprintf(modemErr, sizeof(modemErr), "%s", errText);
  Serial.printf("[MODEM RETRY] %s | Last RX len=%u: '%s'\n", errText, (unsigned)strlen(modemRxBuf), modemRxBuf);
  modemState   = MODEM_RETRY;
  modemTimerMs = millis();
}

static bool extractJsonString(const char* json, const char* key, char* dest, size_t destSize) {
  char pattern[48];
  snprintf(pattern, sizeof(pattern), "\"%s\"", key);
  const char* p = strstr(json, pattern);
  if (!p) return false;
  p = strchr(p + strlen(pattern), ':');
  if (!p) return false;
  p++;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  if (*p != '"') return false;
  p++;

  size_t i = 0;
  while (*p != '\0' && *p != '"' && i < (destSize - 1)) {
    if (*p == '\\' && *(p + 1) != '\0') p++;
    dest[i++] = *p++;
  }
  dest[i] = '\0';
  return (i > 0);
}

static bool modemHttpsAttempt(const char* url,
                              bool isPatch,
                              const char* payload,
                              char* respOut,
                              size_t respOutSize,
                              int& httpStatusOut) {
  httpStatusOut = -1;
  char cmd[1650];

  if (!httpSessionActive) {
    sendATAndWait("AT+HTTPTERM", "OK", 250);
    if (!sendATAndWait("AT+HTTPINIT", "OK", 3000)) {
      Serial.println("[4G HTTPS] HTTPINIT FAIL");
      return false;
    }
    sendATAndWait("AT+HTTPPARA=\"CID\",1", "OK", 800);
    sendATAndWait("AT+HTTPPARA=\"SSLCFG\",0", "OK", 800);
    if (!sendATAndWait("AT+HTTPPARA=\"CONTENT\",\"application/json\"", "OK", 1000)) {
      Serial.println("[4G HTTPS] CONTENT PARA FAIL");
      resetHttpSession();
      return false;
    }
    httpSessionActive = true;
    httpLastPatchMode = -1;
    httpLastUrl[0]    = '\0';
  }

  if (strcmp(url, httpLastUrl) != 0) {
    char urlResp[160] = "";
    snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"%s\"", url);
    if (!sendATAndWait(cmd, "OK", 5000, urlResp, sizeof(urlResp))) {
      Serial.printf("[4G HTTPS] URL PARA FAIL (len=%u): '%s'\n", (unsigned)strlen(cmd), urlResp);
      resetHttpSession();
      return false;
    }
    snprintf(httpLastUrl, sizeof(httpLastUrl), "%s", url);
  }

  int targetPatchMode = isPatch ? 1 : 0;
  if (targetPatchMode != httpLastPatchMode) {
    const char* userDataCmd = isPatch
      ? "AT+HTTPPARA=\"USERDATA\",\"X-HTTP-Method-Override: PATCH\""
      : "AT+HTTPPARA=\"USERDATA\",\"X-HTTP-Method-Override: POST\"";
    if (!sendATAndWait(userDataCmd, "OK", 1200)) {
      Serial.println("[4G HTTPS] USERDATA PARA FAIL");
      resetHttpSession();
      return false;
    }
    httpLastPatchMode = targetPatchMode;
  }

  size_t payloadLen = strlen(payload);
  snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%u,5000", (unsigned)payloadLen);
  if (!sendATAndWait(cmd, "DOWNLOAD", 3000)) {
    Serial.println("[4G HTTPS] HTTPDATA CMD FAIL");
    resetHttpSession();
    return false;
  }

  clearModemRx();
  size_t written = 0;
  while (written < payloadLen) {
    serviceRealtimeTasks();
    size_t chunk = payloadLen - written;
    if (chunk > 64) chunk = 64;
    written += Serial1.write((const uint8_t*)(payload + written), chunk);
  }
  if (!waitForModemResponse("OK", 5000)) {
    Serial.println("[4G HTTPS] PAYLOAD WRITE FAIL");
    resetHttpSession();
    return false;
  }

  char actionBuf[160];
  if (!sendATAndWait("AT+HTTPACTION=1", "+HTTPACTION:", 20000, actionBuf, sizeof(actionBuf))) {
    Serial.printf("[4G HTTPS] HTTPACTION FAIL/TIMEOUT: '%s'\n", actionBuf);
    resetHttpSession();
    return false;
  }

  int bodyLen = 0;
  const char* actPtr = strstr(actionBuf, "+HTTPACTION:");
  if (actPtr) {
    sscanf(actPtr, "+HTTPACTION: %*d,%d,%d", &httpStatusOut, &bodyLen);
  }
  Serial.printf("[4G HTTPS] Status=%d, Len=%d\n", httpStatusOut, bodyLen);

  if (respOut != nullptr && respOutSize > 1 && bodyLen > 0) {
    int toRead = bodyLen;
    if (toRead > (int)(respOutSize - 1)) {
      toRead = (int)(respOutSize - 1);
    }
    snprintf(cmd, sizeof(cmd), "AT+HTTPREAD=0,%d", toRead);
    sendATAndWait(cmd, "+HTTPREAD: 0", 5000, respOut, respOutSize);
    // Phiên đăng nhập IdentityToolkit khác host với RTDB -> đóng phiên sau khi lấy token
    resetHttpSession();
    clearModemRx();
  } else if (httpStatusOut < 200 || httpStatusOut >= 300) {
    resetHttpSession();
    return false;
  }

  return (httpStatusOut >= 200 && httpStatusOut < 300);
}

// Thực hiện kịch bản HTTPS POST/PATCH có tái sử dụng phiên TLS Keep-Alive và tự phục hồi nếu socket đóng
static bool modemHttpsPostOrPatch(const char* url,
                                  bool isPatch,
                                  const char* payload,
                                  char* respOut,
                                  size_t respOutSize,
                                  int& httpStatusOut) {
  bool wasReused = httpSessionActive;
  if (modemHttpsAttempt(url, isPatch, payload, respOut, respOutSize, httpStatusOut)) {
    return true;
  }
  if (wasReused && httpStatusOut != 401 && httpStatusOut != 403) {
    Serial.println("[4G HTTPS] Keep-alive session expired, retrying with fresh HTTPINIT...");
    resetHttpSession();
    return modemHttpsAttempt(url, isPatch, payload, respOut, respOutSize, httpStatusOut);
  }
  return false;
}

static bool firebaseSignIn() {
  char authUrl[220];
  snprintf(authUrl, sizeof(authUrl),
           "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=%s",
           FIREBASE_API_KEY);

  char authBody[256];
  snprintf(authBody, sizeof(authBody),
           "{\"email\":\"%s\",\"password\":\"%s\",\"returnSecureToken\":true}",
           FIREBASE_EMAIL, FIREBASE_PASSWORD);

  int status = -1;
  bool ok = modemHttpsPostOrPatch(authUrl, false, authBody,
                                  modemRxBuf, sizeof(modemRxBuf), status);
  // Xóa mật khẩu tạm trên stack ngay sau khi gửi
  memset(authBody, 0, sizeof(authBody));

  if (!ok) {
    snprintf(firebaseStat, sizeof(firebaseStat), "AUTH_ERR(%d)", status);
    snprintf(modemErr, sizeof(modemErr), "FIREBASE AUTH HTTP %d", status);
    return false;
  }

  if (!extractJsonString(modemRxBuf, "idToken", firebaseIdToken, sizeof(firebaseIdToken))) {
    snprintf(firebaseStat, sizeof(firebaseStat), "TOKEN_PARSE_ERR");
    snprintf(modemErr, sizeof(modemErr), "IDTOKEN PARSE FAILED");
    return false;
  }

  // Không bao giờ in idToken hoặc password ra Serial
  Serial.printf("[AUTH] idToken obtained, len=%u\n", (unsigned)strlen(firebaseIdToken));
  tokenObtainedMs = millis();
  modemErr[0]     = '\0';
  snprintf(firebaseStat, sizeof(firebaseStat), "AUTH_OK");
  return true;
}

static void fmtIntOrNull(char* buf, size_t sz, bool ok, int val) {
  if (ok) snprintf(buf, sz, "%d", val);
  else    snprintf(buf, sz, "null");
}

static void fmtFloatOrNull(char* buf, size_t sz, bool ok, const char* fmt, float val) {
  if (ok) snprintf(buf, sz, fmt, val);
  else    snprintf(buf, sz, "null");
}

static void buildLiveJson(unsigned long now, char* out, size_t outSize) {
  unsigned long n1Age = (n1.status != NODE_NEVER && now >= n1.lastRxMs) ? (now - n1.lastRxMs) : 0UL;
  unsigned long n2Age = (n2.status != NODE_NEVER && now >= n2.lastRxMs) ? (now - n2.lastRxMs) : 0UL;
  bool n1Seen  = (n1.status != NODE_NEVER);
  bool n2Valid = (n2.status != NODE_NEVER && n2.sensorValid);

  char riskStr[16], cRain[16], cSoil[16], cTilt[16], cWater[16];
  fmtFloatOrNull(riskStr, sizeof(riskStr), risk.valid, "%.2f", risk.risk);
  fmtFloatOrNull(cRain,   sizeof(cRain),   risk.valid, "%.2f", risk.rainContrib);
  fmtFloatOrNull(cSoil,   sizeof(cSoil),   risk.valid, "%.2f", risk.soilContrib);
  fmtFloatOrNull(cTilt,   sizeof(cTilt),   risk.valid, "%.2f", risk.tiltContrib);
  fmtFloatOrNull(cWater,  sizeof(cWater),  risk.valid, "%.2f", risk.waterContrib);

  char rainInt[16], rain24Str[16], rainAccSess[16], soilWet[16], tiltStr[16];
  fmtFloatOrNull(rainInt,     sizeof(rainInt),     n1Seen,                      "%.1f", n1.rainIntensityMmh);
  fmtFloatOrNull(rain24Str,   sizeof(rain24Str),   n1Seen,                      "%.2f", n1.rainAccumulatedSessionMm);
  fmtFloatOrNull(rainAccSess, sizeof(rainAccSess), n1Seen,                      "%.2f", n1.rainAccumulatedSessionMm);
  fmtFloatOrNull(soilWet,     sizeof(soilWet),     n1Seen && n1.soilWetnessValid, "%.1f", n1.soilWetnessPct);
  fmtFloatOrNull(tiltStr,     sizeof(tiltStr),     n1Seen && n1.tiltValid,      "%.1f", n1.tiltDeg);

  char n2Dist[12], n2Water[12];
  fmtIntOrNull(n2Dist,    sizeof(n2Dist),   n2Valid, n2.distanceMm);
  fmtIntOrNull(n2Water,   sizeof(n2Water),  n2Valid, n2.waterLevelMm);

  char sInt[8], sR24[8], sRain[16], sSoil[8], sTilt[8], sWater[8];
  fmtIntOrNull(sInt,     sizeof(sInt),    risk.intensityScore >= 0, risk.intensityScore);
  fmtIntOrNull(sR24,     sizeof(sR24),    risk.rain24Score    >= 0, risk.rain24Score);
  fmtFloatOrNull(sRain,  sizeof(sRain),   risk.rainScore      >= 0.0f, "%.1f", risk.rainScore);
  fmtIntOrNull(sSoil,    sizeof(sSoil),   risk.soilScore      >= 0, risk.soilScore);
  fmtIntOrNull(sTilt,    sizeof(sTilt),   risk.tiltScore      >= 0, risk.tiltScore);
  fmtIntOrNull(sWater,   sizeof(sWater),  risk.waterScore     >= 0, risk.waterScore);

  const char* n1Stat = (n1.status == NODE_ONLINE) ? "ONLINE" : ((n1.status == NODE_STALE) ? "STALE" : "NEVER");
  const char* n2Stat = (n2.status == NODE_ONLINE) ? "ONLINE" : ((n2.status == NODE_STALE) ? "STALE" : "NEVER");

  // Giữ cấu trúc JSON gọn gàng, một điểm risk duy nhất và 4 contributions
  snprintf(out, outSize,
    "{\"gateway\":{\"online\":true,\"uid\":\"gsSKiIArzXe6PHp6wzXNH4jNma93\",\"deviceKey\":\"G01_SECURE_AUTH_gsSKiIArzXe6PHp6wzXNH4jNma93\","
    "\"valid\":%s,\"risk\":%s,\"level\":\"%s\","
    "\"uptime\":%lu,\"uptimeMs\":%lu,\"cellularConnected\":true,\"updatedAt\":{\".sv\":\"timestamp\"}},"
    "\"n1\":{\"online\":%s,\"status\":\"%s\",\"ageMs\":%lu,"
    "\"rainIntensity\":%s,\"rain24h\":%s,\"rainAccumulatedSession\":%s,\"rainTipsSession\":%lu,"
    "\"rainAccumulated\":%s,\"rainTips\":%lu,"
    "\"soilAdc\":%u,\"soilCalibrated\":%s,\"soilWetness\":%s,\"soilWetting\":%s,\"tilt\":%s,\"tiltDeg\":%s},"
    "\"n2\":{\"online\":%s,\"status\":\"%s\",\"sensorValid\":%s,\"ageMs\":%lu,"
    "\"distance\":%s,\"distanceMm\":%s,\"waterLevel\":%s,\"waterLevelMm\":%s},"
    "\"scores\":{\"intensity\":%s,\"rain24h\":%s,\"rain\":%s,\"soil\":%s,\"tilt\":%s,\"water\":%s},"
    "\"contributions\":{\"rain\":%s,\"soil\":%s,\"tilt\":%s,\"water\":%s}}",
    risk.valid ? "true" : "false", riskStr, levelToCode(risk.level),
    now / 1000UL, now,
    (n1.status == NODE_ONLINE) ? "true" : "false", n1Stat, n1Age,
    rainInt, rain24Str, rainAccSess, (unsigned long)n1.rainTipsSession,
    rainAccSess, (unsigned long)n1.rainTipsSession,
    (unsigned)n1.soilAdc, n1.soilWetnessValid ? "true" : "false", soilWet, soilWet, tiltStr, tiltStr,
    (n2.status == NODE_ONLINE) ? "true" : "false", n2Stat, n2.sensorValid ? "true" : "false", n2Age,
    n2Dist, n2Dist, n2Water, n2Water,
    sInt, sR24, sRain, sSoil, sTilt, sWater,
    cRain, cSoil, cTilt, cWater
  );
}

static UploadSnapshot captureUploadSnapshot() {
  UploadSnapshot s;
  s.version      = sensorStateVersion;
  s.n1Status     = n1.status;
  s.n1LastRxMs   = n1.lastRxMs;
  s.tips         = n1.rainTipsSession;
  s.rainAccMm    = n1.rainAccumulatedSessionMm;
  s.intMmh       = n1.rainIntensityMmh;
  s.soilAdc      = n1.soilAdc;
  s.soilWetValid = n1.soilWetnessValid;
  s.soilWetPct   = n1.soilWetnessPct;
  s.soilScore    = risk.soilScore;
  s.tiltValid    = n1.tiltValid;
  s.tiltDeg      = n1.tiltDeg;
  s.tiltScore    = risk.tiltScore;
  s.n2Status     = n2.status;
  s.n2LastRxMs   = n2.lastRxMs;
  s.n2Valid      = (n2.status != NODE_NEVER && n2.sensorValid);
  s.distMm       = n2.distanceMm;
  s.waterMm      = n2.waterLevelMm;
  s.waterScore   = risk.waterScore;
  s.riskValid    = risk.valid;
  s.intScore     = risk.intensityScore;
  s.rain24Score  = risk.rain24Score;
  s.rainScore    = risk.rainScore;
  s.rainContrib  = risk.rainContrib;
  s.soilContrib  = risk.soilContrib;
  s.tiltContrib  = risk.tiltContrib;
  s.waterContrib = risk.waterContrib;
  s.riskVal      = risk.risk;
  s.level        = risk.level;
  return s;
}

static void recordSentLiveStateFromSnapshot(unsigned long now, bool wasFull, const UploadSnapshot& s) {
  if (wasFull) {
    hasFullLiveUploaded = true;
    lastFullLiveMs      = now;
  }
  lastUploadedVersion = s.version;
  lastSentN1Status    = s.n1Status;
  lastSentN2Status    = s.n2Status;
  lastSentTips        = s.tips;
  lastSentIntMmh      = s.intMmh;
  lastSentSoilAdc     = s.soilAdc;
  lastSentSoilScore   = s.soilScore;
  lastSentTiltDeg     = s.tiltDeg;
  lastSentTiltScore   = s.tiltScore;
  lastSentWaterMm     = s.waterMm;
  lastSentDistMm      = s.distMm;
  lastSentWaterScore  = s.waterScore;
  lastSentRiskVal     = s.riskVal;
  lastSentLevel       = s.level;
}

static void buildDeltaLiveJsonFromSnapshot(unsigned long now, const UploadSnapshot& s, char* out, size_t outSize) {
  unsigned long n1Age = (s.n1Status != NODE_NEVER && now >= s.n1LastRxMs) ? (now - s.n1LastRxMs) : 0UL;
  unsigned long n2Age = (s.n2Status != NODE_NEVER && now >= s.n2LastRxMs) ? (now - s.n2LastRxMs) : 0UL;
  bool n1Seen  = (s.n1Status != NODE_NEVER);
  bool n2Valid = s.n2Valid;

  size_t pos = 0;
  pos += snprintf(out + pos, outSize - pos,
                  "{\"gateway/updatedAt\":{\".sv\":\"timestamp\"},\"gateway/uptimeMs\":%lu",
                  now);

  bool riskChanged = (fabsf(s.riskVal - lastSentRiskVal) >= 0.01f ||
                      s.level != lastSentLevel ||
                      s.soilScore != lastSentSoilScore ||
                      s.tiltScore != lastSentTiltScore ||
                      s.waterScore != lastSentWaterScore);
  if (riskChanged) {
    char riskStr[16], cRain[16], cSoil[16], cTilt[16], cWater[16];
    fmtFloatOrNull(riskStr, sizeof(riskStr), s.riskValid, "%.2f", s.riskVal);
    fmtFloatOrNull(cRain,   sizeof(cRain),   s.riskValid, "%.2f", s.rainContrib);
    fmtFloatOrNull(cSoil,   sizeof(cSoil),   s.riskValid, "%.2f", s.soilContrib);
    fmtFloatOrNull(cTilt,   sizeof(cTilt),   s.riskValid, "%.2f", s.tiltContrib);
    fmtFloatOrNull(cWater,  sizeof(cWater),  s.riskValid, "%.2f", s.waterContrib);

    char sInt[8], sR24[8], sRain[16], sSoil[8], sTilt[8], sWater[8];
    fmtIntOrNull(sInt,     sizeof(sInt),    s.intScore    >= 0,    s.intScore);
    fmtIntOrNull(sR24,     sizeof(sR24),    s.rain24Score >= 0,    s.rain24Score);
    fmtFloatOrNull(sRain,  sizeof(sRain),   s.rainScore   >= 0.0f, "%.1f", s.rainScore);
    fmtIntOrNull(sSoil,    sizeof(sSoil),   s.soilScore   >= 0,    s.soilScore);
    fmtIntOrNull(sTilt,    sizeof(sTilt),   s.tiltScore   >= 0,    s.tiltScore);
    fmtIntOrNull(sWater,   sizeof(sWater),  s.waterScore  >= 0,    s.waterScore);

    pos += snprintf(out + pos, outSize - pos,
      ",\"gateway/valid\":%s,\"gateway/risk\":%s,\"gateway/level\":\"%s\""
      ",\"scores/intensity\":%s,\"scores/rain24h\":%s,\"scores/rain\":%s,\"scores/soil\":%s,\"scores/tilt\":%s,\"scores/water\":%s"
      ",\"contributions/rain\":%s,\"contributions/soil\":%s,\"contributions/tilt\":%s,\"contributions/water\":%s",
      s.riskValid ? "true" : "false", riskStr, levelToCode(s.level),
      sInt, sR24, sRain, sSoil, sTilt, sWater,
      cRain, cSoil, cTilt, cWater);
  }

  if (n1Seen && (s.tips != lastSentTips || fabsf(s.intMmh - lastSentIntMmh) >= 0.05f)) {
    char rainInt[16], rainAccSess[16];
    fmtFloatOrNull(rainInt,     sizeof(rainInt),     n1Seen, "%.1f", s.intMmh);
    fmtFloatOrNull(rainAccSess, sizeof(rainAccSess), n1Seen, "%.2f", s.rainAccMm);
    pos += snprintf(out + pos, outSize - pos,
      ",\"n1/ageMs\":%lu,\"n1/rainIntensity\":%s,\"n1/rain24h\":%s,\"n1/rainAccumulatedSession\":%s,"
      "\"n1/rainTipsSession\":%lu,\"n1/rainAccumulated\":%s,\"n1/rainTips\":%lu",
      n1Age, rainInt, rainAccSess, rainAccSess,
      (unsigned long)s.tips, rainAccSess, (unsigned long)s.tips);
  }

  if (n1Seen && (s.soilAdc != lastSentSoilAdc || s.soilScore != lastSentSoilScore)) {
    char soilWet[16];
    fmtFloatOrNull(soilWet, sizeof(soilWet), n1Seen && s.soilWetValid, "%.1f", s.soilWetPct);
    pos += snprintf(out + pos, outSize - pos,
      ",\"n1/soilAdc\":%u,\"n1/soilWetness\":%s,\"n1/soilWetting\":%s",
      (unsigned)s.soilAdc, soilWet, soilWet);
  }

  if (n1Seen && (fabsf(s.tiltDeg - lastSentTiltDeg) >= 0.05f || s.tiltScore != lastSentTiltScore)) {
    char tiltStr[16];
    fmtFloatOrNull(tiltStr, sizeof(tiltStr), n1Seen && s.tiltValid, "%.1f", s.tiltDeg);
    pos += snprintf(out + pos, outSize - pos,
      ",\"n1/tilt\":%s,\"n1/tiltDeg\":%s",
      tiltStr, tiltStr);
  }

  if (n2Valid && (s.waterMm != lastSentWaterMm || s.distMm != lastSentDistMm || s.waterScore != lastSentWaterScore)) {
    char n2Dist[12], n2Water[12];
    fmtIntOrNull(n2Dist,  sizeof(n2Dist),  n2Valid, s.distMm);
    fmtIntOrNull(n2Water, sizeof(n2Water), n2Valid, s.waterMm);
    pos += snprintf(out + pos, outSize - pos,
      ",\"n2/ageMs\":%lu,\"n2/distance\":%s,\"n2/distanceMm\":%s,\"n2/waterLevel\":%s,\"n2/waterLevelMm\":%s",
      n2Age, n2Dist, n2Dist, n2Water, n2Water);
  }

  snprintf(out + pos, outSize - pos, "}");
}

static bool timeToUpload(unsigned long now) {
  if (levelChangedFlag || liveDirty || (sensorStateVersion > lastUploadedVersion)) {
    return true;
  }
  return (now - lastUploadMs >= FIREBASE_UPLOAD_INTERVAL_MS);
}

static void uploadLiveData(unsigned long now) {
  bool isEventTrigger = (levelChangedFlag || liveDirty || (sensorStateVersion > lastUploadedVersion));
  levelChangedFlag = false;
  liveDirty        = false;
  lastUploadMs     = now;

  // Chụp trạng thái bất biến (UploadSnapshot) tại thời điểm bắt đầu đóng gói JSON
  UploadSnapshot snap = captureUploadSnapshot();

  unsigned long firebaseStartMs = millis();
  unsigned long refRxMs = (lastSensorEventRxMs > 0) ? lastSensorEventRxMs : lastN1RxMs;
  unsigned long waitBeforeUploadMs = (refRxMs > 0 && firebaseStartMs >= refRxMs) ? (firebaseStartMs - refRxMs) : 0UL;
  Serial.printf("[LAT][G01-CLOUD] sensor=%s stateVer=%lu tips=%lu rxCompleteMs=%lu waitBeforeUploadMs=%lu firebaseStartMs=%lu\n",
                lastTriggerSensor, (unsigned long)snap.version, (unsigned long)snap.tips,
                refRxMs, waitBeforeUploadMs, firebaseStartMs);

  // Chỉ gửi Full JSON (742B) khi khởi động, đổi trạng thái kết nối Node, hoặc định kỳ mỗi 60s
  bool needFull = (!hasFullLiveUploaded ||
                   snap.n1Status != lastSentN1Status ||
                   snap.n2Status != lastSentN2Status ||
                   (now - lastFullLiveMs >= 60000UL));

  if (needFull) {
    buildLiveJson(now, jsonPayloadBuf, sizeof(jsonPayloadBuf));
  } else {
    buildDeltaLiveJsonFromSnapshot(now, snap, jsonPayloadBuf, sizeof(jsonPayloadBuf));
  }

  Serial.printf("[GATEWAY UPLOAD] Request=%s | StateVer=%lu | PayloadBytes=%u\n",
                needFull ? "FULL_PATCH" : "DELTA_PATCH",
                (unsigned long)snap.version,
                (unsigned)strlen(jsonPayloadBuf));

  char liveUrl[1560];
  size_t baseLen = strlen(FIREBASE_DATABASE_URL);
  bool trailingSlash = (baseLen > 0 && FIREBASE_DATABASE_URL[baseLen - 1] == '/');
  snprintf(liveUrl, sizeof(liveUrl),
           "%s%slive.json?print=silent",
           FIREBASE_DATABASE_URL,
           trailingSlash ? "" : "/");

  int status = -1;
  inModemUpload = true;
  bool ok = modemHttpsPostOrPatch(liveUrl, true, jsonPayloadBuf, nullptr, 0, status);
  inModemUpload = false;

  unsigned long firebaseEndMs = millis();
  lastUploadMs = firebaseEndMs;
  unsigned long cloudLatMs = firebaseEndMs - firebaseStartMs;
  unsigned long totalG01Ms = (refRxMs > 0 && firebaseEndMs >= refRxMs) ? (firebaseEndMs - refRxMs) : cloudLatMs;
  Serial.printf("[LAT][G01-CLOUD] sensor=%s stateVer=%lu tips=%lu firebaseEndMs=%lu cloudLatMs=%lu totalG01Ms=%lu status=%d success=%d\n",
                lastTriggerSensor, (unsigned long)snap.version, (unsigned long)snap.tips,
                firebaseEndMs, cloudLatMs, totalG01Ms, status, ok ? 1 : 0);

  if (ok) {
    // Cập nhật lastSent* từ đúng bản chụp snap đã gửi, KHÔNG bao giờ ghi đè bằng biến n1/n2 vừa thay đổi trong lúc chờ 4G!
    recordSentLiveStateFromSnapshot(firebaseEndMs, needFull, snap);
    if (sensorStateVersion > snap.version) {
      liveDirty = true;
      Serial.printf("[GATEWAY QUEUE] Newer state v%lu arrived during upload of v%lu -> immediate next upload queued\n",
                    (unsigned long)sensorStateVersion, (unsigned long)snap.version);
    }
    modemErr[0] = '\0';
    snprintf(firebaseStat, sizeof(firebaseStat), "OK");
  } else if (status == 401 || status == 403) {
    firebaseIdToken[0] = '\0';
    hasFullLiveUploaded = false;
    snprintf(firebaseStat, sizeof(firebaseStat), "REAUTH(%d)", status);
    modemState = MODEM_ONLINE;
  } else {
    hasFullLiveUploaded = false;
    liveDirty           = true;
    snprintf(firebaseStat, sizeof(firebaseStat), "PATCH_ERR(%d)", status);
    snprintf(modemErr, sizeof(modemErr), "PATCH HTTP %d", status);
  }
}

// ============================================================================
// GHI NHẬN LỊCH SỬ CHUYỂN MỨC, KẾT NỐI VÀ LỊCH SỬ MƯA LÊN FIREBASE REST
// ============================================================================

static uint32_t historySeq = 0;

static bool postHistoryEvent(const char* eventType,
                             const char* message,
                             float riskVal,
                             bool hasRisk,
                             const char* levelCode) {
  char url[256];
  size_t baseLen = strlen(FIREBASE_DATABASE_URL);
  bool trailingSlash = (baseLen > 0 && FIREBASE_DATABASE_URL[baseLen - 1] == '/');
  historySeq++;
  snprintf(url, sizeof(url), "%s%shistory/events/ev_%08lu_%04lu.json?print=silent",
           FIREBASE_DATABASE_URL, trailingSlash ? "" : "/",
           millis(), (unsigned long)historySeq);

  char payload[384];
  if (hasRisk) {
    snprintf(payload, sizeof(payload),
      "{\"timestamp\":{\".sv\":\"timestamp\"},\"createdAt\":{\".sv\":\"timestamp\"},"
      "\"eventType\":\"%s\",\"message\":\"%s\",\"risk\":%.2f,\"level\":\"%s\","
      "\"uid\":\"gsSKiIArzXe6PHp6wzXNH4jNma93\",\"deviceKey\":\"G01_SECURE_AUTH_gsSKiIArzXe6PHp6wzXNH4jNma93\"}",
      eventType, message, riskVal, levelCode);
  } else {
    snprintf(payload, sizeof(payload),
      "{\"timestamp\":{\".sv\":\"timestamp\"},\"createdAt\":{\".sv\":\"timestamp\"},"
      "\"eventType\":\"%s\",\"message\":\"%s\",\"risk\":null,\"level\":\"%s\","
      "\"uid\":\"gsSKiIArzXe6PHp6wzXNH4jNma93\",\"deviceKey\":\"G01_SECURE_AUTH_gsSKiIArzXe6PHp6wzXNH4jNma93\"}",
      eventType, message, levelCode);
  }

  int status = -1;
  Serial.printf("[EVENT] Posting event: %s | %s\n", eventType, message);
  bool ok = modemHttpsPostOrPatch(url, true, payload, nullptr, 0, status);
  if (ok) {
    Serial.printf("[EVENT] POST OK (Status=%d)\n", status);
  } else {
    Serial.printf("[EVENT] POST FAIL (Status=%d)\n", status);
  }
  return ok;
}

static bool postRainHistory(uint32_t tips, float accMm, float intMmH) {
  char url[256];
  size_t baseLen = strlen(FIREBASE_DATABASE_URL);
  bool trailingSlash = (baseLen > 0 && FIREBASE_DATABASE_URL[baseLen - 1] == '/');
  historySeq++;
  snprintf(url, sizeof(url), "%s%shistory/rain/rn_%08lu_%04lu.json?print=silent",
           FIREBASE_DATABASE_URL, trailingSlash ? "" : "/",
           millis(), (unsigned long)tips);

  char payload[384];
  snprintf(payload, sizeof(payload),
    "{\"timestamp\":{\".sv\":\"timestamp\"},\"nodeId\":\"N01\","
    "\"rainTips\":%lu,\"rainAccumulatedMm\":%.2f,\"rainIntensityMmH\":%.1f,"
    "\"uid\":\"gsSKiIArzXe6PHp6wzXNH4jNma93\",\"deviceKey\":\"G01_SECURE_AUTH_gsSKiIArzXe6PHp6wzXNH4jNma93\"}",
    (unsigned long)tips, accMm, intMmH);

  int status = -1;
  Serial.printf("[RAIN] Posting rain record: Tips=%lu, Acc=%.2f mm\n", (unsigned long)tips, accMm);
  bool ok = modemHttpsPostOrPatch(url, true, payload, nullptr, 0, status);
  if (ok) {
    Serial.printf("[RAIN] POST OK (Status=%d)\n", status);
  } else {
    Serial.printf("[RAIN] POST FAIL (Status=%d)\n", status);
  }
  return ok;
}

// Biến theo dõi chuyển trạng thái sự kiện và lịch sử mưa
static WarningLevel  prevLoggedLevel     = LEVEL_INVALID;
static bool          hasLoggedFirstLevel = false;
static bool          prevN1Online        = false;
static bool          hasSeenN1Ever       = false;
static bool          prevN2Online        = false;
static bool          hasSeenN2Ever       = false;
static uint32_t      prevRainTips        = 0;
static bool          hasSeenRainEver     = false;
static unsigned long lastRainHistPostMs  = 0;

static void serviceHistoryAndRain(unsigned long now) {
  if (modemState != MODEM_FIREBASE_READY) return;
  if (liveDirty || levelChangedFlag || (sensorStateVersion != lastUploadedVersion)) return; // Ưu tiên tuyệt đối cho /live.json

  bool sensorQuietWindow = (lastSensorActivityMs == 0) || (now - lastSensorActivityMs >= 8000UL);

  // 1. Trạng thái kết nối Trạm N01
  bool curN1Online = (n1.status == NODE_ONLINE);
  if (!hasSeenN1Ever) {
    if (curN1Online && sensorQuietWindow) {
      hasSeenN1Ever = true;
      prevN1Online  = true;
      postHistoryEvent("NODE_STATUS", "Trạm N01: Đã kết nối LoRa", 0.0f, false, "ONLINE");
      return;
    }
  } else if (curN1Online != prevN1Online && sensorQuietWindow) {
    prevN1Online = curN1Online;
    if (curN1Online) {
      postHistoryEvent("NODE_STATUS", "Trạm N01: Đã khôi phục kết nối LoRa", 0.0f, false, "ONLINE");
    } else {
      postHistoryEvent("NODE_STATUS", "Trạm N01: Mất kết nối LoRa (Quá thời gian chờ)", 0.0f, false, "OFFLINE");
    }
    return;
  }

  // 2. Trạng thái kết nối Trạm N02
  bool curN2Online = (n2.status == NODE_ONLINE);
  if (!hasSeenN2Ever) {
    if (curN2Online && sensorQuietWindow) {
      hasSeenN2Ever = true;
      prevN2Online  = true;
      postHistoryEvent("NODE_STATUS", "Trạm N02: Đã kết nối LoRa", 0.0f, false, "ONLINE");
      return;
    }
  } else if (curN2Online != prevN2Online && sensorQuietWindow) {
    prevN2Online = curN2Online;
    if (curN2Online) {
      postHistoryEvent("NODE_STATUS", "Trạm N02: Đã khôi phục kết nối LoRa", 0.0f, false, "ONLINE");
    } else {
      postHistoryEvent("NODE_STATUS", "Trạm N02: Mất kết nối LoRa (Quá thời gian chờ)", 0.0f, false, "OFFLINE");
    }
    return;
  }

  // 3. Chuyển mức cảnh báo (Risk Level Change)
  if (risk.valid) {
    if (!hasLoggedFirstLevel) {
      if (sensorQuietWindow) {
        hasLoggedFirstLevel = true;
        prevLoggedLevel     = risk.level;
        char msg[128];
        snprintf(msg, sizeof(msg), "Hệ thống vận hành: Mức ban đầu %s", levelToLabel(risk.level));
        postHistoryEvent("LEVEL_CHANGE", msg, risk.risk, true, levelToCode(risk.level));
        return;
      }
    } else if (risk.level != prevLoggedLevel) {
      // Tránh làm nghẽn modem khi đang có chuỗi thao tác cảm biến liên tiếp (< 8.0 giây từ thay đổi cuối)
      if (sensorQuietWindow) {
        char msg[128];
        snprintf(msg, sizeof(msg), "Chuyển mức cảnh báo: %s -> %s",
                 levelToLabel(prevLoggedLevel), levelToLabel(risk.level));
        postHistoryEvent("LEVEL_CHANGE", msg, risk.risk, true, levelToCode(risk.level));
        prevLoggedLevel = risk.level;
        return;
      }
    }
  }

  // 4. Ghi nhận lịch sử đếm mưa (/history/rain) sau khoảng lặng (8.0s từ thao tác cảm biến cuối) để không chặn /live.json
  if (n1.status == NODE_ONLINE) {
    if (!hasSeenRainEver) {
      hasSeenRainEver    = true;
      prevRainTips       = n1.rainTipsSession;
      lastRainHistPostMs = now;
      if (n1.rainTipsSession > 0 && sensorQuietWindow) {
        postRainHistory(n1.rainTipsSession, n1.rainAccumulatedSessionMm, n1.rainIntensityMmh);
      }
    } else if (n1.rainTipsSession > prevRainTips) {
      if (sensorQuietWindow || (lastRainHistPostMs > 0 && (now - lastRainHistPostMs >= 30000UL))) {
        uint32_t tipsToLog = n1.rainTipsSession;
        float accToLog     = n1.rainAccumulatedSessionMm;
        float intToLog     = n1.rainIntensityMmh;
        prevRainTips       = tipsToLog;
        lastRainHistPostMs = now;
        postRainHistory(tipsToLog, accToLog, intToLog);
      }
    } else if (n1.rainTipsSession == prevRainTips) {
      // Không có xung mưa chờ ghi -> giữ mốc thời gian hiện tại để bộ đếm 30s chỉ tính từ khi có xung mưa mới chưa ghi
      lastRainHistPostMs = now;
    } else if (n1.rainTipsSession < prevRainTips) {
      // Node N01 hoặc phiên làm việc khởi động lại -> cập nhật mốc tham chiếu
      Serial.printf("[RAIN] N01 reset detected (%lu -> %lu). Re-syncing baseline.\n",
                    (unsigned long)prevRainTips, (unsigned long)n1.rainTipsSession);
      prevRainTips       = n1.rainTipsSession;
      lastRainHistPostMs = now;
    }
  }
}

void serviceModem(unsigned long now) {
  char resp[256];

  switch (modemState) {
    case MODEM_INIT: {
      uartOk        = false;
      simReady      = false;
      netRegistered = false;
      strcpy(modemIp, "0.0.0.0");

      bool gotAt = false;
      Serial1.print("\r\n");
      delay(50);
      clearModemRx();
      for (int attempt = 0; attempt < 3; attempt++) {
        if (sendATAndWait("AT", "OK", 800)) {
          gotAt = true;
          break;
        }
      }
      if (!gotAt) {
        long altBaud = (MODEM_BAUD == 9600) ? 115200 : 9600;
        Serial1.begin(altBaud, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
        delay(80);
        for (int attempt = 0; attempt < 3; attempt++) {
          if (sendATAndWait("AT", "OK", 800)) {
            gotAt = true;
            Serial.printf("[4G] Synchronized at alternate baud: %ld bps\n", altBaud);
            break;
          }
        }
        if (!gotAt) {
          Serial1.begin(MODEM_BAUD, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
          enterModemRetry("NO AT RESPONSE");
          return;
        }
      }
      uartOk = true;
      sendATAndWait("ATE0", "OK", 500);

      if (!sendATAndWait("AT+CPIN?", "+CPIN: READY", 1500)) {
        enterModemRetry("SIM NOT READY");
        return;
      }
      simReady      = true;
      modemState    = MODEM_WAIT_NETWORK;
      modemTimerMs  = now;
      lastNetPollMs = 0;
      break;
    }

    case MODEM_WAIT_NETWORK: {
      if (now - lastNetPollMs < NET_POLL_INTERVAL_MS) {
        return;
      }
      lastNetPollMs = now;

      if (sendATAndWait("AT+CSQ", "OK", 800, resp, sizeof(resp))) {
        const char* p = strstr(resp, "+CSQ:");
        if (p) {
          int rssi = -1;
          if (sscanf(p, "+CSQ: %d", &rssi) == 1) modemRssi = rssi;
        }
      }

      bool regOk = false;
      if (sendATAndWait("AT+CEREG?", "OK", 800, resp, sizeof(resp))) {
        if (strstr(resp, ",1") != nullptr || strstr(resp, ",5") != nullptr) regOk = true;
      }
      if (!regOk && sendATAndWait("AT+CGREG?", "OK", 800, resp, sizeof(resp))) {
        if (strstr(resp, ",1") != nullptr || strstr(resp, ",5") != nullptr) regOk = true;
      }

      if (!regOk) {
        if (now - modemTimerMs >= 25000UL) {
          enterModemRetry("LTE REG TIMEOUT");
        }
        return;
      }
      netRegistered = true;

      if (!isConfiguredValue(MODEM_APN)) {
        snprintf(modemErr, sizeof(modemErr), "BLOCKED BY CONFIGURATION (MODEM_APN)");
        return;
      }

      char apnCmd[96];
      snprintf(apnCmd, sizeof(apnCmd), "AT+CGDCONT=1,\"IP\",\"%s\"", MODEM_APN);
      sendATAndWait(apnCmd, "OK", 1500);
      sendATAndWait("AT+CGACT=1,1", "OK", 4000);

      // Chờ cấp phát IP từ mạng (thử tối đa 5 lần)
      bool gotIp = false;
      for (int ipAttempt = 0; ipAttempt < 5; ipAttempt++) {
        serviceRealtimeTasks();
        delay(800);
        if (sendATAndWait("AT+CGPADDR=1", "OK", 1500, resp, sizeof(resp)) ||
            sendATAndWait("AT+CGPADDR", "OK", 1500, resp, sizeof(resp))) {
          const char* ipLine = strstr(resp, "+CGPADDR:");
          if (ipLine) {
            char parsedIp[24] = "";
            const char* comma = strchr(ipLine, ',');
            if (comma) {
              comma++;
              while (*comma == ' ' || *comma == '"') comma++;
              size_t idx = 0;
              while (*comma != '\0' && *comma != '"' && *comma != '\r' && *comma != '\n' && *comma != ',' && idx < sizeof(parsedIp) - 1) {
                parsedIp[idx++] = *comma++;
              }
              parsedIp[idx] = '\0';
            }
            if (parsedIp[0] != '\0' && strcmp(parsedIp, "0.0.0.0") != 0) {
              snprintf(modemIp, sizeof(modemIp), "%s", parsedIp);
              gotIp = true;
              break;
            }
          }
        }
      }
      if (!gotIp) {
        enterModemRetry("NO PDP IP");
        return;
      }

      // Cấu hình TLS cơ bản cho Firebase HTTPS REST trên A7680C
      sendATAndWait("AT+CSSLCFG=\"sslversion\",0,4", "OK", 800);
      sendATAndWait("AT+CSSLCFG=\"enableSNI\",0,1", "OK", 800);
      sendATAndWait("AT+CSSLCFG=\"authmode\",0,0", "OK", 800);

      modemErr[0] = '\0';
      modemState  = MODEM_ONLINE;
      break;
    }

    case MODEM_ONLINE: {
      if (!isFirebaseConfigComplete()) {
        snprintf(firebaseStat, sizeof(firebaseStat), "BLOCKED_BY_CONFIG");
        if (!configWarnPrinted) {
          Serial.println("[4G] BLOCKED BY CONFIGURATION — can dien trong gateway_config.h:");
          if (!isConfiguredValue(FIREBASE_DATABASE_URL)) Serial.println("  - FIREBASE_DATABASE_URL");
          if (!isConfiguredValue(FIREBASE_EMAIL))        Serial.println("  - FIREBASE_EMAIL");
          if (!isConfiguredValue(FIREBASE_PASSWORD))     Serial.println("  - FIREBASE_PASSWORD");
          configWarnPrinted = true;
        }
        return;
      }

      if (firebaseSignIn()) {
        modemState   = MODEM_FIREBASE_READY;
        lastUploadMs = 0; // Cho phép gửi bản tin /live đầu tiên ngay lập tức
      } else {
        enterModemRetry(modemErr[0] ? modemErr : "FIREBASE AUTH FAILED");
      }
      break;
    }

    case MODEM_FIREBASE_READY: {
      // Đơn giản hóa quản lý token: đăng nhập lại định kỳ trước khi idToken hết hạn 60 phút
      if ((now - tokenObtainedMs) >= FIREBASE_REAUTH_MS) {
        firebaseIdToken[0] = '\0';
        modemState = MODEM_ONLINE;
      }
      break;
    }

    case MODEM_RETRY: {
      if ((now - modemTimerMs) >= MODEM_RETRY_MS) {
        modemState = MODEM_INIT;
      }
      break;
    }
  }
}

// ============================================================================
// 6. SERIAL DEBUG NGẮN GỌN (MỖI 2 GIÂY)
// ============================================================================

void printDebug(unsigned long now) {
  if ((now - lastDebugMs) < DEBUG_INTERVAL_MS) {
    return;
  }
  lastDebugMs = now;

  Serial.println("\n========================================");
  Serial.printf("[G01] LoRa Pkts: N1=%lu | N2=%lu | Malformed=%lu\n",
                (unsigned long)n1.packetCount,
                (unsigned long)n2.packetCount,
                (unsigned long)loraMalformedCount);

  // SECTION 38: SERIAL DEBUG GATEWAY [SCORES]
  Serial.println("\n[SCORES]");
  Serial.printf("IntensityScore = %d\n", risk.intensityScore);
  Serial.printf("RainAccumScore = %d\n", risk.rain24Score);
  if (risk.rainScore >= 0.0f) Serial.printf("RainScore = %.1f\n", risk.rainScore);
  else Serial.println("RainScore = --");
  Serial.printf("SoilScore = %d\n", risk.soilScore);
  Serial.printf("TiltScore = %d\n", risk.tiltScore);
  Serial.printf("WaterScore = %d\n\n", risk.waterScore);
  Serial.printf("Risk = %.2f\n", risk.risk);
  Serial.printf("Level = %s\n", levelToLabel(risk.level));

  Serial.println("\nRAIN");
  if (n1.status != NODE_NEVER) {
    Serial.printf("Intensity = %.1f mm/h\n", n1.rainIntensityMmh);
    Serial.printf("Rain24h = %.2f mm\n", rain24hTotalMm);
    Serial.printf("IntensityScore = %d\n", risk.intensityScore);
    Serial.printf("Rain24Score = %d\n", risk.rain24Score);
    if (risk.rainScore >= 0.0f) Serial.printf("RainScore = %.1f\n", risk.rainScore);
    else Serial.println("RainScore = --");
  } else {
    Serial.println("Intensity = --\nRain24h = --\nIntensityScore = --\nRain24Score = --\nRainScore = --");
  }

  Serial.println("\nSOIL");
  if (n1.status != NODE_NEVER) {
    Serial.printf("ADC = %u\n", (unsigned)n1.soilAdc);
    Serial.printf("SoilScore = %d\n", risk.soilScore);
  } else {
    Serial.println("ADC = --\nSoilScore = --");
  }

  Serial.println("\nTILT");
  if (n1.status != NODE_NEVER && n1.tiltValid) {
    Serial.printf("Tilt = %.1f°\n", n1.tiltDeg);
    Serial.printf("TiltScore = %d\n", risk.tiltScore);
  } else {
    Serial.println("Tilt = INVALID\nTiltScore = --");
  }

  Serial.println("\nWATER");
  if (n2.status != NODE_NEVER && n2.sensorValid) {
    Serial.printf("Distance = %d mm\n", n2.distanceMm);
    Serial.printf("Level = %d mm\n", n2.waterLevelMm);
    if (risk.waterScore >= 0) Serial.printf("WaterScore = %d\n", risk.waterScore);
    else Serial.println("WaterScore = --");
    Serial.printf("WaterContribution = %.2f\n", risk.waterContrib);
  } else {
    Serial.println("Distance = INVALID\nLevel = INVALID\nWaterScore = --\nWaterContribution = --");
  }

  Serial.println("\nCONTRIBUTIONS");
  if (risk.valid) {
    Serial.printf("Rain 45%% = %.2f\n", risk.rainContrib);
    Serial.printf("Soil 25%% = %.2f\n", risk.soilContrib);
    Serial.printf("Tilt 15%% = %.2f\n", risk.tiltContrib);
    Serial.printf("Water 15%% = %.2f\n", risk.waterContrib);
    Serial.printf("\nRISK = %.2f\n", risk.risk);
  } else {
    Serial.println("Rain 45% = --\nSoil 25% = --\nTilt 15% = --\nWater 15% = --\n\nRISK = CHƯA ĐỦ DỮ LIỆU");
  }
  Serial.printf("LEVEL = %s (%s)\n", levelToLabel(risk.level), levelToRefWindow(risk.level));

  Serial.printf("\n4G: UART=%s | SIM=%s | NET=%s | CSQ=%d | IP=%s | Firebase=%s\n",
                uartOk ? "OK" : "FAIL",
                simReady ? "READY" : "--",
                netRegistered ? "OK" : "--",
                modemRssi,
                modemIp,
                firebaseStat);
  if (modemErr[0] != '\0') {
    Serial.printf("4G ERROR: %s\n", modemErr);
  }
  Serial.println("========================================");
}

// ============================================================================
// 7. SETUP & MAIN LOOP
// ============================================================================

void setup() {
  Serial.begin(115200);
  delay(100);

  pinMode(LED_GREEN_PIN,  OUTPUT);
  pinMode(LED_YELLOW_PIN, OUTPUT);
  pinMode(LED_RED_PIN,    OUTPUT);
  pinMode(BUZZER_PIN,     OUTPUT);
  digitalWrite(LED_GREEN_PIN,  LOW);
  digitalWrite(LED_YELLOW_PIN, LOW);
  digitalWrite(LED_RED_PIN,    LOW);
  digitalWrite(BUZZER_PIN,     LOW);

  Serial2.setRxBufferSize(512);
  Serial2.begin(E32_BAUD, SERIAL_8N1, E32_RX_PIN, E32_TX_PIN);

  Serial1.setRxBufferSize(2048);
  Serial1.begin(MODEM_BAUD, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);

  Serial.println("\n=== GATEWAY G01 (RISK ENGINE V2) BOOT ===");
  loadRain24FromNvs();

  Serial.printf("Config: APN=%s | ModemBaud=%ld | DB_URL=%s | EMAIL=%s | PASS=%s | SOIL_CAL=%s\n",
                isConfiguredValue(MODEM_APN) ? MODEM_APN : "NOT_CONFIGURED",
                MODEM_BAUD,
                isConfiguredValue(FIREBASE_DATABASE_URL) ? "configured" : "NOT_CONFIGURED",
                isConfiguredValue(FIREBASE_EMAIL) ? "configured" : "NOT_CONFIGURED",
                isConfiguredValue(FIREBASE_PASSWORD) ? "configured" : "NOT_CONFIGURED",
                SOIL_CAL_VALID ? "VALID" : "UNCALIBRATED");
}

void loop() {
  readLoRa();
  unsigned long now = millis();

  checkHourRoll(now);

  updateNodeStatus(now);
  calculateRisk();

  updateLedAndBuzzer(now);

  // Định kỳ ghi nhận lượng mưa 24h vào NVS nếu có xung mưa mới
  if (rain24Dirty && (now - lastRain24NvsSaveMs >= RAIN24_NVS_SAVE_INTERVAL_MS)) {
    saveRain24ToNvs();
  }

  serviceModem(now);
  now = millis();

  if (modemState == MODEM_FIREBASE_READY) {
    if (timeToUpload(now)) {
      uploadLiveData(now);
      now = millis();
    }

    serviceHistoryAndRain(now);
    now = millis();
  }

  printDebug(now);
}
