package com.example.floodwarning.model;

import com.google.firebase.database.DataSnapshot;

/**
 * Lớp chứa dữ liệu hiện hành đọc từ nhánh /live của Firebase Realtime Database.
 * Ánh xạ chính xác các trường dữ liệu được Gateway G01 gửi lên và Web Dashboard sử dụng.
 */
public class FloodData {

    // 1. Thông tin trạm Gateway G01 & Đánh giá nguy cơ
    public boolean gwOnline = false;
    public boolean gwCellular = false;
    public boolean gwValid = false;
    public Double riskScore = null;
    public String riskLevel = "CHUA_DU_DU_LIEU"; // "AN_TOAN", "CANH_BAO", "NGUY_HIEM"
    public long uptimeMs = 0;
    public long updatedAt = 0; // Timestamp ms đồng bộ từ Firebase máy chủ

    // 2. Trạm N01 (Mưa, Độ ẩm đất, Nghiêng ADXL345)
    public boolean n1Online = false;
    public String n1Status = "NEVER";
    public long n1AgeMs = 0;
    public Double rainIntensity = null;        // mm/h (cửa sổ 10 phút)
    public Double rainAccumulated = null;      // mm (phiên làm việc)
    public Long rainTips = null;               // Số lần lật gầu
    public Integer soilAdc = null;             // Giá trị ADC cảm biến đất
    public boolean soilCalibrated = false;     // Đã nạp bảng hiệu chuẩn đất
    public Double soilWetness = null;          // Chỉ số bão hòa đất tương đối (%)
    public Double tiltDeg = null;              // Độ nghiêng sườn dốc (độ)

    // 3. Trạm N02 (Mực nước siêu âm AJ-SR04M)
    public boolean n2Online = false;
    public String n2Status = "NEVER";
    public boolean n2SensorValid = false;      // Cảm biến siêu âm đo hợp lệ
    public long n2AgeMs = 0;
    public Integer waterLevelMm = null;        // Mực nước (mm)
    public Integer distanceMm = null;          // Khoảng cách tới mặt nước (mm)

    // 4. Điểm thành phần quy chuẩn (Scores 0 - 100)
    public Double scoreRain = null;
    public Double scoreSoil = null;
    public Double scoreTilt = null;
    public Double scoreWater = null;

    // Điểm đóng góp do Gateway tính và gửi trong /live/contributions.
    public Double contributionRain = null;
    public Double contributionSoil = null;
    public Double contributionTilt = null;
    public Double contributionWater = null;

    // Ngưỡng quá hạn dữ liệu Gateway (15 giây giống Web Dashboard)
    public static final long STALE_THRESHOLD_MS = 15000L;

