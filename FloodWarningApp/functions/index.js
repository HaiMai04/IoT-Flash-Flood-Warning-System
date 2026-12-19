const functions = require("firebase-functions/v1");
const admin = require("firebase-admin");

admin.initializeApp();

exports.notifyOnDangerTransition = functions
  .region("asia-southeast1")
  .database.instance("flood-warning-64203-default-rtdb")
  .ref("/live/gateway")
  .onUpdate(async (change) => {
    const before = change.before.val();
    const after = change.after.val();

    if (before.level === "NGUY_HIEM" || after.level !== "NGUY_HIEM" ||
        after.valid !== true || !Number.isSafeInteger(after.updatedAt) || after.updatedAt <= 0) {
      return null;
    }

    const risk = Number.isFinite(after.risk) && after.risk >= 0 && after.risk <= 100
      ? String(after.risk)
      : "";
    const messageId = await admin.messaging().send({
      topic: "flood_danger",
      data: {
        level: "NGUY_HIEM",
        risk,
        updatedAt: String(after.updatedAt)
      },
      android: { priority: "high" }
    });
    console.log("Đã gửi cảnh báo NGUY HIỂM qua FCM:", messageId);
    return null;
  });
