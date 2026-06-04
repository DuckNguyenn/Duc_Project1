const mqtt = require("mqtt");
const admin = require("firebase-admin");

// ===== Firebase Admin =====
// Tự động nạp cấu hình tài khoản từ dự án mới project1-dab4d
const serviceAccount = require("./serviceAccountKey.json");
admin.initializeApp({
  credential: admin.credential.cert(serviceAccount),
  databaseURL: "https://project1-dab4d-default-rtdb.asia-southeast1.firebasedatabase.app/"
});
const db = admin.database();

// ===== MQTT HiveMQ Cloud =====
// Cập nhật thông tin cụm Broker và tài khoản mới của bạn
const MQTT_HOST = "2cc5d38b50db4a268312b237dad26bf5.s1.eu.hivemq.cloud";
const MQTT_PORT = 8883;
const MQTT_USER = "ducnguyen";
const MQTT_PASS = "Ducnguyen281005";

const client = mqtt.connect({
  host: MQTT_HOST,
  port: MQTT_PORT,
  protocol: "mqtts",
  username: MQTT_USER,
  password: MQTT_PASS,
  keepalive: 60,
  reconnectPeriod: 2000,
});

function pub(topic, obj) {
  const payload = JSON.stringify(obj);
  client.publish(topic, payload, { qos: 0, retain: false });
}

// ================= Anti-loop guards =================
let lastDevicesWrittenFromState = null;
let suppressDevicesPublishUntil = 0;

// ===== MQTT -> Firebase =====
client.on("connect", () => {
  console.log("✅ MQTT connected to new HiveMQ Cluster");
  client.subscribe(["sensor", "state"], () => console.log("✅ Subscribed: sensor, state"));
});

client.on("message", async (topic, message) => {
  try {
    const data = JSON.parse(message.toString("utf8"));

    if (topic === "sensor") {
      const timestamp = Date.now();
      const sensorLatest = {};

      const rawTemp = data.temperature ?? data.temp;
      const rawHumid = data.humidity ?? data.humid;

      // Bóc tách và kiểm tra độc lập từng cảm biến, loại bỏ nguy cơ ghi giá trị lỗi NaN
      if (rawTemp !== undefined && rawTemp !== null)         sensorLatest.temp = Number(rawTemp);
      if (rawHumid !== undefined && rawHumid !== null)       sensorLatest.humid = Number(rawHumid);
      if (data.dust !== undefined && data.dust !== null)     sensorLatest.dust = Number(data.dust);
      if (data.co !== undefined && data.co !== null)         sensorLatest.co = Number(data.co);

      // Chỉ tương tác với Firebase khi có ít nhất 1 cảm biến hoạt động và gửi dữ liệu về
      if (Object.keys(sensorLatest).length > 0) {
        sensorLatest.timestamp = timestamp;

        // 1. Dùng .update() thay vì .set() để cập nhật từng phần, không làm mất dữ liệu của các con cảm biến khác
        await db.ref("sensors/latest").update(sensorLatest);

        // 2. Ghi thêm vào node history đầy đủ các thông số sống để vẽ biểu đồ Line Chart chính xác
        await db.ref(`sensors/history/${timestamp}`).set(sensorLatest);

        console.log("⬆️ Firebase /sensors updated (Fault-Tolerant dynamic keys):", sensorLatest);
      }
    }

    if (topic === "state") {
      // Đồng bộ trạng thái thiết bị từ phần cứng chuyển sang tiếng Việt theo cấu trúc Web app.js
      const devicesFromState = {
        canh_bao: Number(data.lamp ?? data.canh_bao) || 0,
        quat: Number(data.fan ?? data.quat) || 0,
        hut_bui: Number(data.vacuum ?? data.hut_bui) || 0,
        dieu_hoa: Number(data.air ?? data.dieu_hoa) || 0,
      };

      // Kích hoạt cơ chế chống lặp dữ liệu (Anti-loop)
      lastDevicesWrittenFromState = JSON.stringify(devicesFromState);
      suppressDevicesPublishUntil = Date.now() + 500;

      await db.ref("devices").update(devicesFromState);
      console.log("⬆️ Firebase /devices updated from hardware:", devicesFromState);
    }
  } catch (e) {
    console.error("❌ MQTT parse/write error:", e.message);
  }
});

// ===== Firebase -> MQTT =====
let lastThreshold = null;
let lastMode = null;
let lastDevices = null;

// Lắng nghe cấu hình ngưỡng thay đổi từ giao diện Web
db.ref("thresholds").on("value", (snap) => {
  const t = snap.val();
  if (!t) return;

  const payload = {
    temp_on: Number(t.temp_on),
    temp_off: Number(t.temp_off),
    ac_on: Number(t.ac_on),
    ac_off: Number(t.ac_off),
    dust_on: Number(t.dust_on),
    dust_off: Number(t.dust_off),
    co_on: Number(t.co_on),
    co_off: Number(t.co_off)
  };

  const s = JSON.stringify(payload);
  if (s === lastThreshold) return;
  lastThreshold = s;

  pub("threshold", payload);
  console.log("➡️ MQTT threshold sent to hardware:", payload);
});

// Lắng nghe chế độ tự động/thủ công thay đổi từ giao diện Web
db.ref("mode").on("value", (snap) => {
  const m = snap.val();
  if (!m) return;

  const payload = { mode: String(m) };
  const s = JSON.stringify(payload);
  if (s === lastMode) return;
  lastMode = s;

  pub("mode", payload);
  console.log("➡️ MQTT mode sent to hardware:", payload);
});

// Lắng nghe lệnh điều khiển thiết bị chủ động từ giao diện Web
db.ref("devices").on("value", (snap) => {
  const d = snap.val();
  if (!d) return;

  // Chặn phát ngược lại phần cứng nếu sự thay đổi này vừa được cập nhật từ chính phần cứng lên
  if (Date.now() < suppressDevicesPublishUntil) {
    const basic = {
      canh_bao: Number(d.canh_bao) || 0,
      quat: Number(d.quat) || 0,
      hut_bui: Number(d.hut_bui) || 0,
      dieu_hoa: Number(d.dieu_hoa) || 0
    };
    if (JSON.stringify(basic) === lastDevicesWrittenFromState) {
      return; 
    }
  }

  const payload = {
    canh_bao: Number(d.canh_bao) || 0,
    quat: Number(d.quat) || 0,
    hut_bui: Number(d.hut_bui) || 0,
    dieu_hoa: Number(d.dieu_hoa) || 0
  };

  const s = JSON.stringify(payload);
  if (s === lastDevices) return;
  lastDevices = s;

  pub("devices", payload);
  console.log("➡️ MQTT devices control sent to hardware:", payload);
});