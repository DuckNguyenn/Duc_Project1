import { initializeApp }                        from 'firebase/app';
import { getDatabase, ref, onValue, set }       from 'firebase/database';
import { firebaseConfig }                        from './firebase-config.js';

// ---- Init ----
const app = initializeApp(firebaseConfig);
const db  = getDatabase(app);

// ---- State ----
let thresholds = {
  humid_on: 80, humid_off: 75,
  temp_on: 32, temp_off: 30,
  dust_on: 50, dust_off: 35,
  co_on:   50, co_off:   35,
};
let systemAlertActive = false;
let toastTimer = null;

// ĐÃ THÊM: Bộ cờ kiểm soát trạng thái trễ độc lập cho từng ô thẻ (Xóa bỏ lỗi báo đỏ oan)
let alertStates = {
  humid: false,
  temp:  false,
  co:    false,
  dust:  false
};

// ================================================================
// CHARTS (Cấu hình hiển thị đồ thị)
// ================================================================
function makeChartCfg(color) {
  return {
    type: 'line',
    data: { 
      labels: [], 
      datasets: [{ 
        data: [], 
        borderColor: color, 
        backgroundColor: color + '22', 
        fill: true, 
        tension: 0.4, 
        pointRadius: 0,       // ĐỒNG BỘ: Chuyển về 0 để dải 1800 điểm thành đường mảnh mượt, không bị dày đặc nốt ruồi
        borderWidth: 2 
      }] 
    },
    options: { 
      responsive: true, 
      maintainAspectRatio: false, 
      animation: false, 
      plugins: { legend: { display: false } },
      scales: {
        x: {
          ticks: {
            autoSkip: true,      // ÉP BUỘC: Cho phép Chart.js tự động bỏ qua các nhãn trùng lặp
            maxTicksLimit: 8,    // Giới hạn trục X chỉ hiển thị tối đa 8 mốc thời gian đại diện trong 1 tiếng
            maxRotation: 0,      // Khóa chữ nằm ngang thẳng hàng cho chuyên nghiệp, không bị nghiêng lệch
            minRotation: 0
          },
          grid: {
            display: false       // Ẩn bớt lưới dọc cho đồ thị thoáng và đẹp mắt hơn
          }
        },
        y: {
          ticks: {
            maxTicksLimit: 6     // Tối ưu hóa lưới ngang vừa vặn khung hình
          }
        }
      }
    }
  };
}

const charts = {
  humid: new Chart(document.getElementById('chart-humid'), makeChartCfg('#3b82f6')),
  temp:  new Chart(document.getElementById('chart-temp'),  makeChartCfg('#ef4444')),
  co:    new Chart(document.getElementById('chart-co'),    makeChartCfg('#f59e0b')),
  dust:  new Chart(document.getElementById('chart-dust'),  makeChartCfg('#8b5cf6')),
};

function updateCharts(raw) {
  if (!raw) return;
  const oneHourAgo = Date.now() - 3600000;
  const entries = Object.entries(raw).filter(([ts]) => Number(ts) >= oneHourAgo).sort(([a], [b]) => Number(a) - Number(b));
  const labels = entries.map(([ts]) => { const d = new Date(Number(ts)); return `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`; });
  const push = (chart, key) => { chart.data.labels = labels; chart.data.datasets[0].data = entries.map(([, v]) => v[key] ?? null); chart.update('none'); };
  push(charts.humid, 'humid');
  push(charts.temp,  'temp');
  push(charts.co,    'co');
  push(charts.dust,  'dust');
}

// ================================================================
// SENSOR CARDS & LIVE WARNING LOGIC
// ================================================================
function setCard(id, value, isAlert) {
  const valEl  = document.getElementById('val-' + id);
  const cardEl = document.getElementById('card-' + id);
  if (!valEl) return;

  valEl.textContent = (value != null) ? Number(value).toFixed(1) : '--';
  valEl.classList.toggle('alert', !!isAlert);
  cardEl?.classList.toggle('alert', !!isAlert);
}

