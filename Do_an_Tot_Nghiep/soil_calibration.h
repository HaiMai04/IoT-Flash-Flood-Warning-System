#ifndef SOIL_CALIBRATION_H
#define SOIL_CALIBRATION_H

#include <Arduino.h>

// ============================================================================
// SOIL SENSOR CALIBRATION ARCHITECTURE — CAPACITIVE SOIL MOISTURE SENSOR V1.2
// Project: "Thiet ke he thong giam sat va canh bao lu quet dua tren IoT va WSN"
// Target : Node N01 — Upstream / Slope Monitoring Node
// ============================================================================
//
// [AUTHORITATIVE EMPIRICAL CALIBRATION DATA]
// Sensor model: Capacitive Soil Moisture Sensor v1.2 (analog output to GPIO35 ADC1)
// Soil sample : Approximately 500 g of prototype model soil.
//
// Measured experimental values:
//   - Sensor in air                                         : ADC ~ 2470 (diagnostic only)
//   - Sensor immersed directly in water                    : ADC ~ 1000 (diagnostic only)
//   - Sensor inserted into normal soil (unwatered/baseline) : ADC ~ 2100 (SOIL_ADC_BASELINE_REF)
//   - After ~50 - 100 mL water                             : ADC ~ 1100
//   - After ~200 mL water (reading stabilized)             : ADC ~  650
//   - Fully saturated soil (water retained on surface)     : ADC ~  530 (SOIL_ADC_SAT_REF)
//
// [PHYSICAL BEHAVIOR & INTERPRETATION]
// 1. The sensor response depends strongly on the physical proximity of water application
//    relative to the probe plates. Water applied near the probe causes faster and larger
//    ADC drop.
// 2. Therefore, this sensor is strictly treated as a LOCAL SOIL WETTING SENSOR, NOT as a
//    precise volumetric water-content (VWC) instrument.
// 3. Terminology: "Chi so uot hoa tuong doi cua dat" (Relative Soil Wetting Index / soilWettingPercent).
//    Do NOT label as VWC or absolute soil moisture %.
// 4. Sensor Placement Assumptions:
//    - Sensor must remain at fixed position and fixed insertion depth.
//    - Soil type and compaction must remain consistent.
//    - In test/demo runs, water should be distributed over the slope model, not poured
//      directly onto the probe plates.
//
// [PROTOTYPE / DEMO SOIL SCORE THRESHOLDS (3 LEVELS: 0 / 50 / 100)]
//   ADC >= 1500          => SoilScore = 0   (SOIL_STATE_NORMAL: Trang thai nen / Binh thuong)
//   800 <= ADC < 1500    => SoilScore = 50  (SOIL_STATE_WETTING: Canh bao / Bat dau uot hoa)
//   ADC < 800            => SoilScore = 100 (SOIL_STATE_SATURATED: Nguy hiem / Bao hoa)
//
//   *NOTE*: Prototype/demo thresholds only. Field deployment requires site-specific calibration.
//
// [HYSTERESIS THRESHOLDS (DRYING / RECOVERY)]
//   Wetting transitions: 1500, 800
//   Drying transitions : 1600, 900
//   Example: To transition from Score 100 back to Score 50, ADC must rise >= 900
//   for at least SOIL_STATE_CONFIRM_MS (3000 ms) before state changes.
// ============================================================================

// Diagnostic Reference Points (diagnostic only, NOT endpoints for soil calibration)
constexpr uint16_t SOIL_ADC_AIR_DIAG             = 2470;
constexpr uint16_t SOIL_ADC_WATER_DIAG           = 1000;

// Empirical Calibration Endpoints in Model Soil
constexpr uint16_t SOIL_ADC_BASELINE_REF         = 2100; // Normal unwatered soil (0% wetting)
constexpr uint16_t SOIL_ADC_SAT_REF              = 530;  // Fully saturated soil (100% wetting)

