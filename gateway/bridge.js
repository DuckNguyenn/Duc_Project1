const mqtt = require("mqtt");
const admin = require("firebase-admin");

// ===== Firebase Admin =====
const serviceAccount = require("./serviceAccountKey.json");
admin.initializeApp({
  credential: admin.credential.cert(serviceAccount),
  databaseURL: "https://project1-dab4d-default-rtdb.asia-southeast1.firebasedatabase.app/"
});
const db = admin.database();

// ===== MQTT HiveMQ Cloud =====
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

// Dùng riêng cho threshold & mode: retain=true đảm bảo ESP32 nhận được
// ngưỡng mới nhất ngay cả khi nó khởi động lại sau khi Web đã cập nhật
function pubRetain(topic, obj) {
  const payload = JSON.stringify(obj);
  client.publish(topic, payload, { qos: 1, retain: true });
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

      if (rawTemp !== undefined && rawTemp !== null)   sensorLatest.temp = Number(rawTemp);
      if (rawHumid !== undefined && rawHumid !== null) sensorLatest.humid = Number(rawHumid);
      if (data.dust !== undefined && data.dust !== null)   sensorLatest.dust = Number(data.dust);
      if (data.co !== undefined && data.co !== null)     sensorLatest.co = Number(data.co);

      if (Object.keys(sensorLatest).length > 0) {
        sensorLatest.timestamp = timestamp;
        await db.ref("sensors/latest").update(sensorLatest);
        await db.ref(`sensors/history/${timestamp}`).set(sensorLatest);
        console.log("⬆️ Firebase /sensors updated:", sensorLatest);
      }
    }

    if (topic === "state") {
      // ĐÃ SẮP XẾP VÀ ĐỒNG BỘ: Đọc chuẩn xác trạng thái phản hồi đèn từ ESP32 đưa lên mạng
      const devicesFromState = {
        humid_led: Number(data.humid_led) || 0,
        temp_led:  Number(data.temp_led)  || 0,
        dust_led:  Number(data.dust_led)  || 0,
        co_led:    Number(data.co_led)    || 0,
      };

      lastDevicesWrittenFromState = JSON.stringify(devicesFromState);
      suppressDevicesPublishUntil = Date.now() + 500;

      await db.ref("devices").update(devicesFromState);
      console.log("⬆️ Firebase /devices updated from hardware (Standardized):", devicesFromState);
    }
  } catch (e) {
    console.error("❌ MQTT parse/write error:", e.message);
  }
});

// ===== Firebase -> MQTT =====
let lastMode = null;
let lastDevices = null;

// Lắng nghe cấu hình ngưỡng thay đổi từ giao diện Web
db.ref("thresholds").on("value", (snap) => {
  const t = snap.val();
  if (!t) return;

  // ĐÃ SẮP XẾP: Thứ tự đóng gói payload đồng nhất, không dính phần tử thừa
  const payload = {
    humid_on:  Number(t.humid_on ?? 80),
    humid_off: Number(t.humid_off ?? 75),
    temp_on:   Number(t.temp_on),
    temp_off:  Number(t.temp_off),
    dust_on:   Number(t.dust_on),
    dust_off:  Number(t.dust_off),
    co_on:     Number(t.co_on),
    co_off:    Number(t.co_off)
  };

  // ĐÃ SỬA ĐỔI: Loại bỏ hoàn toàn biến s và lastThreshold chặn trùng.
  // Cứ mỗi khi bấm nút Lưu trên Web, lệnh sẽ lập tức ép cưỡng bức đẩy xuống ESP32.
  pubRetain("threshold", payload);
  console.log("➡️ MQTT threshold sent to hardware (retained):", payload);
});

// Lắng nghe chế độ tự động/thủ công thay đổi từ giao diện Web
db.ref("mode").on("value", (snap) => {
  const m = snap.val();
  if (!m) return;

  const payload = { mode: String(m) };
  const s = JSON.stringify(payload);
  if (s === lastMode) return;
  lastMode = s;

  pubRetain("mode", payload);
  console.log("➡️ MQTT mode sent to hardware (retained):", payload);
});

// Lắng nghe lệnh điều khiển thiết bị chủ động từ giao diện Web
db.ref("devices").on("value", (snap) => {
  const d = snap.val();
  if (!d) return;

  if (Date.now() < suppressDevicesPublishUntil) {
    const basic = {
      humid_led: Number(d.humid_led) || 0,
      temp_led:  Number(d.temp_led)  || 0,
      dust_led:  Number(d.dust_led)  || 0,
      co_led:    Number(d.co_led)    || 0
    };
    if (JSON.stringify(basic) === lastDevicesWrittenFromState) {
      return; 
    }
  }

  const payload = {
    humid_led: Number(d.humid_led) || 0,
    temp_led:  Number(d.temp_led)  || 0,
    dust_led:  Number(d.dust_led)  || 0,
    co_led:    Number(d.co_led)    || 0
  };

  const s = JSON.stringify(payload);
  if (s === lastDevices) return;
  lastDevices = s;

  pub("devices", payload);
  console.log("➡️ MQTT devices control sent to hardware:", payload);
});