function updateLatest(data) {
  if (!data) return;

  // ĐÃ SỬA: Thuật toán Hysteresis hoạt động ĐỘC LẬP dựa vào alertStates riêng của từng con, không dùng chung cờ tổng nữa
  const isHumidAlert = alertStates.humid ? (data.humid >= thresholds.humid_off) : (data.humid >= thresholds.humid_on);
  const isTempAlert  = alertStates.temp  ? (data.temp >= thresholds.temp_off)   : (data.temp >= thresholds.temp_on);
  const isCoAlert    = alertStates.co    ? (data.co >= thresholds.co_off)       : (data.co >= thresholds.co_on);
  const isDustAlert  = alertStates.dust  ? (data.dust >= thresholds.dust_off)   : (data.dust >= thresholds.dust_on);

  // ĐÃ THÊM: Lưu lại trạng thái của vòng quét này làm dữ liệu nền cho vòng quét sau
  alertStates.humid = isHumidAlert;
  alertStates.temp  = isTempAlert;
  alertStates.co    = isCoAlert;
  alertStates.dust  = isDustAlert;

  // Cập nhật giao diện màu sắc cho từng thẻ riêng lẻ
  setCard('humid', data.humid, isHumidAlert);
  setCard('temp',  data.temp,  isTempAlert);
  setCard('co',    data.co,    isCoAlert);
  setCard('dust',  data.dust,  isDustAlert);

  // Cờ tổng hệ thống phục vụ hiển thị Badge tiêu đề góc trên bên phải
  systemAlertActive = (isHumidAlert || isTempAlert || isCoAlert || isDustAlert);

  const badge = document.getElementById('systemAlertBadge');
  if (badge) {
    if (systemAlertActive) {
      badge.textContent = '⚠️ Vượt Ngưỡng';
      badge.className = 'status-badge danger';
    } else {
      badge.textContent = '✅ An Toàn';
      badge.className = 'status-badge safe';
    }
  }

  const ts = data.timestamp ? new Date(data.timestamp) : new Date();
  document.getElementById('last-update').textContent = ts.toLocaleString('vi-VN');
}

// ================================================================
// CONFIG FORM & CONNECTION INDICATION
// ================================================================
function setConnected(ok) {
  document.getElementById('firebaseIndicator').className  = 'indicator-dot ' + (ok ? 'connected' : 'disconnected');
  document.getElementById('firebaseStatus').textContent   = ok ? 'Đã kết nối Firebase' : 'Mất kết nối';
}

function toast(msg, type = 'success') {
  const el = document.getElementById('toast');
  clearTimeout(toastTimer);
  el.textContent = msg;
  el.className   = `toast ${type} show`;
  toastTimer     = setTimeout(() => el.classList.remove('show'), 3500);
}

function fillForm(data) {
  if (!data) return;
  thresholds.humid_on  = data.humid_on  ?? thresholds.humid_on;
  thresholds.humid_off = data.humid_off ?? thresholds.humid_off;
  thresholds.temp_on   = data.temp_on   ?? thresholds.temp_on;
  thresholds.temp_off  = data.temp_off  ?? thresholds.temp_off;
  thresholds.dust_on   = data.dust_on   ?? thresholds.dust_on;
  thresholds.dust_off  = data.dust_off  ?? thresholds.dust_off;
  thresholds.co_on     = data.co_on     ?? thresholds.co_on;
  thresholds.co_off    = data.co_off    ?? thresholds.co_off;

  Object.keys(thresholds).forEach(k => {
    const el = document.getElementById(k);
    if (el) el.value = thresholds[k];
  });
}

document.getElementById('thresholdForm').addEventListener('submit', async e => {
  e.preventDefault();
  const n = id => parseFloat(document.getElementById(id).value);
  const data = {
    humid_on:  n('humid_on'),  humid_off:  n('humid_off'),
    temp_on:   n('temp_on'),   temp_off:   n('temp_off'),
    dust_on:   n('dust_on'),   dust_off:   n('dust_off'),
    co_on:     n('co_on'),     co_off:     n('co_off')
  };

  if (Object.values(data).some(Number.isNaN)) { toast('Vui lòng nhập đầy đủ giá trị', 'error'); return; }
  
  if (data.humid_on <= data.humid_off || data.temp_on <= data.temp_off || data.dust_on <= data.dust_off || data.co_on <= data.co_off) {
    toast('Ngưỡng BẬT báo động phải lớn hơn ngưỡng TẮT', 'error'); return;
  }

  const btn = e.target.querySelector('.btn-save');
  btn.disabled = true; btn.textContent = '⏳ Đang lưu...';
  try {
    await set(ref(db, 'thresholds'), data);
    toast('✅ Đã lưu cấu hình ngưỡng mới!');
  } catch (ex) {
    toast('❌ Thất bại: ' + ex.message, 'error');
  } finally { btn.disabled = false; btn.textContent = '💾 Lưu cấu hình'; }
});

// ===== Firebase Listeners =====
onValue(ref(db, '.info/connected'), snap => setConnected(snap.val() === true));
onValue(ref(db, 'sensors/latest'),  snap => updateLatest(snap.val()));
onValue(ref(db, 'sensors/history'), snap => updateCharts(snap.val()));
onValue(ref(db, 'thresholds'),      snap => fillForm(snap.val()));