// Wetting Thresholds (ADC falling as soil gets wetter)
constexpr uint16_t SOIL_ADC_WET_TH_0_TO_50       = 1500;
constexpr uint16_t SOIL_ADC_WET_TH_50_TO_100     = 800;

// Drying Recovery Thresholds with Hysteresis (ADC rising as soil dries/drains)
constexpr uint16_t SOIL_ADC_DRY_TH_100_TO_50     = 900;
constexpr uint16_t SOIL_ADC_DRY_TH_50_TO_0       = 1600;

// Confirmation stability time window (non-blocking)
constexpr unsigned long SOIL_STATE_CONFIRM_MS    = 200UL;

// Calibration Active Flag (reported in LoRa packet as C = 1)
#define SOIL_CALIBRATION_AVAILABLE 1

// Soil Wetting State Classification
enum SoilWettingState : uint8_t {
  SOIL_STATE_NORMAL        = 0,   // Trang thai nen / Binh thuong (Score 0)
  SOIL_STATE_WETTING       = 1,   // Canh bao / Bat dau uot hoa (Score 50)
  SOIL_STATE_SATURATED     = 2    // Nguy hiem / Bao hoa (Score 100)
};

/**
 * @brief Calculate Relative Soil Wetting Index (%) for display & telemetry.
 *        Formula: wetting = (BASELINE - ADC) / (BASELINE - SAT)
 *        Constrained strictly to [0.0%, 100.0%].
 *        If ADC >= 2100 -> 0%
 *        If ADC <= 530  -> 100%
 */
inline float computeSoilWettingPercent(uint16_t filteredAdc) {
  if (SOIL_ADC_BASELINE_REF <= SOIL_ADC_SAT_REF) {
    return 0.0f;
  }
  float wetting = (float)(SOIL_ADC_BASELINE_REF - (int)filteredAdc) /
                  (float)(SOIL_ADC_BASELINE_REF - SOIL_ADC_SAT_REF);
  if (wetting < 0.0f) wetting = 0.0f;
  if (wetting > 1.0f) wetting = 1.0f;
  return wetting * 100.0f;
}

/**
 * @brief Evaluates candidate SoilScore directly from filtered ADC using empirical bands & hysteresis.
 *        Prototype/demo thresholds only. Field deployment requires site-specific calibration.
 * @param adc Filtered ADC value
 * @param currentScore Current active SoilScore (0, 50, 100)
 * @return Candidate SoilScore (0, 50, 100)
 */
inline uint8_t evaluateTargetScore(uint16_t adc, uint8_t currentScore) {
  switch (currentScore) {
    case 0:
      if (adc < SOIL_ADC_WET_TH_50_TO_100) return 100;
      if (adc < SOIL_ADC_WET_TH_0_TO_50)   return 50;
      return 0;

    case 50:
      if (adc < SOIL_ADC_WET_TH_50_TO_100) return 100;
      if (adc >= SOIL_ADC_DRY_TH_50_TO_0)  return 0;
      return 50;

    case 100:
    default:
      if (adc >= SOIL_ADC_DRY_TH_50_TO_0)   return 0;
      if (adc >= SOIL_ADC_DRY_TH_100_TO_50) return 50;
      return 100;
  }
}

/**
 * @brief Returns human-readable state label for Serial debug output.
 */
inline const char* getSoilStateStr(uint8_t score) {
  switch (score) {
    case 0:   return "BINH_THUONG";
    case 50:  return "CANH_BAO_UOT";
    case 100: return "NGUY_HIEM_BAO_HOA";
    default:  return "KHONG_XAC_DINH";
  }
}

/**
 * @brief Maps score to SoilWettingState enum.
 */
inline SoilWettingState getSoilState(uint8_t score) {
  switch (score) {
    case 0:   return SOIL_STATE_NORMAL;
    case 50:  return SOIL_STATE_WETTING;
    case 100: return SOIL_STATE_SATURATED;
    default:  return SOIL_STATE_NORMAL;
  }
}

#endif // SOIL_CALIBRATION_H
