import { initializeApp } from "firebase/app";
import {
  getDatabase,
  ref,
  onValue,
  query,
  orderByChild,
  limitToLast
} from "firebase/database";

// ============================================================================
// CẤU HÌNH FIREBASE ĐÃ ĐĂNG KÝ CHO ỨNG DỤNG WEB (PROJECT: flood-warning-64203)
// QUAN TRỌNG:
//   Sau khi khởi tạo Realtime Database trong Firebase Console, điền chính xác
//   giá trị URL cơ sở dữ liệu vào trường databaseURL bên dưới.
//   KHÔNG tự suy đoán tên miền hoặc vùng máy chủ.
// ============================================================================
const firebaseConfig = {
  apiKey: "AIzaSyCtBIfgZwgjHDUryQItxaKwS0_vGeRVYJs",
  authDomain: "flood-warning-64203.firebaseapp.com",
  databaseURL: "https://flood-warning-64203-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "flood-warning-64203",
  storageBucket: "flood-warning-64203.firebasestorage.app",
  messagingSenderId: "276317648768",
  appId: "1:276317648768:web:001df8148fe22664db3365",
  measurementId: "G-LJQ4FRX545"
};

// Ngưỡng phát hiện bản tin Gateway quá hạn cập nhật trên đám mây (15 giây)
const GATEWAY_STALE_THRESHOLD_MS = 15000;

// Tham chiếu phần tử giao diện
const dom = {
  lastUpdatedText: document.getElementById("last-updated-text"),
  dataAgeText: document.getElementById("data-age-text"),

  statusN01: document.getElementById("status-n01"),
  ageN01: document.getElementById("age-n01"),
  statusN02: document.getElementById("status-n02"),
  ageN02: document.getElementById("age-n02"),
  statusG01: document.getElementById("status-g01"),
  uptimeG01: document.getElementById("uptime-g01"),
  status4G: document.getElementById("status-4g"),
  statusFirebase: document.getElementById("status-firebase"),
  firebaseSyncNote: document.getElementById("firebase-sync-note"),

  setupBanner: document.getElementById("setup-banner"),
  setupBannerMessage: document.getElementById("setup-banner-message"),
  staleBanner: document.getElementById("stale-banner"),
  staleBannerText: document.getElementById("stale-banner-text"),

  mainRiskPanel: document.getElementById("main-risk-panel"),
  riskScoreValue: document.getElementById("risk-score-value"),
  riskLevelBadge: document.getElementById("risk-level-badge"),
  timeWindowPrimary: document.getElementById("time-window-primary"),
  timeWindowSecondary: document.getElementById("time-window-secondary"),
  timeWindowAction: document.getElementById("time-window-action"),

  rainIntensity: document.getElementById("rain-intensity"),
  rainAccumulated: document.getElementById("rain-accumulated"),
  rainTips: document.getElementById("rain-tips"),
  rainScore: document.getElementById("rain-score"),
  rainContribution: document.getElementById("rain-contribution"),

  soilAdc: document.getElementById("soil-adc"),
  soilWetness: document.getElementById("soil-wetness"),
  soilScore: document.getElementById("soil-score"),
  soilContribution: document.getElementById("soil-contribution"),

  tiltDeg: document.getElementById("tilt-deg"),
  tiltScore: document.getElementById("tilt-score"),
  tiltContribution: document.getElementById("tilt-contribution"),

  waterLevel: document.getElementById("water-level"),
  waterDistance: document.getElementById("water-distance"),
  waterScore: document.getElementById("water-score"),
  waterContribution: document.getElementById("water-contribution"),

  contribRowRain: document.getElementById("contrib-row-rain"),
  contribRowSoil: document.getElementById("contrib-row-soil"),
  contribRowTilt: document.getElementById("contrib-row-tilt"),
  contribRowWater: document.getElementById("contrib-row-water"),
  contribRowTotal: document.getElementById("contrib-row-total"),

  historyTbody: document.getElementById("history-tbody")
};

