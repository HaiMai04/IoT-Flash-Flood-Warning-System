import sys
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

def calculate_rain_score(s_i, s_r24):
    return 0.40 * s_i + 0.60 * s_r24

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

def calculate_water_score(s_lvl, s_rate):
    return 0.60 * s_lvl + 0.40 * s_rate

def calculate_risk(rain_score, soil_score, tilt_score, water_score):
    return 0.45 * rain_score + 0.25 * soil_score + 0.15 * tilt_score + 0.15 * water_score

tests = [
    ("Test A (Mưa cực mạnh mới bắt đầu)", 100, 0, 0, 0, 0, 0),
    ("Test B (Mưa 24h lớn + Đất bão hòa)", 33, 100, 100, 0, 33, 33),
    ("Test C (Nhiều dấu hiệu xấu đồng thời)", 66, 100, 100, 66, 66, 66),
    ("Test D (Chỉ nước dâng nhanh)", 0, 0, 0, 0, 66, 100),
    ("Test E (Tất cả 100)", 100, 100, 100, 100, 100, 100),
    ("Test F (Tất cả 66)", 66, 66, 66, 66, 66, 66),
    ("Test G (Tất cả 33)", 33, 33, 33, 33, 33, 33),
]

print("=== VERIFICATION OF TESTS A - G ===")
for name, s_i, s_r24, s_soil, s_tilt, s_lvl, s_rate in tests:
    rain_score = calculate_rain_score(s_i, s_r24)
    water_score = calculate_water_score(s_lvl, s_rate)
    c_rain = 0.45 * rain_score
    c_soil = 0.25 * s_soil
    c_tilt = 0.15 * s_tilt
    c_water = 0.15 * water_score
    risk = c_rain + c_soil + c_tilt + c_water

    if risk < 40.0:
        level = "AN TOÀN"
    elif risk < 70.0:
        level = "CẢNH BÁO"
    else:
        level = "NGUY HIỂM"

    print(f"{name}:")
    print(f"  RainScore = {rain_score:.2f} (Contrib = {c_rain:.2f})")
    print(f"  WaterScore = {water_score:.2f} (Contrib = {c_water:.2f})")
    print(f"  SoilScore = {s_soil} (Contrib = {c_soil:.2f})")
    print(f"  TiltScore = {s_tilt} (Contrib = {c_tilt:.2f})")
    print(f"  Risk = {risk:.2f} -> {level}\n")