    /**
     * Parse an toàn từ DataSnapshot của Firebase nhánh /live
     */
    public static FloodData fromSnapshot(DataSnapshot snapshot) {
        FloodData data = new FloodData();
        if (snapshot == null || !snapshot.exists()) {
            return data;
        }

        // --- GATEWAY ---
        DataSnapshot gwSnap = snapshot.child("gateway");
        if (gwSnap.exists()) {
            data.gwOnline = Boolean.TRUE.equals(gwSnap.child("online").getValue(Boolean.class));
            data.gwCellular = !Boolean.FALSE.equals(gwSnap.child("cellularConnected").getValue(Boolean.class));
            data.gwValid = Boolean.TRUE.equals(gwSnap.child("valid").getValue(Boolean.class));

            Object riskObj = gwSnap.child("risk").getValue();
            if (riskObj instanceof Number) {
                data.riskScore = ((Number) riskObj).doubleValue();
            }

            data.riskLevel = gwSnap.child("level").getValue(String.class);
            if (data.riskLevel == null) data.riskLevel = "CHUA_DU_DU_LIEU";

            Long up = gwSnap.child("uptimeMs").getValue(Long.class);
            if (up != null) data.uptimeMs = up;

            Long upd = gwSnap.child("updatedAt").getValue(Long.class);
            if (upd != null) data.updatedAt = upd;
        }

        // --- TRẠM N01 ---
        DataSnapshot n1Snap = snapshot.child("n1");
        if (n1Snap.exists()) {
            data.n1Online = Boolean.TRUE.equals(n1Snap.child("online").getValue(Boolean.class));
            data.n1Status = n1Snap.child("status").getValue(String.class);
            if (data.n1Status == null) data.n1Status = "NEVER";

            Long age = n1Snap.child("ageMs").getValue(Long.class);
            if (age != null) data.n1AgeMs = age;

            // Cường độ mưa
            Object intObj = n1Snap.child("rainIntensity").getValue();
            if (intObj instanceof Number) data.rainIntensity = ((Number) intObj).doubleValue();

            // Lượng mưa tích lũy (ưu tiên rainAccumulatedSession, dự phòng rainAccumulated)
            Object accObj = n1Snap.child("rainAccumulatedSession").getValue();
            if (!(accObj instanceof Number)) accObj = n1Snap.child("rainAccumulated").getValue();
            if (accObj instanceof Number) data.rainAccumulated = ((Number) accObj).doubleValue();

            // Số lần lật gầu
            Long tipsObj = n1Snap.child("rainTipsSession").getValue(Long.class);
            if (tipsObj == null) tipsObj = n1Snap.child("rainTips").getValue(Long.class);
            data.rainTips = tipsObj;

            // Độ ẩm đất
            Integer adc = n1Snap.child("soilAdc").getValue(Integer.class);
            if (adc != null) data.soilAdc = adc;
            data.soilCalibrated = Boolean.TRUE.equals(n1Snap.child("soilCalibrated").getValue(Boolean.class));

            Object wetObj = n1Snap.child("soilWetness").getValue();
            if (wetObj instanceof Number) data.soilWetness = ((Number) wetObj).doubleValue();

            // Góc nghiêng ADXL345
            Object tiltObj = n1Snap.child("tiltDeg").getValue();
            if (!(tiltObj instanceof Number)) tiltObj = n1Snap.child("tilt").getValue();
            if (tiltObj instanceof Number) data.tiltDeg = ((Number) tiltObj).doubleValue();
        }

        // --- TRẠM N02 ---
        DataSnapshot n2Snap = snapshot.child("n2");
        if (n2Snap.exists()) {
            data.n2Online = Boolean.TRUE.equals(n2Snap.child("online").getValue(Boolean.class));
            data.n2Status = n2Snap.child("status").getValue(String.class);
            if (data.n2Status == null) data.n2Status = "NEVER";
            data.n2SensorValid = Boolean.TRUE.equals(n2Snap.child("sensorValid").getValue(Boolean.class));

            Long age = n2Snap.child("ageMs").getValue(Long.class);
            if (age != null) data.n2AgeMs = age;

            Integer wl = n2Snap.child("waterLevelMm").getValue(Integer.class);
            if (wl == null) wl = n2Snap.child("waterLevel").getValue(Integer.class);
            data.waterLevelMm = wl;

            Integer dist = n2Snap.child("distanceMm").getValue(Integer.class);
            if (dist == null) dist = n2Snap.child("distance").getValue(Integer.class);
            data.distanceMm = dist;
        }

        // --- SCORES ---
        DataSnapshot scSnap = snapshot.child("scores");
        if (scSnap.exists()) {
            Object r = scSnap.child("rain").getValue();
            if (r instanceof Number) data.scoreRain = ((Number) r).doubleValue();

            Object s = scSnap.child("soil").getValue();
            if (s instanceof Number) data.scoreSoil = ((Number) s).doubleValue();

            Object t = scSnap.child("tilt").getValue();
            if (t instanceof Number) data.scoreTilt = ((Number) t).doubleValue();

            Object w = scSnap.child("water").getValue();
            if (w instanceof Number) data.scoreWater = ((Number) w).doubleValue();
        }

        DataSnapshot contributions = snapshot.child("contributions");
        data.contributionRain = readNumber(contributions.child("rain"));
        data.contributionSoil = readNumber(contributions.child("soil"));
        data.contributionTilt = readNumber(contributions.child("tilt"));
        data.contributionWater = readNumber(contributions.child("water"));
        return data;
    }

    private static Double readNumber(DataSnapshot snapshot) {
        Object value = snapshot.getValue();
        return value instanceof Number ? ((Number) value).doubleValue() : null;
    }

    /**
     * Kiểm tra dữ liệu Gateway có bị quá hạn (stale) không.
     */
    public boolean isStale(long nowMs) {
        if (updatedAt <= 0) return true;
        long age = nowMs - updatedAt;
        return age > STALE_THRESHOLD_MS;
    }

    /**
     * Kiểm tra hệ thống có đủ điều kiện hiển thị trạng thái bình thường hay không.
     */
    public boolean hasSufficientData(long nowMs) {
        return gwOnline && gwValid && !isStale(nowMs) && riskScore != null
                && riskScore >= 0 && riskScore <= 100
                && !"NEVER".equals(n1Status) && !"NEVER".equals(n2Status);
    }
}