const sensorStatusPills = document.querySelectorAll("[data-sensor-station]");
const contributionFreshness = document.querySelector(".contribution-freshness");
const contributionRows = [dom.contribRowRain, dom.contribRowSoil, dom.contribRowTilt, dom.contribRowWater];
const liveDisplayDefaults = [
  dom.lastUpdatedText, dom.dataAgeText, dom.ageN01, dom.ageN02, dom.uptimeG01,
  dom.rainIntensity, dom.rainAccumulated, dom.rainTips, dom.rainScore, dom.rainContribution,
  dom.soilAdc, dom.soilWetness, dom.soilScore, dom.soilContribution,
  dom.tiltDeg, dom.tiltScore, dom.tiltContribution,
  dom.waterLevel, dom.waterDistance, dom.waterScore, dom.waterContribution,
  ...contributionRows, dom.contribRowTotal
].map((field) => [field, field.textContent]);

const historyBadges = new Map([
  ["ONLINE", ["ONLINE", "safe"]],
  ["OFFLINE", ["OFFLINE", "danger"]],
  ["AN_TOAN", ["SAFE", "safe"]],
  ["CANH_BAO", ["WARNING", "warning"]],
  ["NGUY_HIEM", ["DANGER", "danger"]],
  ["SAFE", ["SAFE", "safe"]],
  ["WARNING", ["WARNING", "warning"]],
  ["DANGER", ["DANGER", "danger"]]
]);

let serverTimeOffsetMs = 0;
let firebaseConnected = false;
let latestLiveSnapshot = null;
let unsubscribeLive = null;
let unsubscribeHistory = null;

function isDatabaseUrlConfigured(url) {
  return (
    typeof url === "string" &&
    url.startsWith("https://") &&
    !url.includes("EXACT_URL_FROM_FIREBASE") &&
    !url.includes("CONFIGURE_")
  );
}

function setPill(el, text, colorKey) {
  el.textContent = text;
  el.className = `status-pill status-${colorKey}`;
}

function renderSensorStatuses(isCached, hasN2Valid) {
  for (const pill of sensorStatusPills) {
    const station = pill.dataset.sensorStation === "n01" ? dom.statusN01 : dom.statusN02;
    if (isCached && !station.classList.contains("status-gray")) {
      setPill(pill, "CHẬM CẬP NHẬT", "yellow");
    } else if (station === dom.statusN02 && station.classList.contains("status-green") && !hasN2Valid) {
      setPill(pill, "CHƯA HỢP LỆ", "yellow");
    } else {
      pill.textContent = station.textContent;
      pill.className = station.className;
    }
  }
}

function setRiskAppearance(label, colorKey) {
  dom.mainRiskPanel.className = `main-status-panel panel-${colorKey}`;
  if (dom.riskLevelBadge.textContent !== label) {
    dom.riskLevelBadge.textContent = label;
  }
  dom.riskLevelBadge.className = `level-badge badge-${colorKey}`;
}

function setRiskGauge(value) {
  const progress = Number.isFinite(value) ? Math.min(100, Math.max(0, value)) : 0;
  dom.mainRiskPanel.style.setProperty("--risk-progress", progress);
  dom.mainRiskPanel.style.setProperty("--risk-progress-visible", progress > 0 ? "1" : "0");
}

function setContribution(el, value) {
  el.textContent = formatVietnameseNumber(value, 2);
  const progress = Number.isFinite(value) ? Math.min(100, Math.max(0, value)) : 0;
  el.parentElement.style.setProperty("--contribution-progress", `${progress}%`);
}

function formatVietnameseNumber(num, decimals) {
  if (typeof num !== "number" || !Number.isFinite(num)) return "--";
  return num.toFixed(decimals).replace(".", ",");
}

function formatExactRiskDisplay(num) {
  if (typeof num !== "number" || !Number.isFinite(num)) return "--";
  const roundedHundredths = Math.round(num * 100);
  if (roundedHundredths % 100 === 0) {
    return String(roundedHundredths / 100);
  }
  if (roundedHundredths % 10 === 0) {
    return (roundedHundredths / 100).toFixed(1).replace(".", ",");
  }
  return (roundedHundredths / 100).toFixed(2).replace(".", ",");
}

function formatAgeVi(ageMs) {
  if (typeof ageMs !== "number" || !Number.isFinite(ageMs) || ageMs < 0) return "--";
  const sec = Math.floor(ageMs / 1000);
  if (sec < 60) return `Cách đây ${sec} giây`;
  const min = Math.floor(sec / 60);
  const remSec = sec % 60;
  if (min < 60) return `Cách đây ${min} phút ${remSec} giây`;
  const hours = Math.floor(min / 60);
  const remMin = min % 60;
  return `Cách đây ${hours} giờ ${remMin} phút`;
}

