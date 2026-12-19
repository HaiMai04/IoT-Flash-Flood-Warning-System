import sys
import math
sys.stdout.reconfigure(encoding='utf-8')

def get_intensity_score(i):
    if i < 10.0: return 0
    if i < 20.0: return 33
    if i < 40.0: return 66
    return 100

def get_rain24_score(r24):
    if r24 < 50.0: return 0
    if r24 < 100.0: return 33
    if r24 < 150.0: return 66
    return 100

def calc_rain_score(i_score, r24_score):
    return 0.40 * i_score + 0.60 * r24_score

def get_soil_score(adc):
    if adc >= 1700: return 0
    if adc >= 900:  return 33
    if adc >= 600:  return 66
    return 100

def get_tilt_score(tilt):
    if tilt < 0.5: return 0
    if tilt < 1.5: return 33
    if tilt < 3.0: return 66
    return 100

def get_water_level_score(h):
    if h < 100: return 0
    if h < 200: return 33
    if h < 300: return 66
    return 100

def get_rise_rate_score(r):
    if r <= 0: return 0
    if r < 5:  return 0
    if r < 20: return 33
    if r < 50: return 66
    return 100

def calc_water_score(lvl_score, rate_score):
    dyn = 0.60 * lvl_score + 0.40 * rate_score
    return max(float(lvl_score), dyn)

def calc_risk(i, r24, adc, tilt, h, r):
    s_i = get_intensity_score(i)
    s_r24 = get_rain24_score(r24)
    s_rain = calc_rain_score(s_i, s_r24)
    s_soil = get_soil_score(adc)
    s_tilt = get_tilt_score(tilt)
    s_lvl = get_water_level_score(h)
    s_rate = get_rise_rate_score(r)
    s_water = calc_water_score(s_lvl, s_rate)

    risk_base = 0.45 * s_rain + 0.25 * s_soil + 0.15 * s_tilt + 0.15 * s_water
    risk_final = risk_base
    reason = "NONE"

    # Rule A
    if s_i == 100:
        if risk_final < 40.0:
            risk_final = 40.0
            reason = "RULE_A_EXTREME_RAIN_INTENSITY"

    # Rule B
    if s_r24 >= 66 and s_soil >= 66:
        if risk_final < 40.0:
            risk_final = 40.0
            reason = "RULE_B_RAIN24_AND_SATURATED_SOIL"

    # Rule C
    if s_lvl >= 66 and s_rate == 100:
        if risk_final < 70.0:
            risk_final = 70.0
            reason = "RULE_C_WATER_LEVEL_AND_FAST_RISE"

    # Rule D
    if s_r24 == 100 and s_soil == 100 and (s_i >= 66 or s_tilt >= 66 or s_water >= 66.0):
        if risk_final < 70.0:
            risk_final = 70.0
            reason = "RULE_D_LANG_NU_SCENARIO"

    if risk_final < 40.0:
        level = "AN TOÀN"
    elif risk_final < 70.0:
        level = "CẢNH BÁO"
    else:
        level = "NGUY HIỂM"

    return {
        "s_i": s_i, "s_r24": s_r24, "s_rain": s_rain,
        "s_soil": s_soil, "s_tilt": s_tilt,
        "s_lvl": s_lvl, "s_rate": s_rate, "s_water": s_water,
        "base": round(risk_base, 2), "final": round(risk_final, 2),
        "reason": reason, "level": level
    }

test_cases = [
    ("TC01", 2, 15, 1800, 0.1, 20, 0),
    ("TC02", 45, 45, 1800, 0.1, 50, 0),
    ("TC03", 12, 170, 750, 0.1, 0, 0),
    ("TC04", 25, 120, 500, 0.1, 0, 0),
    ("TC05", 30, 180, 500, 2.0, 0, 0),
    ("TC06", 15, 70, 1800, 0.1, 220, 60),
    ("TC07", 0, 0, 1800, 0.0, 320, 0),
    ("TC08", 0, 0, 1800, 0.0, 250, -30),
]

print("=== TC01 - TC08 VERIFICATION ===")
for name, i, r24, adc, tilt, h, r in test_cases:
    res = calc_risk(i, r24, adc, tilt, h, r)
    print(f"{name}: Base={res['base']} | Final={res['final']} | Level={res['level']} | Reason={res['reason']} | Rain={res['s_rain']} | Water={res['s_water']}")

print("\n=== BOUNDARY CHECKS ===")
boundaries = [
    ("Intensity 9.9", get_intensity_score(9.9)),
    ("Intensity 10.0", get_intensity_score(10.0)),
    ("Intensity 19.9", get_intensity_score(19.9)),
    ("Intensity 20.0", get_intensity_score(20.0)),
    ("Intensity 39.9", get_intensity_score(39.9)),
    ("Intensity 40.0", get_intensity_score(40.0)),
    ("Rain24h 49.9", get_rain24_score(49.9)),
    ("Rain24h 50.0", get_rain24_score(50.0)),
    ("Rain24h 99.9", get_rain24_score(99.9)),
    ("Rain24h 100.0", get_rain24_score(100.0)),
    ("Rain24h 149.9", get_rain24_score(149.9)),
    ("Rain24h 150.0", get_rain24_score(150.0)),
    ("WaterLevel 99", get_water_level_score(99)),
    ("WaterLevel 100", get_water_level_score(100)),
    ("WaterLevel 199", get_water_level_score(199)),
    ("WaterLevel 200", get_water_level_score(200)),
    ("WaterLevel 299", get_water_level_score(299)),
    ("WaterLevel 300", get_water_level_score(300)),
    ("RiseRate 4.9", get_rise_rate_score(4.9)),
    ("RiseRate 5.0", get_rise_rate_score(5.0)),
    ("RiseRate 19.9", get_rise_rate_score(19.9)),
    ("RiseRate 20.0", get_rise_rate_score(20.0)),
    ("RiseRate 49.9", get_rise_rate_score(49.9)),
    ("RiseRate 50.0", get_rise_rate_score(50.0)),
    ("RiseRate -50", get_rise_rate_score(-50)),
]
for label, score in boundaries:
    print(f"{label} -> Score: {score}")