function formatDurationVi(uptimeMs) {
  if (typeof uptimeMs !== "number" || !Number.isFinite(uptimeMs) || uptimeMs < 0) return "--";
  const totalSec = Math.floor(uptimeMs / 1000);
  const h = Math.floor(totalSec / 3600);
  const m = Math.floor((totalSec % 3600) / 60);
  const s = totalSec % 60;
  if (h > 0) return `Hoạt động ${h}g ${m}p`;
  if (m > 0) return `Hoạt động ${m}p ${s}s`;
  return `Hoạt động ${s}s`;
}

function formatTimestampVi(tsMs) {
  if (typeof tsMs !== "number" || !Number.isFinite(tsMs) || tsMs <= 0) {
    return "Chưa xác định";
  }
  const d = new Date(tsMs);
  const pad = (n) => String(n).padStart(2, "0");
  return `${pad(d.getDate())}/${pad(d.getMonth() + 1)}/${d.getFullYear()} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

function mapEventTypeVi(eventType, kind) {
  if (eventType === "LEVEL_CHANGE") return "Chuyển mức cảnh báo";
  if (eventType === "NODE_STATUS") return "Trạng thái trạm đo";
  if (eventType === "RAIN_TIP") return "Bản ghi đo mưa";
  if (kind === "SNAPSHOT" || eventType === "PERIODIC") return "Mẫu định kỳ";
  return "Sự kiện hệ thống";
}

function resolveTimeWindowDisplay(exactTotal, levelCode) {
  if (levelCode === "AN_TOAN") {
    return {
      primary: "Chưa ghi nhận nguy cơ gần",
      secondary: "Trạng thái nền ổn định theo ngưỡng thử nghiệm.",
      action: "Chưa ghi nhận dấu hiệu nguy cơ đáng kể trong thời gian gần."
    };
  }
  if (levelCode === "CANH_BAO") {
    if (typeof exactTotal === "number" && exactTotal >= 55) {
      return {
        primary: "Nguy cơ đang tăng",
        secondary: "Khoảng tham chiếu: 2–4 giờ",
        action: "Theo dõi sát các chỉ số mưa, trạng thái đất và mực nước."
      };
    }
    return {
      primary: "Nguy cơ có xu hướng tăng",
      secondary: "Khoảng tham chiếu: 4–6 giờ",
      action: "Tăng cường theo dõi các thông số."
    };
  }
  if (levelCode === "NGUY_HIEM") {
    return {
      primary: "Nguy cơ cao",
      secondary: "Khoảng tham chiếu: trong khoảng ≤ 2 giờ",
      action: "Cần tăng cường cảnh giác và kiểm tra hiện trường."
    };
  }
  return {
    primary: "CHƯA ĐỦ DỮ LIỆU",
    secondary: "Cần đủ dữ liệu hợp lệ từ Trạm N01 và Trạm N02.",
    action: "Kiểm tra kết nối và cảm biến của các trạm đo."
  };
}

function renderInsufficientRiskPanel(reasonText) {
  setRiskAppearance("CHƯA ĐỦ DỮ LIỆU", "gray");
  dom.riskScoreValue.textContent = "--";
  setRiskGauge(null);
  dom.timeWindowPrimary.textContent = "CHƯA ĐỦ DỮ LIỆU";
  dom.timeWindowSecondary.textContent =
    reasonText || "Cần đủ dữ liệu hợp lệ từ Trạm N01 và Trạm N02.";
  if (dom.timeWindowAction) {
    dom.timeWindowAction.textContent = "Kiểm tra kết nối và cảm biến của các trạm đo.";
  }
}

function renderLiveState() {
  if (!latestLiveSnapshot || typeof latestLiveSnapshot !== "object") {
    setPill(dom.statusN01, "CHƯA NHẬN", "gray");
    setPill(dom.statusN02, "CHƯA NHẬN", "gray");
    setPill(dom.statusG01, "OFFLINE", "red");
    setPill(dom.status4G, "OFFLINE", "red");
    setPill(
      dom.statusFirebase,
      firebaseConnected ? "ONLINE" : "CHẬM CẬP NHẬT",
      firebaseConnected ? "green" : "yellow"
    );
    dom.firebaseSyncNote.textContent = firebaseConnected
      ? "Chưa có bản ghi /live"
      : "Đang chờ kết nối";
    for (const [field, initialText] of liveDisplayDefaults) {
      field.textContent = initialText;
    }
    for (const row of contributionRows) {
      row.parentElement.style.removeProperty("--contribution-progress");
    }
    dom.staleBanner.hidden = true;
    contributionFreshness.hidden = true;
    renderSensorStatuses(false, false);
    renderInsufficientRiskPanel("Chưa nhận được gói dữ liệu từ Gateway G01 trên Firebase.");
    return;
  }

  const gw = latestLiveSnapshot.gateway || {};
  const n1 = latestLiveSnapshot.n1 || {};
  const n2 = latestLiveSnapshot.n2 || {};
  const scores = latestLiveSnapshot.scores || {};
  const contribs = latestLiveSnapshot.contributions || {};

  const estServerNow = Date.now() + serverTimeOffsetMs;
  const updatedAt = typeof gw.updatedAt === "number" ? gw.updatedAt : 0;
  const gatewayAgeMs = updatedAt > 0 ? Math.max(0, estServerNow - updatedAt) : Infinity;
  const isGatewayStale = gatewayAgeMs > GATEWAY_STALE_THRESHOLD_MS;

  dom.lastUpdatedText.textContent = updatedAt > 0 ? formatTimestampVi(updatedAt) : "Chưa xác định";
  dom.dataAgeText.textContent = Number.isFinite(gatewayAgeMs) ? formatAgeVi(gatewayAgeMs) : "--";

  // Đánh dấu bản ghi lưu đệm khi bảng điều hành không còn nhận được cập nhật.
  const isCachedDisplay = isGatewayStale || !firebaseConnected;
  dom.staleBanner.hidden = !isCachedDisplay;
  contributionFreshness.hidden = !isCachedDisplay;
  if (isCachedDisplay) {
    const source = isGatewayStale
      ? "Bản tin gần nhất từ Gateway G01 đã cũ."
      : "Kết nối Firebase bị gián đoạn.";
    dom.staleBannerText.textContent =
      `${source} Hệ thống tạm dừng kết luận mức cảnh báo. Các chỉ số bên dưới là bản ghi cuối.`;
  }

  // 1. Trạng thái kết nối hệ thống (Header)
  if (!isGatewayStale && gw.online === true) {
    setPill(dom.statusG01, "ONLINE", "green");
    setPill(dom.status4G, gw.cellularConnected !== false ? "ONLINE" : "OFFLINE", gw.cellularConnected !== false ? "green" : "red");
  } else {
    setPill(dom.statusG01, "OFFLINE", "red");
    setPill(dom.status4G, "OFFLINE", "red");
  }
  dom.uptimeG01.textContent = formatDurationVi(gw.uptimeMs);

  if (firebaseConnected && !isGatewayStale) {
    setPill(dom.statusFirebase, "ONLINE", "green");
    dom.firebaseSyncNote.textContent = "Thời gian thực";
  } else {
    setPill(dom.statusFirebase, "CHẬM CẬP NHẬT", "yellow");
    dom.firebaseSyncNote.textContent = firebaseConnected ? "Gateway quá hạn" : "Mất kết nối mạng";
  }

  // Trạm N01
  if (n1.status === "NEVER") {
    setPill(dom.statusN01, "CHƯA NHẬN", "gray");
    dom.ageN01.textContent = "Chưa có gói LoRa";
  } else if (!isGatewayStale && n1.online === true) {
    setPill(dom.statusN01, "ONLINE", "green");
    dom.ageN01.textContent = typeof n1.ageMs === "number" ? `Độ trễ LoRa: ${n1.ageMs} ms` : "Đang nhận";
  } else {
    setPill(dom.statusN01, "OFFLINE", "red");
    dom.ageN01.textContent = typeof n1.ageMs === "number" ? formatAgeVi(n1.ageMs) : "Quá hạn gói tin";
  }

  // Trạm N02
  if (n2.status === "NEVER") {
    setPill(dom.statusN02, "CHƯA NHẬN", "gray");
    dom.ageN02.textContent = "Chưa có gói LoRa";
  } else if (!isGatewayStale && n2.online === true) {
    setPill(dom.statusN02, "ONLINE", "green");
    dom.ageN02.textContent = typeof n2.ageMs === "number" ? `Độ trễ LoRa: ${n2.ageMs} ms` : "Đang nhận";
  } else {
    setPill(dom.statusN02, "OFFLINE", "red");
    dom.ageN02.textContent = typeof n2.ageMs === "number" ? formatAgeVi(n2.ageMs) : "Quá hạn gói tin";
  }

  // 2. Thẻ cảm biến 1: MƯA (Risk Engine V2)
  const hasN1Telemetry = n1.status !== "NEVER";
  dom.rainIntensity.textContent =
    hasN1Telemetry && typeof n1.rainIntensity === "number"
      ? `${formatVietnameseNumber(n1.rainIntensity, 1)} mm/h`
      : "-- mm/h";

  const rainAccSessionVal = (typeof n1.rainAccumulatedSession === "number")
    ? n1.rainAccumulatedSession
    : (typeof n1.rainAccumulated === "number" ? n1.rainAccumulated : null);
  dom.rainAccumulated.textContent =
    typeof rainAccSessionVal === "number"
      ? `${formatVietnameseNumber(rainAccSessionVal, 2)} mm`
      : "-- mm";

  const rainTipsSessionVal = (typeof n1.rainTipsSession === "number")
    ? n1.rainTipsSession
    : (typeof n1.rainTips === "number" ? n1.rainTips : null);
  dom.rainTips.textContent =
    typeof rainTipsSessionVal === "number" ? String(rainTipsSessionVal) : "--";

  dom.rainScore.textContent =
    typeof scores.rain === "number" ? `${formatVietnameseNumber(scores.rain, 1)} / 100` : "--";
  dom.rainContribution.textContent =
    typeof contribs.rain === "number" ? formatVietnameseNumber(contribs.rain, 2) : "--";

  // 3. Thẻ cảm biến 2: ĐỘ ẨM ĐẤT
  dom.soilAdc.textContent =
    hasN1Telemetry && typeof n1.soilAdc === "number" ? String(n1.soilAdc) : "--";

  if (!hasN1Telemetry) {
    dom.soilWetness.textContent = "CHƯA NHẬN DỮ LIỆU";
    dom.soilScore.textContent = "--";
    dom.soilContribution.textContent = "--";
  } else if (n1.soilCalibrated !== true || typeof n1.soilWetness !== "number") {
    dom.soilWetness.textContent = "CHƯA HIỆU CHUẨN";
    dom.soilScore.textContent = typeof scores.soil === "number" ? `${scores.soil} / 100` : "CHƯA HIỆU CHUẨN";
    dom.soilContribution.textContent = typeof contribs.soil === "number" ? formatVietnameseNumber(contribs.soil, 2) : "CHƯA HIỆU CHUẨN";
  } else {
    dom.soilWetness.textContent = `${formatVietnameseNumber(n1.soilWetness, 1)} %`;
    dom.soilScore.textContent =
      typeof scores.soil === "number" ? `${scores.soil} / 100` : "--";
    dom.soilContribution.textContent =
      typeof contribs.soil === "number" ? formatVietnameseNumber(contribs.soil, 2) : "--";
  }

  // 4. Thẻ cảm biến 3: BIẾN DẠNG SƯỜN
  dom.tiltDeg.textContent =
    hasN1Telemetry && typeof n1.tiltDeg === "number"
      ? `${formatVietnameseNumber(n1.tiltDeg, 2)} °`
      : "-- °";
  dom.tiltScore.textContent =
    typeof scores.tilt === "number" ? `${scores.tilt} / 100` : "--";
  dom.tiltContribution.textContent =
    typeof contribs.tilt === "number" ? formatVietnameseNumber(contribs.tilt, 2) : "--";

  // 5. Thẻ cảm biến 4: MỰC NƯỚC THƯỢNG LƯU (Risk Engine V2)
  const hasN2Valid = n2.status !== "NEVER" && n2.sensorValid === true;
  renderSensorStatuses(isCachedDisplay, hasN2Valid);
  dom.waterLevel.textContent =
    hasN2Valid && typeof n2.waterLevelMm === "number" ? `${n2.waterLevelMm} mm` : "-- mm";

  dom.waterDistance.textContent =
    hasN2Valid && typeof n2.distanceMm === "number" ? `${n2.distanceMm} mm` : "-- mm";

  dom.waterScore.textContent =
    typeof scores.water === "number" ? `${scores.water} / 100` : "--";
  dom.waterContribution.textContent =
    typeof contribs.water === "number" ? formatVietnameseNumber(contribs.water, 2) : "--";

  // 6. Bảng tổng hợp đóng góp & Khu vực Điểm nguy cơ chính
  const allContribsValid =
    gw.valid === true &&
    typeof contribs.rain === "number" &&
    typeof contribs.soil === "number" &&
    typeof contribs.tilt === "number" &&
    typeof contribs.water === "number";

  if (!allContribsValid || isGatewayStale) {
    setContribution(dom.contribRowRain, typeof scores.rain === "number" ? 0.45 * scores.rain : null);
    setContribution(dom.contribRowSoil, typeof scores.soil === "number" ? 0.25 * scores.soil : null);
    setContribution(dom.contribRowTilt, typeof scores.tilt === "number" ? 0.15 * scores.tilt : null);
    setContribution(dom.contribRowWater, typeof scores.water === "number" ? 0.15 * scores.water : null);
    dom.contribRowTotal.textContent = "CHƯA ĐỦ DỮ LIỆU";

    let reason = "Thiếu dữ liệu hợp lệ từ Trạm N01 hoặc Trạm N02.";
    if (isGatewayStale) {
      reason = "Mất cập nhật thời gian thực từ Gateway G01 — tạm ngừng kết luận mức cảnh báo.";
    } else if (!firebaseConnected) {
      reason = "Mất cập nhật thời gian thực từ Firebase.";
    }
    renderInsufficientRiskPanel(reason);
    return;
  }

  // Điểm nguy cơ từ Gateway G01 (công thức trọng số duy nhất)
  const exactTotal = (typeof gw.risk === "number")
    ? gw.risk
    : (Math.round((contribs.rain + contribs.soil + contribs.tilt + contribs.water) * 100) / 100);

  setContribution(dom.contribRowRain, contribs.rain);
  setContribution(dom.contribRowSoil, contribs.soil);
  setContribution(dom.contribRowTilt, contribs.tilt);
  setContribution(dom.contribRowWater, contribs.water);
  if (!firebaseConnected) {
    dom.contribRowTotal.textContent = "CHƯA ĐỦ DỮ LIỆU";
    renderInsufficientRiskPanel("Mất cập nhật thời gian thực từ Firebase.");
    return;
  }

  dom.contribRowTotal.textContent = formatVietnameseNumber(exactTotal, 2);
  setRiskGauge(exactTotal);

  dom.riskScoreValue.textContent = formatExactRiskDisplay(exactTotal);

  let levelCode = gw.level;
  if (levelCode !== "AN_TOAN" && levelCode !== "CANH_BAO" && levelCode !== "NGUY_HIEM") {
    if (exactTotal < 40) levelCode = "AN_TOAN";
    else if (exactTotal < 70) levelCode = "CANH_BAO";
    else levelCode = "NGUY_HIEM";
  }

  if (levelCode === "AN_TOAN") {
    setRiskAppearance("AN TOÀN", "green");
  } else if (levelCode === "CANH_BAO") {
    setRiskAppearance("CẢNH BÁO", "yellow");
  } else {
    setRiskAppearance("NGUY HIỂM", "red");
  }

  const winInfo = resolveTimeWindowDisplay(exactTotal, levelCode);
  dom.timeWindowPrimary.textContent = winInfo.primary;
  dom.timeWindowSecondary.textContent = winInfo.secondary;
  if (dom.timeWindowAction) {
    dom.timeWindowAction.textContent = winInfo.action;
  }
}

function renderHistorySnapshot(val) {
  dom.historyTbody.innerHTML = "";
  if (!val || typeof val !== "object") {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 4;
    td.className = "empty-cell";
    td.textContent = "Chưa có bản ghi lịch sử chuyển mức cảnh báo hoặc kết nối.";
    tr.appendChild(td);
    dom.historyTbody.appendChild(tr);
    return;
  }

  const entries = Object.values(val)
    .filter((item) => item && typeof item === "object")
    .sort((a, b) => {
      const tsA = a.timestamp || a.createdAt || 0;
      const tsB = b.timestamp || b.createdAt || 0;
      return tsB - tsA; // Mới nhất lên trên đầu
    });

  if (entries.length === 0) {
    const tr = document.createElement("tr");
    const td = document.createElement("td");
    td.colSpan = 4;
    td.className = "empty-cell";
    td.textContent = "Chưa có bản ghi lịch sử chuyển mức cảnh báo hoặc kết nối.";
    tr.appendChild(td);
    dom.historyTbody.appendChild(tr);
    return;
  }

  for (const item of entries) {
    const tr = document.createElement("tr");

    const tdTime = document.createElement("td");
    const ts = item.timestamp || item.createdAt || 0;
    tdTime.textContent = formatTimestampVi(ts);

    const tdType = document.createElement("td");
    const event = document.createElement("div");
    event.className = "history-event";
    const eventLabel = document.createElement("span");
    eventLabel.textContent = mapEventTypeVi(item.eventType, item.kind);
    event.appendChild(eventLabel);

    const badgeInfo = historyBadges.get(item.level ?? item.status);
    if (badgeInfo) {
      const [label, color] = badgeInfo;
      const badge = document.createElement("span");
      badge.className = `history-badge history-${color}`;
      badge.textContent = label;
      event.appendChild(badge);
    }
    tdType.appendChild(event);

    const tdMsg = document.createElement("td");
    tdMsg.textContent = item.message || "--";

    const tdRisk = document.createElement("td");
    tdRisk.textContent =
      typeof item.risk === "number" ? `${formatExactRiskDisplay(item.risk)} / 100` : "--";

    tr.appendChild(tdTime);
    tr.appendChild(tdType);
    tr.appendChild(tdMsg);
    tr.appendChild(tdRisk);
    dom.historyTbody.appendChild(tr);
  }
}

function initDashboard() {
  if (!isDatabaseUrlConfigured(firebaseConfig.databaseURL)) {
    dom.setupBanner.hidden = false;
    dom.setupBannerMessage.textContent =
      "Chưa cấu hình trường databaseURL trong tệp web/app.js và gateway_config.h. Vui lòng tạo Realtime Database trong Firebase Console (dự án flood-warning-64203), sao chép đúng địa chỉ cơ sở dữ liệu và cập nhật vào cấu hình trước khi vận hành trực tuyến.";
    renderLiveState();
    return;
  }

  const app = initializeApp(firebaseConfig);
  const db = getDatabase(app);

  // Theo dõi đồng hồ máy chủ Firebase & trạng thái kết nối WebSocket
  onValue(ref(db, ".info/serverTimeOffset"), (snap) => {
    const val = snap.val();
    if (typeof val === "number") {
      serverTimeOffsetMs = val;
    }
  });

  onValue(ref(db, ".info/connected"), (snap) => {
    firebaseConnected = snap.val() === true;
    renderLiveState();
  });

  const attachDatabaseListeners = () => {
    if (unsubscribeLive) unsubscribeLive();
    if (unsubscribeHistory) unsubscribeHistory();

    unsubscribeLive = onValue(
      ref(db, "live"),
      (snapshot) => {
        latestLiveSnapshot = snapshot.val();
        const tipsVal = latestLiveSnapshot?.n1?.rainTipsSession ?? latestLiveSnapshot?.n1?.rainTips ?? null;
        console.debug("[LAT][WEB]", "tips=", tipsVal, "snapshotAt=", performance.now());
        renderLiveState();
        console.debug("[LAT][WEB-RENDER]", "tips=", tipsVal, "renderAt=", performance.now());
      },
      (err) => {
        console.warn("Lỗi đọc /live:", err);
      }
    );

    const historyQuery = query(ref(db, "history/events"), orderByChild("timestamp"), limitToLast(20));
    unsubscribeHistory = onValue(
      historyQuery,
      (snapshot) => {
        renderHistorySnapshot(snapshot.val());
      },
      (err) => {
        console.warn("Lỗi đọc /history/events:", err);
      }
    );
  };

  // Xem trực tiếp công khai không yêu cầu đăng nhập
  attachDatabaseListeners();

  // Cập nhật bộ đếm độ trễ dữ liệu mỗi giây
  setInterval(() => {
    renderLiveState();
  }, 1000);
}

initDashboard();
