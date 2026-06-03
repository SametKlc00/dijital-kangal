#include <WiFi.h>
#include <WebServer.h>
#include <math.h>
#include <time.h>
#include <Preferences.h>
#include "DHT.h"

// =====================================================
// DIJITAL KANGAL - GELISMIS SAHA PANELI FINAL KOD
// IN1 kullanılmıyor
// IN2 = Fan 2
// IN3 = LED
// IN4 = Fan 1
// KY-037 ses sensörleri A0 analog çıkıştan okunur
// LED otomatik kontrolü NTP saat aralığına göre sınırlandırılır
// =====================================================

// =======================
// WIFI AYARLARI
// =======================
const char* ssid = "-";
const char* password = "-";

// Wi-Fi bulunamazsa ESP32 kendi erişim noktasını açar.
const char* apSsid = "DijitalKangal";
const char* apPassword = "12345678";
bool apMode = false;

WebServer server(80);
Preferences prefs;

// =======================
// DHT22 PINLERI
// =======================
#define DHT1_PIN 25
#define DHT2_PIN 23
#define DHTTYPE DHT22

DHT dht1(DHT1_PIN, DHTTYPE);
DHT dht2(DHT2_PIN, DHTTYPE);

// =======================
// ANALOG SENSOR PINLERI
// =======================
#define MQ4_1_PIN 39
#define MQ4_2_PIN 36

#define SOUND_1_PIN 35
#define SOUND_2_PIN 32

#define LDR_PIN 33
#define WATER_PIN 34

// =======================
// ROLE PINLERI
// =======================
#define RELAY_FAN2 26   // IN2 - Fan 2
#define RELAY_LED  27   // IN3 - LED
#define RELAY_FAN1 14   // IN4 - Fan 1

#define RELAY_LOW_ACTIVE_ON  LOW
#define RELAY_LOW_ACTIVE_OFF HIGH

bool FAN1_REVERSED = true;
bool FAN2_REVERSED = true;
bool LED_REVERSED = true;

// =======================
// ESIK DEGERLERI
// =======================
float TEMP_FAN_ON = 30.0;
float TEMP_FAN_OFF = 28.0;
float TEMP_DIFFERENCE_WARNING = 3.0;

int MQ4_WARNING = 1800;
int MQ4_DANGER = 2200;

bool LDR_DARK_IS_LOW = false;
int LDR_DARK_LIMIT = 1500;

bool WATER_SENSOR_ENABLED = true;
int WATER_LOW_LIMIT = 1000;

// =======================
// LED SAAT KONTROLU
// Türkiye saati UTC+3. ESP32 Wi-Fi üzerinden NTP ile saat alır.
// Otomatik modda LED sadece bu saat aralığında açılabilir.
// Manuel modda kullanıcı LED'i yine panelden açıp kapatabilir.
// Önerilen süt sığırı aydınlatma düzeni: yaklaşık 16 saat aydınlık, 8 saat karanlık.
// =======================
bool LED_TIME_CONTROL_ENABLED = true;

int LED_ALLOWED_START_HOUR = 6;
int LED_ALLOWED_START_MIN  = 30;

int LED_ALLOWED_END_HOUR = 23;
int LED_ALLOWED_END_MIN  = 0;

// LED-LDR çakışmasını önlemek için akıllı bekleme sistemi.
// Karanlık algılanınca LED bu süre kadar sabit açık kalır.
// Süre bitince LED kısa süre kapanır, LDR yeniden ölçülür.
int LED_HOLD_MINUTES = 10;
const unsigned long LED_RECHECK_OFF_MS = 2500UL;
unsigned long ledHoldUntilMs = 0;
unsigned long ledRecheckStartedMs = 0;
bool ledRecheckActive = false;

int SOUND_MEDIUM_LIMIT = 60;   // 80 → 60
int SOUND_HIGH_LIMIT = 120;    // 180 → 120
int SOUND_STRESS_LIMIT = 750;  // bu değişmez, gerçek patlama/çığlık için
int SOUND_STRESS_HIT_LIMIT = 4; // değişmez

// =======================
// DURUM DEGISKENLERI
// =======================
bool autoMode = true;

bool fan1State = false;
bool fan2State = false;
bool ledState = false;

int soundHighCounter = 0;

unsigned long lastSensorRead = 0;
const unsigned long SENSOR_INTERVAL = 1500;

unsigned long lastWiFiCheck = 0;
const unsigned long WIFI_RECONNECT_INTERVAL = 10000;

float temp1 = NAN, hum1 = NAN;
float temp2 = NAN, hum2 = NAN;

bool dht1Ok = false;
bool dht2Ok = false;
bool dhtAnyOk = false;

float avgTemp = 0;
float avgHum = 0;
float maxTemp = 0;
float tempDiff = 0;

int mq4Value1 = 0;
int mq4Value2 = 0;
int mq4Max = 0;
int mq4Avg = 0;

int ldrValue = 0;
int waterValue = 0;

int soundValue1 = 0;
int soundValue2 = 0;
int soundMax = 0;

// Yeni ses kalibrasyon değişkenleri
float soundBase1 = 0;
float soundBase2 = 0;

int soundDiff1 = 0;
int soundDiff2 = 0;
int soundDiffMax = 0;

bool soundBaseReady = false;

bool gasWarning = false;
bool gasDanger = false;

bool tempHigh = false;
bool tempVeryHigh = false;
bool tempDifferenceWarning = false;

bool darkEnvironment = false;
bool waterLow = false;

bool soundMedium = false;
bool soundHigh = false;
bool soundStressHit = false;
bool stressRisk = false;

// Dashboard demo modu: sergide gerçek sensörleri zorlamadan senaryo göstermek için.
bool demoMode = false;
String demoScenario = "off";

// =======================
// AKILLI BAKIM SAYACLARI
// Fan ve LED çalışma süreleri Preferences ile kalıcı hafızada tutulur.
// Preferences hafıza ömrü için sayaçlar her saniye değil, aralıklı kaydedilir.
// =======================
unsigned long fan1RunSec = 0;
unsigned long fan2RunSec = 0;
unsigned long ledRunSec = 0;

int FAN_MAINTENANCE_HOURS = 500;
int LED_MAINTENANCE_HOURS = 1000;

unsigned long lastMaintenanceTick = 0;
unsigned long lastMaintenanceSave = 0;
const unsigned long MAINTENANCE_SAVE_INTERVAL = 60000;

// =======================
// HTML DASHBOARD
// =======================
const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="tr">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0">
  <title>Dijital Kangal Ahır Takip Paneli</title>
  <link rel="manifest" href="/manifest.json">
  <meta name="theme-color" content="#07111f">
  <meta name="mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-capable" content="yes">
  <meta name="apple-mobile-web-app-title" content="Dijital Kangal">
  <style>
    :root{
      --bg:#07111f;--panel:rgba(17,30,49,.82);--panel2:rgba(10,22,38,.9);--border:rgba(148,163,184,.22);
      --text:#f8fafc;--soft:#b6c5d8;--muted:#7c8da3;--green:#22c55e;--yellow:#f59e0b;--red:#ef4444;--blue:#38bdf8;--cyan:#22d3ee;
      --radius:22px;--shadow:0 18px 55px rgba(0,0,0,.28)
    }
    *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
    body{margin:0;min-height:100vh;font-family:Inter,system-ui,-apple-system,Segoe UI,Arial,sans-serif;color:var(--text);background:
      radial-gradient(circle at 10% 8%,rgba(34,197,94,.13),transparent 30%),radial-gradient(circle at 90% 0%,rgba(56,189,248,.14),transparent 34%),linear-gradient(135deg,#020617,#07111f 52%,#10233b);overflow-x:hidden}
    body.light-mode{--bg:#f7fbff;--panel:rgba(255,255,255,.86);--panel2:rgba(255,255,255,.94);--border:rgba(15,23,42,.14);--text:#0f172a;--soft:#475569;--muted:#64748b;background:linear-gradient(135deg,#f8fafc,#eefdf4 55%,#e0f2fe)}
    body.field-mode{font-size:18px} body.field-mode .value{font-size:48px} body.field-mode .sub{font-size:16px} body.field-mode .card{min-height:185px}
    body::before{content:"";position:fixed;inset:0;background-image:linear-gradient(rgba(255,255,255,.025) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.025) 1px,transparent 1px);background-size:44px 44px;pointer-events:none;z-index:-1}
    .app{max-width:1480px;margin:0 auto;padding:20px}
    .quick-nav{position:sticky;top:10px;z-index:70;display:flex;gap:8px;flex-wrap:wrap;align-items:center;justify-content:center;margin:0 0 16px;padding:10px;border:1px solid var(--border);border-radius:18px;background:rgba(7,17,31,.76);backdrop-filter:blur(16px);box-shadow:0 12px 36px rgba(0,0,0,.22)}.light-mode .quick-nav{background:rgba(255,255,255,.82)}.quick-nav a{color:var(--text);text-decoration:none;font-weight:900;font-size:13px;padding:9px 12px;border-radius:999px;background:rgba(56,189,248,.10);border:1px solid rgba(56,189,248,.16);transition:.18s}.quick-nav a:hover{transform:translateY(-1px);background:rgba(34,197,94,.18);border-color:rgba(34,197,94,.28)}.hero,.main-summary,.card,.relay-card,.chart-card,.settings-card,.log-card{border:1px solid var(--border);background:var(--panel);backdrop-filter:blur(18px);box-shadow:var(--shadow);border-radius:var(--radius)}
    .hero{padding:22px;margin-bottom:16px;position:relative;overflow:hidden;background:linear-gradient(135deg,rgba(15,23,42,.92),rgba(20,83,45,.55))}.light-mode .hero{background:linear-gradient(135deg,rgba(255,255,255,.94),rgba(187,247,208,.72))}
    .hero-top{display:grid;grid-template-columns:1fr auto;gap:16px;align-items:center}.brand{display:flex;gap:14px;align-items:center}.brand-logo{width:58px;height:58px;border-radius:19px;display:grid;place-items:center;background:linear-gradient(135deg,#16a34a,#0ea5e9);box-shadow:0 12px 30px rgba(34,197,94,.22)}.brand-logo svg{width:32px;height:32px;fill:none;stroke:#fff;stroke-width:2.3;stroke-linecap:round;stroke-linejoin:round}.brand h1{margin:0;font-size:clamp(26px,3vw,42px);font-weight:900;letter-spacing:-.04em}.brand p{margin:6px 0 0;color:#d7fbe8}.light-mode .brand p{color:#166534}
    .hero-actions{display:flex;flex-wrap:wrap;gap:10px;justify-content:flex-end}.btn{border:0;padding:12px 15px;border-radius:15px;color:#fff;font-weight:900;cursor:pointer;box-shadow:0 10px 22px rgba(0,0,0,.2);transition:.18s;display:inline-flex;align-items:center;gap:7px}.btn:hover{transform:translateY(-2px);filter:brightness(1.06)}.btn:active{transform:scale(.98)}.btn-auto{background:linear-gradient(135deg,#16a34a,#22c55e)}.btn-manual{background:linear-gradient(135deg,#0369a1,#38bdf8)}.btn-theme{background:linear-gradient(135deg,#f59e0b,#facc15);color:#111827}.btn-full{background:linear-gradient(135deg,#4338ca,#a78bfa)}.btn-export{background:linear-gradient(135deg,#0f766e,#14b8a6)}.btn-off{background:linear-gradient(135deg,#b91c1c,#ef4444)}.btn-neutral{background:linear-gradient(135deg,#334155,#64748b)}.btn-small{padding:9px 11px;font-size:13px}.btn-wide{width:100%;justify-content:center}
    .hero-status-row{display:grid;grid-template-columns:repeat(5,minmax(160px,1fr));gap:11px;margin-top:18px}.status-pill{background:rgba(2,6,23,.35);border:1px solid rgba(255,255,255,.08);border-radius:17px;padding:12px}.light-mode .status-pill{background:rgba(255,255,255,.64);border-color:rgba(15,23,42,.12)}.pill-label{font-size:12px;font-weight:900;letter-spacing:.06em;color:var(--muted);text-transform:uppercase}.pill-value{margin-top:5px;font-size:18px;font-weight:900}
    .main-summary{padding:18px;margin-bottom:18px}.summary-header{display:flex;justify-content:space-between;gap:10px;align-items:flex-start}.summary-header h2{margin:0;font-size:23px}.summary-title{font-size:20px;font-weight:900;margin:8px 0}.summary-detail{color:var(--soft);line-height:1.65}.main-summary.warning{border-color:rgba(245,158,11,.55)}.main-summary.critical{border-color:rgba(239,68,68,.62);box-shadow:0 0 0 1px rgba(239,68,68,.08),0 24px 80px rgba(127,29,29,.3)}
    .section-title{display:flex;align-items:center;gap:10px;margin:23px 0 12px;font-size:22px;font-weight:900}.section-title:before{content:"";width:10px;height:28px;border-radius:99px;background:linear-gradient(180deg,#22c55e,#38bdf8)}
    .grid{display:grid;grid-template-columns:repeat(4,minmax(230px,1fr));gap:14px}.card{min-height:160px;padding:17px;overflow:hidden}.card.danger{border-color:rgba(239,68,68,.55);background:linear-gradient(135deg,rgba(127,29,29,.42),rgba(17,30,49,.78))}.light-mode .card.danger{background:linear-gradient(135deg,rgba(254,226,226,.92),rgba(255,255,255,.82))}.card-head{display:flex;justify-content:space-between;gap:10px;align-items:flex-start}.title-wrap{display:flex;align-items:center;gap:10px}.icon{width:38px;height:38px;border-radius:14px;display:grid;place-items:center;background:rgba(56,189,248,.13);border:1px solid rgba(56,189,248,.18)}.icon svg{width:21px;height:21px;fill:none;stroke:#dff8ff;stroke-width:2.1;stroke-linecap:round;stroke-linejoin:round}.light-mode .icon svg{stroke:#0369a1}.card h3{margin:0;font-size:15px;font-weight:900;color:#e2e8f0}.light-mode .card h3{color:#0f172a}.value{font-size:clamp(32px,3vw,44px);font-weight:900;letter-spacing:-.055em;margin:12px 0 6px}.sub{color:var(--soft);font-size:13px;line-height:1.55}.badge{padding:6px 10px;border-radius:999px;font-size:11px;font-weight:900;color:#fff;text-transform:uppercase;white-space:nowrap}.badge-ok{background:#16a34a}.badge-warn{background:#d97706}.badge-danger{background:#dc2626}.badge-info{background:#0284c7}.status-ok{color:#22c55e}.status-warn{color:#facc15}.status-danger{color:#ef4444}.bar{height:10px;background:rgba(2,6,23,.72);border-radius:99px;overflow:hidden;border:1px solid rgba(148,163,184,.18);margin:12px 0 8px}.light-mode .bar{background:rgba(226,232,240,.9)}.bar-fill{height:100%;width:0%;border-radius:99px;background:linear-gradient(90deg,#22c55e,#86efac);transition:.45s}
    .two-col{display:grid;grid-template-columns:1.05fr .95fr;gap:14px}.relay-grid{display:grid;grid-template-columns:repeat(3,minmax(220px,1fr));gap:12px}.relay-card{padding:16px;background:var(--panel2)}.relay-title{font-size:18px;font-weight:900;margin-bottom:7px}.relay-state{color:var(--soft);font-weight:700;margin-bottom:12px}.relay-actions{display:flex;gap:9px;flex-wrap:wrap}
    .settings-grid{display:grid;grid-template-columns:repeat(3,minmax(180px,1fr));gap:10px}.settings-card{padding:16px;background:var(--panel2)}label{display:block;font-size:12px;color:var(--muted);font-weight:900;text-transform:uppercase;letter-spacing:.04em;margin:0 0 6px}input,select{width:100%;border:1px solid var(--border);background:rgba(2,6,23,.36);color:var(--text);border-radius:12px;padding:11px;font-weight:800}.light-mode input,.light-mode select{background:#fff;color:#0f172a}.action-row{display:flex;flex-wrap:wrap;gap:9px;margin-top:12px}.health-list,.event-list,.daily-list{display:grid;gap:8px}.health-item,.event-item,.daily-item{display:flex;justify-content:space-between;gap:12px;align-items:center;padding:10px 12px;border-radius:13px;background:rgba(15,23,42,.42);border:1px solid var(--border)}.light-mode .health-item,.light-mode .event-item,.light-mode .daily-item{background:rgba(255,255,255,.64)}.event-list{max-height:260px;overflow:auto}.event-time{color:var(--muted);font-size:12px;font-weight:800}.tag{font-weight:900}.chart-grid{display:grid;grid-template-columns:repeat(2,minmax(320px,1fr));gap:14px}.chart-card{padding:16px}.chart-title{display:flex;justify-content:space-between;align-items:center;margin-bottom:10px;font-weight:900}.chart-tools{display:flex;align-items:center;gap:8px}.chart-value{font-size:13px;color:#93c5fd}.small-icon-btn{border:1px solid var(--border);background:rgba(15,23,42,.5);color:var(--text);border-radius:12px;padding:7px 9px;font-size:12px;font-weight:900;cursor:pointer}.light-mode .small-icon-btn{background:#fff;color:#0f172a}canvas{width:100%;height:210px;background:rgba(2,6,23,.72);border-radius:18px;border:1px solid rgba(148,163,184,.16);display:block}.footer{text-align:center;color:var(--muted);margin:24px 0 8px}.toast-container{position:fixed;top:18px;right:18px;z-index:150;display:flex;flex-direction:column;gap:10px;max-width:min(460px,calc(100vw - 36px))}.toast{transform:translateX(115%);opacity:0;border-radius:18px;padding:18px 20px;min-height:68px;color:white;border:1px solid rgba(255,255,255,.16);background:rgba(15,23,42,.94);box-shadow:0 18px 50px rgba(0,0,0,.35);backdrop-filter:blur(14px);transition:.28s;font-size:16px;font-weight:900;line-height:1.45}.toast.show{transform:translateX(0);opacity:1}.toast.success{background:linear-gradient(135deg,#16a34a,#22c55e)}.toast.warn{background:linear-gradient(135deg,#ca8a04,#facc15);color:#111827}.toast.danger{background:linear-gradient(135deg,#b91c1c,#ef4444)}.toast.info{background:linear-gradient(135deg,#0284c7,#38bdf8)}.connection-overlay{position:fixed;inset:0;display:none;align-items:center;justify-content:center;padding:20px;background:rgba(2,6,23,.72);backdrop-filter:blur(12px);z-index:99}.connection-overlay.show{display:flex}.overlay-box{max-width:480px;border-radius:26px;background:linear-gradient(135deg,rgba(127,29,29,.94),rgba(15,23,42,.94));border:1px solid rgba(248,113,113,.4);box-shadow:0 30px 90px rgba(0,0,0,.48);padding:26px;text-align:center}.overlay-box p{color:#fee2e2;line-height:1.6}.hidden{display:none!important}

    .insight-grid{display:grid;grid-template-columns:380px 1fr;gap:14px;margin-bottom:18px}.score-card,.map-card,.maintenance-card{border:1px solid var(--border);background:var(--panel);backdrop-filter:blur(18px);box-shadow:var(--shadow);border-radius:var(--radius);padding:18px}.score-wrap{display:grid;place-items:center;margin:8px 0 12px}.score-circle{--score:0;--score-color:#22c55e;width:190px;height:190px;border-radius:50%;display:grid;place-items:center;background:conic-gradient(var(--score-color) calc(var(--score)*1%),rgba(148,163,184,.18) 0);position:relative;box-shadow:0 0 34px rgba(34,211,238,.16)}.score-circle:before{content:"";position:absolute;inset:16px;border-radius:50%;background:var(--panel2);border:1px solid var(--border)}.score-inner{position:relative;text-align:center}.score-number{font-size:48px;font-weight:1000;letter-spacing:-.05em}.score-label{color:var(--soft);font-weight:900}.score-note{color:var(--soft);line-height:1.55}.barn-svg{width:100%;height:560px;min-height:520px;border-radius:18px;background:linear-gradient(135deg,rgba(2,6,23,.55),rgba(15,23,42,.72));border:1px solid var(--border)}.light-mode .barn-svg{background:linear-gradient(135deg,#f8fafc,#e0f2fe)}.barn-frame{fill:rgba(15,23,42,.28);stroke:rgba(148,163,184,.35);stroke-width:3}.zone-left,.zone-right{fill:rgba(34,197,94,.08);stroke:rgba(148,163,184,.35);stroke-width:2;transition:.35s}.zone-warn{fill:rgba(245,158,11,.26)!important}.zone-danger{fill:rgba(239,68,68,.30)!important}.map-label{font-size:18px;font-weight:900;fill:var(--text)}.map-sub{font-size:12px;fill:var(--soft);font-weight:700}.map-tiny{font-size:11px;fill:var(--soft);font-weight:700}.map-device,.sensor-box{fill:rgba(56,189,248,.14);stroke:rgba(56,189,248,.48);stroke-width:2}.sensor-title{font-size:13px;font-weight:900;fill:var(--text)}.sensor-value{font-size:11px;font-weight:700;fill:var(--soft)}.fan-on{fill:rgba(34,197,94,.28);stroke:#22c55e}.fan-off{fill:rgba(148,163,184,.12);stroke:rgba(148,163,184,.5)}.led-on{fill:rgba(250,204,21,.35);stroke:#facc15}.led-off{fill:rgba(148,163,184,.12);stroke:rgba(148,163,184,.5)}.map-ripple{opacity:0;transform-origin:center}.map-ripple.active{opacity:1;animation:ripple 1.4s infinite}.map-ripple.a{transform-origin:104px 205px}.map-ripple.b{transform-origin:416px 265px}@keyframes ripple{0%{transform:scale(.65);opacity:.8}100%{transform:scale(1.55);opacity:0}}
    .maintenance-grid{display:grid;grid-template-columns:repeat(3,minmax(230px,1fr));gap:12px}.maint-title{font-size:18px;font-weight:900;margin-bottom:8px}.maint-hours{font-size:34px;font-weight:1000;letter-spacing:-.04em}.maint-bar{height:12px;border-radius:999px;background:rgba(2,6,23,.65);border:1px solid var(--border);overflow:hidden;margin:12px 0}.light-mode .maint-bar{background:rgba(226,232,240,.9)}.maint-fill{height:100%;width:0%;background:linear-gradient(90deg,#22c55e,#38bdf8);border-radius:999px}.maint-fill.warn{background:linear-gradient(90deg,#f59e0b,#facc15)}.maint-fill.danger{background:linear-gradient(90deg,#ef4444,#fb7185)}.widget-card{position:relative}.widget-hide{position:absolute;top:10px;right:10px;border:1px solid var(--border);background:rgba(15,23,42,.55);color:var(--text);border-radius:999px;width:25px;height:25px;display:grid;place-items:center;cursor:pointer;font-weight:900;opacity:0;pointer-events:none;transition:.18s}.widget-edit-mode .widget-hide{opacity:.7;pointer-events:auto}.widget-edit-mode .widget-card{cursor:grab}.widget-edit-mode .widget-card:active{cursor:grabbing}.widget-hide:hover{opacity:1}.light-mode .widget-hide{background:#fff}.widget-tools{display:flex;gap:8px;flex-wrap:wrap;margin:-2px 0 12px;align-items:center}.dragging{opacity:.55;outline:2px dashed rgba(56,189,248,.65)}
    @media(max-width:1120px){.insight-grid,.maintenance-grid{grid-template-columns:1fr}.grid{grid-template-columns:repeat(2,minmax(230px,1fr))}.hero-status-row{grid-template-columns:repeat(2,minmax(160px,1fr))}.two-col{grid-template-columns:1fr}.settings-grid{grid-template-columns:repeat(2,minmax(170px,1fr))}}@media(max-width:760px){.app{padding:12px}.hero-top,.grid,.relay-grid,.chart-grid,.settings-grid,.hero-status-row{grid-template-columns:1fr}.hero-actions{justify-content:flex-start}.brand{align-items:flex-start}.quick-nav{justify-content:flex-start;overflow-x:auto;flex-wrap:nowrap;padding:8px}.quick-nav a{white-space:nowrap;font-size:12px;padding:8px 10px}.toast-container{left:12px;right:12px;top:12px;max-width:calc(100vw - 24px)}}
  </style>
</head>
<body>
  <div class="toast-container" id="toastContainer"></div>
  <div class="connection-overlay" id="connectionOverlay"><div class="overlay-box"><h2>Bağlantı Koptu</h2><p>ESP32 panelinden veri alınamıyor. Yeniden bağlanılıyor. Cihazın açık ve aynı Wi‑Fi ağına bağlı olduğundan emin olun.</p></div></div>
  <main class="app">
    <section class="hero">
      <div class="hero-top">
        <div class="brand"><div class="brand-logo"><svg viewBox="0 0 24 24"><path d="M4 13c0-4.4 3.6-8 8-8s8 3.6 8 8"></path><path d="M5 13h14"></path><path d="M8 13v5"></path><path d="M16 13v5"></path><path d="M9 18h6"></path><path d="M12 5v-2"></path></svg></div><div><h1>Dijital Kangal</h1><p>Ahır Takip ve Kontrol Paneli</p></div></div>
        <div class="hero-actions"><button class="btn btn-auto" onclick="setMode('auto')">Otomatik</button><button class="btn btn-manual" onclick="setMode('manual')">Manuel</button><button class="btn btn-neutral" onclick="toggleFieldMode()">Saha Modu</button><button class="btn btn-theme" onclick="toggleTheme()" id="themeButton">☀️ Tema</button><button class="btn btn-export" onclick="exportAllCsv()">CSV</button><button class="btn btn-full" onclick="toggleFullscreen()">Tam Ekran</button></div>
      </div>
      <div class="hero-status-row"><div class="status-pill"><div class="pill-label">Çalışma Modu</div><div class="pill-value" id="mode">-</div></div><div class="status-pill"><div class="pill-label">Son Veri</div><div class="pill-value" id="lastSeen">Bekleniyor</div></div><div class="status-pill"><div class="pill-label">Bağlantı</div><div class="pill-value" id="wifiInfo">-</div></div><div class="status-pill"><div class="pill-label">Sistem Süresi</div><div class="pill-value" id="uptimeInfo">-</div></div><div class="status-pill"><div class="pill-label">ESP32 Saati</div><div class="pill-value" id="timeInfo">-</div></div></div>
    </section>
    <nav class="quick-nav" aria-label="Hızlı menü">
      <a href="#smart">Akıllı Bakış</a>
      <a href="#live">Canlı Durum</a>
      <a href="#manual">Manuel Kontrol</a>
      <a href="#settings">Ayarlar</a>
      <a href="#health">Sistem Sağlığı</a>
      <a href="#maintenance">Bakım</a>
      <a href="#events">Uyarı Geçmişi</a>
      <a href="#charts">Grafikler</a>
    </nav>
    <section class="main-summary" id="mainSummary"><div class="summary-header"><h2>Ahır Durumu</h2><span id="summaryBadge" class="badge badge-info">Veri bekleniyor</span></div><div class="summary-title" id="summaryTitle">Sensörlerden ilk ölçüm alınıyor...</div><div class="summary-detail" id="summaryDetail">Ahır ortamı kontrol ediliyor.</div></section>
    <div class="section-title" id="smart">Akıllı Bakış</div>
    <section class="insight-grid">
      <div class="score-card"><h3>Ahır Sağlık Skoru</h3><div class="score-wrap"><div class="score-circle" id="healthScoreCircle"><div class="score-inner"><div class="score-number" id="healthScoreNumber">--</div><div class="score-label" id="healthScoreLabel">Veri bekleniyor</div></div></div></div><div class="score-note" id="healthScoreNote">Sıcaklık, nem, metan, ses, su ve sensör durumları birlikte değerlendirilir.</div></div>
      <div class="map-card"><h3>2D Ahır Haritası</h3><svg class="barn-svg" viewBox="0 0 520 640" preserveAspectRatio="xMidYMid meet" role="img" aria-label="Ahır krokisi"><text x="260" y="28" text-anchor="middle" class="map-sub" id="mapStatusText">Yerleşim: üst fan, alt fan, sol duvar su-ses-DHT-MQ, sağ duvar MQ-DHT-ses, orta LED.</text><rect class="barn-frame" x="110" y="48" width="300" height="540" rx="28"/><rect id="mapLeftZone" class="zone-left" x="128" y="125" width="112" height="348" rx="22"/><rect id="mapRightZone" class="zone-right" x="280" y="125" width="112" height="348" rx="22"/><text x="184" y="156" text-anchor="middle" class="map-label">Sol Bölme</text><text x="336" y="156" text-anchor="middle" class="map-label">Sağ Bölme</text><text x="184" y="176" text-anchor="middle" class="map-tiny">DHT22-1 • Fan 1</text><text x="336" y="176" text-anchor="middle" class="map-tiny">DHT22-2 • Fan 2</text><rect id="fan1Map" class="fan-off" x="210" y="60" width="100" height="36" rx="15"/><text x="260" y="83" text-anchor="middle" class="map-sub">Üst Fan</text><rect id="fan2Map" class="fan-off" x="205" y="548" width="100" height="36" rx="15"/><text x="255" y="571" text-anchor="middle" class="map-sub">Alt Fan</text><g class="map-device" id="ldrMap"><rect x="315" y="548" width="110" height="36" rx="15"/><text x="370" y="571" text-anchor="middle" class="map-sub">Işık / LDR</text></g><g id="waterMap" class="map-device"><rect x="38" y="130" width="126" height="42" rx="12"/><text x="101" y="154" text-anchor="middle" class="sensor-title">Su</text><text x="101" y="167" text-anchor="middle" class="sensor-value">Sol duvar</text></g><g class="sensor-box"><rect x="38" y="188" width="126" height="42" rx="12"/><text x="101" y="212" text-anchor="middle" class="sensor-title">Ses A</text><text x="101" y="225" text-anchor="middle" class="sensor-value">Kapı / hareket</text></g><g class="sensor-box"><rect x="38" y="246" width="126" height="42" rx="12"/><text x="101" y="270" text-anchor="middle" class="sensor-title">DHT22-1</text><text x="101" y="283" text-anchor="middle" class="sensor-value">Sıcaklık / nem</text></g><g class="sensor-box"><rect x="38" y="304" width="126" height="42" rx="12"/><text x="101" y="328" text-anchor="middle" class="sensor-title">MQ-4 Sol</text><text x="101" y="341" text-anchor="middle" class="sensor-value">Gaz</text></g><g class="sensor-box"><rect x="356" y="130" width="126" height="42" rx="12"/><text x="419" y="154" text-anchor="middle" class="sensor-title">MQ-4 Sağ</text><text x="419" y="167" text-anchor="middle" class="sensor-value">Gaz</text></g><g class="sensor-box"><rect x="356" y="198" width="126" height="42" rx="12"/><text x="419" y="222" text-anchor="middle" class="sensor-title">DHT22-2</text><text x="419" y="235" text-anchor="middle" class="sensor-value">Sıcaklık / nem</text></g><g class="sensor-box"><rect x="356" y="266" width="126" height="42" rx="12"/><text x="419" y="290" text-anchor="middle" class="sensor-title">Ses B</text><text x="419" y="303" text-anchor="middle" class="sensor-value">Kapı / hareket</text></g><line x1="260" y1="96" x2="260" y2="548" stroke="rgba(148,163,184,.28)" stroke-width="2"/><line x1="164" y1="151" x2="128" y2="151" stroke="rgba(56,189,248,.32)" stroke-width="2"/><line x1="392" y1="151" x2="356" y2="151" stroke="rgba(56,189,248,.32)" stroke-width="2"/><circle id="rippleA" class="map-ripple a" cx="101" cy="209" r="30" fill="none" stroke="#a78bfa" stroke-width="5"/><circle id="rippleB" class="map-ripple b" cx="419" cy="287" r="30" fill="none" stroke="#22c55e" stroke-width="5"/><circle id="ledMap" class="led-off" cx="260" cy="330" r="38"/><text x="260" y="327" text-anchor="middle" class="map-label">LED</text><text x="260" y="351" text-anchor="middle" class="map-tiny">Orta bölüm</text></svg></div>
    </section>
    <div class="widget-tools"><button id="editWidgetsBtn" class="btn btn-neutral btn-small" onclick="toggleWidgetEditMode()">Kart Düzenleme: Kapalı</button><button class="btn btn-neutral btn-small" onclick="showAllWidgets()">Gizlenen Kartları Göster</button><button class="btn btn-neutral btn-small" onclick="resetWidgetLayout()">Kart Sırasını Sıfırla</button><span class="sub">Kart gizleme ve sürükle-bırak sadece Düzenleme Modu açıkken kullanılabilir.</span></div>
    <div class="section-title" id="live">Canlı Durum</div>
    <section class="grid">
      <div class="card" id="generalCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"></path><path d="M9 12l2 2 4-5"></path></svg></div><h3>Genel Durum</h3></div><span id="generalBadge" class="badge badge-info">-</span></div><div class="value" id="general">-</div><div class="sub" id="generalStatus">-</div></div>
      <div class="card" id="tempCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M14 14.76V5a2 2 0 0 0-4 0v9.76a4 4 0 1 0 4 0z"></path></svg></div><h3>Ahır Sıcaklığı</h3></div><span id="tempBadge" class="badge badge-info">-</span></div><div class="value" id="avg">-</div><div class="bar"><div class="bar-fill" id="tempBar"></div></div><div class="sub" id="avgStatus">-</div></div>
      <div class="card" id="weatherCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M17.5 19H8a5 5 0 1 1 1.2-9.85A6 6 0 0 1 20 12.5A3.5 3.5 0 0 1 17.5 19z"></path></svg></div><h3>Dış Hava</h3></div><span id="weatherBadge" class="badge badge-info">API</span></div><div class="value" id="weatherTemp">-</div><div class="sub" id="weatherStatus">Hava durumu bekleniyor...</div></div>
      <div class="card" id="gasCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M12 2s5 5.2 5 10a5 5 0 0 1-10 0c0-4.8 5-10 5-10z"></path></svg></div><h3>Metan Gazı</h3></div><span id="gasBadge" class="badge badge-info">-</span></div><div class="value" id="mq4">-</div><div class="bar"><div class="bar-fill" id="gasBar"></div></div><div class="sub" id="mq4Status">-</div></div>
      <div class="card" id="soundCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M4 9v6h4l5 4V5L8 9H4z"></path><path d="M16 9.5a3.5 3.5 0 0 1 0 5"></path></svg></div><h3>Ses Hareketliliği</h3></div><span id="soundBadge" class="badge badge-info">-</span></div><div class="value" id="sound">-</div><div class="bar"><div class="bar-fill" id="soundBar"></div></div><div class="sub" id="soundStatus">-</div></div>
      <div class="card" id="lightCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="4"></circle><path d="M12 3v2"></path><path d="M12 19v2"></path><path d="M3 12h2"></path><path d="M19 12h2"></path></svg></div><h3>Aydınlatma</h3></div><span id="ldrBadge" class="badge badge-info">-</span></div><div class="value" id="ldr">-</div><div class="bar"><div class="bar-fill" id="ldrBar"></div></div><div class="sub" id="ldrStatus">-</div></div>
      <div class="card" id="waterCard"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M12 2s7 7.2 7 13a7 7 0 0 1-14 0c0-5.8 7-13 7-13z"></path></svg></div><h3>Su Seviyesi</h3></div><span id="waterBadge" class="badge badge-info">-</span></div><div class="value" id="water">-</div><div class="sub" id="waterStatus">-</div></div>
      <div class="card"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M4 4h16v16H4z"></path><path d="M8 9h8"></path><path d="M8 15h5"></path></svg></div><h3>DHT22-1</h3></div><span class="badge badge-info">Ölçüm</span></div><div class="value" id="dht1">-</div><div class="sub" id="dht1Status">-</div></div>
      <div class="card"><div class="card-head"><div class="title-wrap"><div class="icon"><svg viewBox="0 0 24 24"><path d="M4 4h16v16H4z"></path><path d="M8 9h8"></path><path d="M8 15h5"></path></svg></div><h3>DHT22-2</h3></div><span class="badge badge-info">Ölçüm</span></div><div class="value" id="dht2">-</div><div class="sub" id="dht2Status">-</div></div>
    </section>
    <div class="section-title" id="manual">Manuel Kontrol</div>
    <section class="relay-grid"><div class="relay-card"><div class="relay-title">Fan 1</div><div class="relay-state" id="fan1State">-</div><div class="relay-actions"><button class="btn btn-auto" onclick="setRelay('fan1',1)">Fan 1’i Aç</button><button class="btn btn-off" onclick="setRelay('fan1',0)">Kapat</button></div></div><div class="relay-card"><div class="relay-title">Fan 2</div><div class="relay-state" id="fan2State">-</div><div class="relay-actions"><button class="btn btn-auto" onclick="setRelay('fan2',1)">Fan 2’yi Aç</button><button class="btn btn-off" onclick="setRelay('fan2',0)">Kapat</button></div></div><div class="relay-card"><div class="relay-title">LED Aydınlatma</div><div class="relay-state" id="ledState">-</div><div class="relay-actions"><button class="btn btn-auto" onclick="setRelay('led',1)">Aydınlatmayı Aç</button><button class="btn btn-off" onclick="setRelay('led',0)">Kapat</button></div></div></section>
    <div class="section-title" id="settings">Ayarlar ve Hızlı İşlemler</div>
    <section class="two-col"><div class="settings-card"><h3>Ahır Ayarları</h3><div class="settings-grid"><div><label>Fan Açma °C</label><input id="setFanOn" type="number" step="0.5"></div><div><label>Fan Kapatma °C</label><input id="setFanOff" type="number" step="0.5"></div><div><label>Metan Dikkat</label><input id="setGasWarn" type="number"></div><div><label>Metan Kritik</label><input id="setGasDanger" type="number"></div><div><label>Ses Hassasiyet</label><select id="setSensitivity"><option value="low">Düşük</option><option value="mid">Orta</option><option value="high">Yüksek</option></select></div><div><label>Karanlık Eşiği</label><input id="setLdr" type="number"></div><div><label>LED Başlangıç</label><input id="setLedStart" type="time"></div><div><label>LED Bitiş</label><input id="setLedEnd" type="time"></div><div><label>LED Açık Kalma (dk)</label><input id="setLedHold" type="number" min="1" max="180" step="1"></div><div><label>Su Sensörü</label><select id="setWaterEnabled"><option value="1">Aktif</option><option value="0">Pasif</option></select></div></div><div class="action-row"><button class="btn btn-auto" onclick="saveSettings()">Ayarları Kaydet</button><button class="btn btn-neutral" onclick="loadDefaults()">Önerilen Ayarlar</button></div></div>
    <div class="settings-card"><h3>Kalibrasyon ve Demo</h3><div class="sub">Sensörler farklı ahırlarda farklı değer verebilir. Kalibrasyon o anki ortamı referans alır.</div><div class="action-row"><button class="btn btn-manual" onclick="calibrate('sound')">Sessiz Ortamı Kaydet</button><button class="btn btn-manual" onclick="calibrate('gas')">Temiz Hava Gaz Referansı</button><button class="btn btn-manual" onclick="calibrate('ldr')">Işık Eşiğini Ayarla</button></div><div class="settings-grid" style="margin-top:12px"><div><label>Demo Senaryosu</label><select id="demoSelect"><option value="off">Kapalı</option><option value="gas">Metan Uyarısı</option><option value="water">Su Az</option><option value="sound">Yüksek Ses</option><option value="temp">Sıcaklık Artışı</option><option value="dark">Karanlık / LED</option></select></div><div style="align-self:end"><button class="btn btn-theme btn-wide" onclick="setDemo()">Demo Uygula</button></div></div></div></section>
    <div class="section-title" id="health">Sistem Sağlığı ve Özet</div>
    <section class="two-col"><div class="log-card settings-card"><h3>Sensör Sağlığı</h3><div class="health-list" id="healthList"></div></div><div class="log-card settings-card"><h3>Bugünkü Özet</h3><div class="daily-list" id="dailySummary"></div></div></section>
    <div class="section-title" id="maintenance">Akıllı Bakım</div>
    <section class="maintenance-grid">
      <div class="maintenance-card"><div class="maint-title">Fan 1 Bakımı</div><div class="maint-hours" id="fan1RunHours">0 saat</div><div class="maint-bar"><div class="maint-fill" id="fan1MaintFill"></div></div><div class="sub" id="fan1MaintText">Çalışma süresi hesaplanıyor.</div><div class="action-row"><button class="btn btn-neutral btn-small" onclick="resetMaintenance('fan1')">Bakım Yapıldı</button></div></div>
      <div class="maintenance-card"><div class="maint-title">Fan 2 Bakımı</div><div class="maint-hours" id="fan2RunHours">0 saat</div><div class="maint-bar"><div class="maint-fill" id="fan2MaintFill"></div></div><div class="sub" id="fan2MaintText">Çalışma süresi hesaplanıyor.</div><div class="action-row"><button class="btn btn-neutral btn-small" onclick="resetMaintenance('fan2')">Bakım Yapıldı</button></div></div>
      <div class="maintenance-card"><div class="maint-title">LED Aydınlatma Kontrolü</div><div class="maint-hours" id="ledRunHours">0 saat</div><div class="maint-bar"><div class="maint-fill" id="ledMaintFill"></div></div><div class="sub" id="ledMaintText">Çalışma süresi hesaplanıyor.</div><div class="action-row"><button class="btn btn-neutral btn-small" onclick="resetMaintenance('led')">Bakım Yapıldı</button></div></div>
    </section>
    <div class="section-title" id="events">Uyarı Geçmişi</div><section class="log-card settings-card"><div class="event-list" id="eventList"><div class="event-item"><span>Henüz kayıt yok.</span><span class="event-time">-</span></div></div><div class="action-row"><button class="btn btn-neutral btn-small" onclick="clearEvents()">Geçmişi Temizle</button></div></section>
    <div class="section-title" id="charts">Canlı Grafikler</div><section class="chart-grid"><div class="chart-card"><div class="chart-title">Sıcaklık <span class="chart-tools"><span class="chart-value" id="tempChartValue">-</span><button class="small-icon-btn" onclick="exportChartCsv('temp')">CSV</button></span></div><canvas id="tempChart" width="680" height="260"></canvas></div><div class="chart-card"><div class="chart-title">Metan Gazı <span class="chart-tools"><span class="chart-value" id="gasChartValue">-</span><button class="small-icon-btn" onclick="exportChartCsv('gas')">CSV</button></span></div><canvas id="gasChart" width="680" height="260"></canvas></div><div class="chart-card"><div class="chart-title">A Kapısı Ses Farkı <span class="chart-tools"><span class="chart-value" id="soundAChartValue">-</span><button class="small-icon-btn" onclick="exportChartCsv('soundA')">CSV</button></span></div><canvas id="soundAChart" width="680" height="260"></canvas></div><div class="chart-card"><div class="chart-title">B Kapısı Ses Farkı <span class="chart-tools"><span class="chart-value" id="soundBChartValue">-</span><button class="small-icon-btn" onclick="exportChartCsv('soundB')">CSV</button></span></div><canvas id="soundBChart" width="680" height="260"></canvas></div><div class="chart-card"><div class="chart-title">Işık Seviyesi <span class="chart-tools"><span class="chart-value" id="ldrChartValue">-</span><button class="small-icon-btn" onclick="exportChartCsv('ldr')">CSV</button></span></div><canvas id="ldrChart" width="680" height="260"></canvas></div></section>
    <div class="footer">Dijital Kangal Ahır Takip Paneli | IN2 Fan 2 | IN3 LED | IN4 Fan 1</div>
  </main>
<script>
const historyLimit=36,maxFullRows=300;const histories={temp:[],gas:[],soundA:[],soundB:[],ldr:[]};const fullRows=[];const chartConfig={temp:{canvasId:"tempChart",max:45,label:"Ahır sıcaklığı",unit:"°C",strokeA:"#38bdf8",strokeB:"#22c55e",fill:"rgba(56,189,248,.25)",valueId:"tempChartValue",exportName:"sicaklik"},gas:{canvasId:"gasChart",max:2500,label:"Metan gazı",unit:"",strokeA:"#facc15",strokeB:"#ef4444",fill:"rgba(250,204,21,.24)",valueId:"gasChartValue",exportName:"metan_gazi"},soundA:{canvasId:"soundAChart",max:500,label:"A Kapısı ses farkı",unit:"",strokeA:"#a78bfa",strokeB:"#38bdf8",fill:"rgba(167,139,250,.22)",valueId:"soundAChartValue",exportName:"a_kapisi_ses"},soundB:{canvasId:"soundBChart",max:500,label:"B Kapısı ses farkı",unit:"",strokeA:"#22c55e",strokeB:"#38bdf8",fill:"rgba(34,197,94,.22)",valueId:"soundBChartValue",exportName:"b_kapisi_ses"},ldr:{canvasId:"ldrChart",max:4095,label:"Işık seviyesi",unit:"",strokeA:"#facc15",strokeB:"#22c55e",fill:"rgba(250,204,21,.22)",valueId:"ldrChartValue",exportName:"isik"}};
const WEATHER_LAT=38.7316,WEATHER_LON=41.4848,WEATHER_CITY="Muş",WEATHER_UPDATE_INTERVAL_MS=60000;let lastWeatherFetch=null,lastSuccessfulFetch=null,connectionFailCount=0,settingsFilled=false,lastValues={};let lastState={};let events=JSON.parse(localStorage.getItem("dkEvents")||"[]");let daily=JSON.parse(localStorage.getItem("dkDaily")||"{}");const todayKey=new Date().toLocaleDateString("tr-TR");if(daily.date!==todayKey)daily={date:todayKey,maxTemp:0,maxGas:0,fan1:0,fan2:0,led:0,water:0,gas:0,sound:0};const lastCritical={gasDanger:false,waterLow:false,stressRisk:false,tempVeryHigh:false,tempDifferenceWarning:false};

let widgetPrepared=false, draggedWidget=null, widgetEditMode=localStorage.getItem('dkWidgetEdit')==='1';
function escId(s){return String(s||'kart').toLowerCase().replaceAll('ı','i').replaceAll('ğ','g').replaceAll('ü','u').replaceAll('ş','s').replaceAll('ö','o').replaceAll('ç','c').replace(/[^a-z0-9]+/g,'_').replace(/^_|_$/g,'')}
function setWidgetEditMode(on,silent=false){widgetEditMode=!!on;document.body.classList.toggle('widget-edit-mode',widgetEditMode);localStorage.setItem('dkWidgetEdit',widgetEditMode?'1':'0');document.querySelectorAll('section.grid .card').forEach(c=>c.draggable=widgetEditMode);let b=document.getElementById('editWidgetsBtn');if(b)b.innerText='Kart Düzenleme: '+(widgetEditMode?'Açık':'Kapalı');if(!silent)addToast(widgetEditMode?'Kart düzenleme modu açıldı. Sürükleyebilir veya × ile gizleyebilirsin.':'Kart düzenleme modu kapatıldı.','info')}
function toggleWidgetEditMode(){setWidgetEditMode(!widgetEditMode)}
function prepareWidgets(){if(widgetPrepared)return;widgetPrepared=true;let grid=document.querySelector('section.grid');if(!grid)return;let cards=[...grid.querySelectorAll('.card')];cards.forEach((card,idx)=>{let title=card.querySelector('h3')?.innerText||('Kart '+idx);let id=escId(title+'_'+idx);card.dataset.widget=id;card.classList.add('widget-card');card.draggable=widgetEditMode;let b=document.createElement('button');b.className='widget-hide';b.type='button';b.title='Kartı gizle';b.innerText='×';b.onclick=(e)=>{e.stopPropagation();hideWidget(id)};card.appendChild(b);card.addEventListener('dragstart',()=>{if(!widgetEditMode)return;draggedWidget=card;card.classList.add('dragging')});card.addEventListener('dragend',()=>{card.classList.remove('dragging');if(widgetEditMode)saveWidgetOrder()});card.addEventListener('dragover',e=>{if(widgetEditMode)e.preventDefault()});card.addEventListener('drop',e=>{if(!widgetEditMode)return;e.preventDefault();if(draggedWidget&&draggedWidget!==card){let all=[...grid.querySelectorAll('.card')];let a=all.indexOf(draggedWidget),b=all.indexOf(card);if(a<b)card.after(draggedWidget);else card.before(draggedWidget);saveWidgetOrder()}})});applyWidgetPrefs();setWidgetEditMode(widgetEditMode,true)}
function hiddenWidgets(){return JSON.parse(localStorage.getItem('dkHiddenWidgets')||'[]')}
function saveHiddenWidgets(a){localStorage.setItem('dkHiddenWidgets',JSON.stringify(a))}
function hideWidget(id){let h=hiddenWidgets();if(!h.includes(id))h.push(id);saveHiddenWidgets(h);applyWidgetPrefs();addToast('Kart gizlendi. İstersen Gizlenen Kartları Göster ile geri alabilirsin.','info')}
function showAllWidgets(){saveHiddenWidgets([]);applyWidgetPrefs();addToast('Tüm kartlar gösterildi.','success')}
function saveWidgetOrder(){let ids=[...document.querySelectorAll('section.grid .card')].map(c=>c.dataset.widget);localStorage.setItem('dkWidgetOrder',JSON.stringify(ids))}
function resetWidgetLayout(){localStorage.removeItem('dkWidgetOrder');saveHiddenWidgets([]);location.reload()}
function applyWidgetPrefs(){let grid=document.querySelector('section.grid');if(!grid)return;let order=JSON.parse(localStorage.getItem('dkWidgetOrder')||'[]');order.map(id=>grid.querySelector(`[data-widget="${id}"]`)).filter(Boolean).forEach(c=>grid.appendChild(c));let hidden=hiddenWidgets();[...grid.querySelectorAll('.card')].forEach(c=>c.classList.toggle('hidden',hidden.includes(c.dataset.widget)))}
function computeBarnScore(d){let score=100;if(!d.dht1Ok)score-=6;if(!d.dht2Ok)score-=6;if(d.tempVeryHigh)score-=20;else if(d.tempHigh)score-=9;if(d.tempDifferenceWarning)score-=8;if(d.gasDanger)score-=36;else if(d.gasWarning)score-=16;if(d.stressRisk)score-=20;else if(d.soundHigh)score-=8;if(d.waterSensorEnabled&&d.waterLow)score-=32;if(!d.waterSensorEnabled)score-=2;if(d.waterSensorEnabled&&d.waterLow)score=Math.min(score,64);if(d.gasDanger||d.stressRisk||d.tempVeryHigh)score=Math.min(score,58);return Math.max(0,Math.min(100,Math.round(score)))}
function updateHealthScore(d){let score=computeBarnScore(d),critical=(d.waterSensorEnabled&&d.waterLow)||d.gasDanger||d.stressRisk||d.tempVeryHigh,watched=!critical&&(d.gasWarning||d.soundHigh||d.tempHigh||d.tempDifferenceWarning||d.darkEnvironment||!d.dht1Ok||!d.dht2Ok),color='#22c55e',label='Mükemmel',note='Ahır ortamı genel olarak dengeli görünüyor.';if(critical){color='#ef4444';label='Kontrol Gerekli';note=(d.waterSensorEnabled&&d.waterLow)?'Su seviyesi düşük olduğu için genel sağlık durumu iyi sayılmaz. Öncelikle yalak ve su hattı kontrol edilmeli.':'Kritik seviyede uyarı var. Ahır içinde su, gaz, ses veya sıcaklık kaynaklı kontrol önerilir.'}else if(score>=90){color='#22c55e';label='Mükemmel';note='Ahır ortamı genel olarak dengeli görünüyor.'}else if(score>=70||watched){color='#f59e0b';label='İzlenmeli';note='Bazı değerler izlenmeli. Genel durum kabul edilebilir ancak küçük uyarılar mevcut.'}else{color='#ef4444';label='Kontrol Gerekli';note='Su, gaz, ses veya sıcaklık kaynaklı kontrol önerilir.'}let c=document.getElementById('healthScoreCircle');if(c){c.style.setProperty('--score',score);c.style.setProperty('--score-color',color)}healthScoreNumber.innerText=score;healthScoreLabel.innerText=label;healthScoreNote.innerText=note}
function updateBarnMap(d){let l=document.getElementById('mapLeftZone'),r=document.getElementById('mapRightZone');if(!l||!r)return;let leftWarn=d.dht1Ok&&d.temp1>=d.tempFanOn,leftDanger=d.dht1Ok&&d.temp1>=d.tempFanOn+1,rightWarn=d.dht2Ok&&d.temp2>=d.tempFanOn,rightDanger=d.dht2Ok&&d.temp2>=d.tempFanOn+1;l.classList.toggle('zone-warn',leftWarn&&!leftDanger);l.classList.toggle('zone-danger',leftDanger);r.classList.toggle('zone-warn',rightWarn&&!rightDanger);r.classList.toggle('zone-danger',rightDanger);fan1Map.setAttribute('class',d.fan1State?'fan-on':'fan-off');fan2Map.setAttribute('class',d.fan2State?'fan-on':'fan-off');ledMap.setAttribute('class',d.ledState?'led-on':'led-off');rippleA.classList.toggle('active',d.soundDiff1>=d.soundMediumLimit);rippleB.classList.toggle('active',d.soundDiff2>=d.soundMediumLimit);waterMap.setAttribute('class',(d.waterSensorEnabled&&d.waterLow)?'map-device zone-danger':'map-device');mapStatusText.textContent=`Üst/Alt fan aktifliği: ${d.fan1State?'üst çalışıyor':'üst kapalı'}, ${d.fan2State?'alt çalışıyor':'alt kapalı'} • Sol ${d.dht1Ok?Number(d.temp1).toFixed(1)+'°C':'Hata'} • Sağ ${d.dht2Ok?Number(d.temp2).toFixed(1)+'°C':'Hata'} • Su ${d.waterSensorEnabled?(d.waterLow?'düşük':'yeterli'):'pasif'}`}
function hoursText(sec){let h=Number(sec||0)/3600;return h<1?`${Math.round(h*60)} dk`:`${h.toFixed(1)} saat`}
function renderMaintenanceItem(prefix,sec,limit){let h=Number(sec||0)/3600,p=Math.min(100,(h/limit)*100),rem=Math.max(0,limit-h);let fill=document.getElementById(prefix+'MaintFill');if(!fill)return;document.getElementById(prefix+'RunHours').innerText=hoursText(sec);fill.style.width=p+'%';fill.className='maint-fill '+(p>=100?'danger':p>=80?'warn':'');let name=prefix==='led'?'LED aydınlatma':prefix==='fan1'?'Fan 1':'Fan 2';let txt=p>=100?`${name} bakım zamanı geldi. Filtre, pervane, bağlantı ve temizlik kontrol edilmeli.`:p>=80?`${name} bakımına yaklaşılıyor. Kalan yaklaşık ${rem.toFixed(1)} saat.`:`Bakım eşiği ${limit} saat. Kalan yaklaşık ${rem.toFixed(1)} saat.`;document.getElementById(prefix+'MaintText').innerText=txt}
function renderMaintenance(d){renderMaintenanceItem('fan1',d.fan1RunSec,d.fanMaintenanceHours);renderMaintenanceItem('fan2',d.fan2RunSec,d.fanMaintenanceHours);renderMaintenanceItem('led',d.ledRunSec,d.ledMaintenanceHours)}
async function resetMaintenance(target){try{let d=await(await fetch('/api/maintenance/reset?target='+target+'&ts='+Date.now())).json();processStatus(d,{silentCriticalToast:true});addToast((target==='fan1'?'Fan 1':target==='fan2'?'Fan 2':'LED')+' bakım sayacı sıfırlandı.','success');addEvent('Bakım sayacı sıfırlandı: '+target,'success')}catch(e){addToast('Bakım sayacı sıfırlanamadı.','danger')}}
function registerPwa(){if('serviceWorker' in navigator && (location.protocol==='https:'||location.hostname==='localhost')){navigator.serviceWorker.register('/sw.js').catch(()=>{})}}
function stateText(v){return v?"AÇIK":"KAPALI"}function formatUptime(sec){sec=Number(sec||0);let h=Math.floor(sec/3600),m=Math.floor(sec%3600/60),s=sec%60;return h>0?`${h} sa ${m} dk`:m>0?`${m} dk ${s} sn`:`${s} sn`}function secondsAgo(date){if(!date)return"Bekleniyor";let d=Math.floor((Date.now()-date.getTime())/1000);return d<=1?"az önce":`${d} sn önce`}function setBadge(id,text,type){let e=document.getElementById(id);if(e){e.innerText=text;e.className="badge "+type}}function setCardDanger(id,v){let e=document.getElementById(id);if(e)e.classList.toggle("danger",!!v)}function bumpIfChanged(id,t){let e=document.getElementById(id);if(!e)return;if(lastValues[id]!==t){e.innerText=t;lastValues[id]=t}}function setBar(id,val,max,type){let e=document.getElementById(id);if(!e)return;let p=Math.max(0,Math.min(100,(Number(val||0)/max)*100));e.style.width=p+"%";e.style.background=type==="danger"?"linear-gradient(90deg,#ef4444,#fb7185)":type==="warn"?"linear-gradient(90deg,#facc15,#fde68a)":"linear-gradient(90deg,#22c55e,#86efac)"}
function addToast(msg,type="info"){let c=document.getElementById("toastContainer"),t=document.createElement("div");t.className="toast "+type;t.innerText=msg;c.appendChild(t);requestAnimationFrame(()=>t.classList.add("show"));setTimeout(()=>{t.classList.remove("show");setTimeout(()=>t.remove(),400)},5500)}
function addEvent(msg,type="info"){events.unshift({time:new Date().toLocaleTimeString("tr-TR",{hour:"2-digit",minute:"2-digit",second:"2-digit"}),msg,type});events=events.slice(0,30);localStorage.setItem("dkEvents",JSON.stringify(events));renderEvents()}function renderEvents(){let l=document.getElementById("eventList");if(!l)return;l.innerHTML=events.length?events.map(e=>`<div class="event-item"><span>${e.type==="danger"?"⚠️":e.type==="success"?"✅":"ℹ️"} ${e.msg}</span><span class="event-time">${e.time}</span></div>`).join(""):'<div class="event-item"><span>Henüz kayıt yok.</span><span class="event-time">-</span></div>'}function clearEvents(){events=[];localStorage.removeItem("dkEvents");renderEvents();addToast("Uyarı geçmişi temizlendi.","info")}
function pushHistory(k,v,t){histories[k].push({t,v:Number(v||0)});if(histories[k].length>historyLimit)histories[k].shift()}function pushFullRow(d,t){fullRows.push({zaman:t.toLocaleString("tr-TR"),sicaklik:Number(d.avgTemp||0).toFixed(1),nem:Number(d.avgHum||0).toFixed(1),mq1:d.mq4Value1,mq2:d.mq4Value2,mq_ortalama:d.mq4Avg,a_ses_farki:d.soundDiff1,b_ses_farki:d.soundDiff2,ldr:d.ldrValue,su:d.waterValue,fan1:stateText(d.fan1State),fan2:stateText(d.fan2State),led:stateText(d.ledState),mod:d.autoMode?"OTOMATIK":"MANUEL",saat:d.currentTime||""});if(fullRows.length>maxFullRows)fullRows.shift()}
function roundedPath(ctx,pts){if(pts.length<2)return;ctx.beginPath();ctx.moveTo(pts[0].x,pts[0].y);for(let i=1;i<pts.length-1;i++){ctx.quadraticCurveTo(pts[i].x,pts[i].y,(pts[i].x+pts[i+1].x)/2,(pts[i].y+pts[i+1].y)/2)}ctx.lineTo(pts[pts.length-1].x,pts[pts.length-1].y)}function drawChart(k){let cfg=chartConfig[k],data=histories[k],cv=document.getElementById(cfg.canvasId);if(!cv)return;let ctx=cv.getContext("2d"),w=cv.width,h=cv.height,light=document.body.classList.contains("light-mode");ctx.clearRect(0,0,w,h);let bg=ctx.createLinearGradient(0,0,0,h);bg.addColorStop(0,light?"#f8fafc":"#0f172a");bg.addColorStop(1,light?"#e2e8f0":"#020617");ctx.fillStyle=bg;ctx.fillRect(0,0,w,h);ctx.strokeStyle=light?"rgba(15,23,42,.1)":"rgba(148,163,184,.12)";for(let i=1;i<5;i++){let y=h/5*i;ctx.beginPath();ctx.moveTo(14,y);ctx.lineTo(w-14,y);ctx.stroke()}ctx.fillStyle=light?"#334155":"#cbd5e1";ctx.font="600 14px Arial";ctx.fillText(cfg.label,18,24);if(data.length<1)return;let px=18,pt=42,pb=34,uw=w-px*2,uh=h-pt-pb;let pts=data.map((r,i)=>({x:data.length===1?px:px+uw/Math.max(1,historyLimit-1)*i,y:pt+uh-Math.max(0,Math.min(1,r.v/cfg.max))*uh}));let lg=ctx.createLinearGradient(0,0,w,0);lg.addColorStop(0,cfg.strokeA);lg.addColorStop(1,cfg.strokeB);if(pts.length>=2){roundedPath(ctx,pts);ctx.lineTo(pts.at(-1).x,h-pb);ctx.lineTo(pts[0].x,h-pb);ctx.closePath();ctx.fillStyle=cfg.fill;ctx.fill();roundedPath(ctx,pts);ctx.strokeStyle=lg;ctx.lineWidth=4;ctx.shadowColor=cfg.strokeA;ctx.shadowBlur=12;ctx.stroke();ctx.shadowBlur=0}let last=data.at(-1),p=pts.at(-1);ctx.beginPath();ctx.arc(p.x,p.y,5,0,Math.PI*2);ctx.fillStyle=cfg.strokeB;ctx.fill();ctx.fillStyle=light?"#0f172a":"#f8fafc";ctx.font="800 16px Arial";ctx.fillText(`${last.v}${cfg.unit||""}`,18,h-12);let ve=document.getElementById(cfg.valueId);if(ve)ve.innerText=`${last.v}${cfg.unit||""}`}function drawAllCharts(){Object.keys(chartConfig).forEach(drawChart)}
function exportChartCsv(k){let cfg=chartConfig[k],rows=histories[k];if(!rows.length){addToast("İndirilecek grafik verisi yok.","warn");return}let csv="Zaman,Deger\n";rows.forEach(r=>csv+=`"${r.t.toLocaleString("tr-TR")}",${r.v}\n`);downloadCsv(`dijital_kangal_${cfg.exportName}.csv`,csv)}function exportAllCsv(){if(!fullRows.length){addToast("İndirilecek veri yok.","warn");return}let h=Object.keys(fullRows[0]);let csv=h.join(",")+"\n";fullRows.forEach(r=>csv+=h.map(x=>`"${String(r[x]).replaceAll('"','""')}"`).join(",")+"\n");downloadCsv("dijital_kangal_tum_veriler.csv",csv)}function downloadCsv(name,content){let b=new Blob(["\uFEFF"+content],{type:"text/csv;charset=utf-8;"}),u=URL.createObjectURL(b),a=document.createElement("a");a.href=u;a.download=name;document.body.appendChild(a);a.click();setTimeout(()=>{a.remove();URL.revokeObjectURL(u)},100)}
function levelOf(d){if(d.gasDanger||d.waterLow||d.stressRisk||d.tempVeryHigh)return"critical";if(d.gasWarning||d.soundHigh||d.tempHigh||d.tempDifferenceWarning||d.darkEnvironment)return"warn";return"ok"}function warningText(d){let r=[];if(d.gasDanger)r.push("metan seviyesi kritik");else if(d.gasWarning)r.push("metan seviyesi yükseliyor");if(d.waterLow)r.push("su seviyesi düşük");if(d.stressRisk)r.push("ses hareketliliği çok yüksek");else if(d.soundHigh)r.push("yüksek ses algılandı");if(d.tempDifferenceWarning)r.push("ahır içinde sıcaklık farkı yüksek");if(r.length===0)return"Ahır ortamı normal görünüyor.";return"Kontrol önerilir: "+r.join(", ")+"."}function updateMainSummary(d){let l=levelOf(d),s=document.getElementById("mainSummary");s.className="main-summary"+(l==="critical"?" critical":l==="warn"?" warning":"");if(l==="critical"){document.getElementById("summaryTitle").innerText="Ahırda kontrol edilmesi gereken durum var.";setBadge("summaryBadge","Kontrol Gerekli","badge-danger")}else if(l==="warn"){document.getElementById("summaryTitle").innerText="Bazı değerler dikkat seviyesinde.";setBadge("summaryBadge","Dikkat","badge-warn")}else{document.getElementById("summaryTitle").innerText="Ahır ortamı normal aralıkta.";setBadge("summaryBadge","Normal","badge-ok")}document.getElementById("summaryDetail").innerText=`Sıcaklık ${Number(d.avgTemp).toFixed(1)} °C, nem ${Number(d.avgHum).toFixed(1)} %. Metan ortalaması ${d.mq4Avg}. A Kapısı ses farkı ${d.soundDiff1}, B Kapısı ses farkı ${d.soundDiff2}. ${warningText(d)} Fan 1 ${stateText(d.fan1State)}, Fan 2 ${stateText(d.fan2State)}, LED ${stateText(d.ledState)}.`}
function notifyChanges(d){if(d.gasDanger&&!lastCritical.gasDanger){addToast("Metan seviyesi kritik. Ahır havalandırması kontrol edilmeli.","danger");addEvent("Metan seviyesi kritik","danger");daily.gas++}if(d.waterLow&&!lastCritical.waterLow){addToast("Su seviyesi düşük. Yalak kontrol edilmeli.","danger");addEvent("Su seviyesi düşük","danger");daily.water++}if(d.stressRisk&&!lastCritical.stressRisk){addToast("Ses hareketliliği yüksek. Ahır kontrol edilmeli.","danger");addEvent("Ses hareketliliği yüksek","danger");daily.sound++}if(d.tempVeryHigh&&!lastCritical.tempVeryHigh){addToast("Sıcaklık yükseldi. Fan kontrolü önerilir.","warn");addEvent("Sıcaklık yükseldi","warn")}lastCritical.gasDanger=d.gasDanger;lastCritical.waterLow=d.waterLow;lastCritical.stressRisk=d.stressRisk;lastCritical.tempVeryHigh=d.tempVeryHigh;lastCritical.tempDifferenceWarning=d.tempDifferenceWarning}
function renderHealth(d){let items=[['DHT22-1',d.dht1Ok?'Bağlı':'Okunamadı',d.dht1Ok?'status-ok':'status-danger'],['DHT22-2',d.dht2Ok?'Bağlı':'Okunamadı',d.dht2Ok?'status-ok':'status-danger'],['MQ-4 Gaz Sensörleri',d.mq4Max>0?'Veri alınıyor':'Kontrol et',d.mq4Max>0?'status-ok':'status-warn'],['Ses Sensörleri',d.soundValue1>=0&&d.soundValue2>=0?'Aktif':'Kontrol et','status-ok'],['Su Sensörü',d.waterSensorEnabled?'Aktif':'Pasif',d.waterSensorEnabled?'status-ok':'status-warn'],['LED Saat Kısıtı',d.ledTimeControlEnabled?d.ledAllowedRange:'Pasif',d.ledTimeControlEnabled?'status-ok':'status-warn'],['LED Açık Kalma',`${d.ledHoldMinutes} dk`,d.ledHoldActive?'status-warn':'status-ok'],['Bağlantı',d.apMode?'AP Modu':(d.wifiRssi>-900?'Wi‑Fi':'Yok'),d.wifiRssi>-900||d.apMode?'status-ok':'status-danger'],['Demo Modu',d.demoMode?d.demoScenario:'Kapalı',d.demoMode?'status-warn':'status-ok']];document.getElementById('healthList').innerHTML=items.map(i=>`<div class="health-item"><span>${i[0]}</span><span class="tag ${i[2]}">${i[1]}</span></div>`).join("")}function renderDaily(){localStorage.setItem("dkDaily",JSON.stringify(daily));document.getElementById('dailySummary').innerHTML=[['En yüksek sıcaklık',`${Number(daily.maxTemp||0).toFixed(1)} °C`],['En yüksek metan',daily.maxGas||0],['Fan 1 değişim',daily.fan1||0],['Fan 2 değişim',daily.fan2||0],['LED değişim',daily.led||0],['Su uyarısı',daily.water||0],['Metan uyarısı',daily.gas||0],['Ses uyarısı',daily.sound||0]].map(x=>`<div class="daily-item"><span>${x[0]}</span><span class="tag">${x[1]}</span></div>`).join("")}
function fillSettings(d){if(settingsFilled)return;document.getElementById('setFanOn').value=d.tempFanOn;document.getElementById('setFanOff').value=d.tempFanOff;document.getElementById('setGasWarn').value=d.mq4Warning;document.getElementById('setGasDanger').value=d.mq4Danger;document.getElementById('setLdr').value=d.ldrDarkLimit;document.getElementById('setWaterEnabled').value=d.waterSensorEnabled?"1":"0";document.getElementById('setLedStart').value=d.ledStart||"06:30";document.getElementById('setLedEnd').value=d.ledEnd||"23:00";document.getElementById('setLedHold').value=d.ledHoldMinutes||10;let s=d.soundHighLimit<=90?'high':d.soundHighLimit<=140?'mid':'low';document.getElementById('setSensitivity').value=s;settingsFilled=true}function sensitivityParams(v){return v==='high'?{medium:40,high:85,stress:500,hits:3}:v==='mid'?{medium:60,high:120,stress:750,hits:4}:{medium:100,high:220,stress:900,hits:5}}async function saveSettings(){let st=document.getElementById('setLedStart').value||'06:30',en=document.getElementById('setLedEnd').value||'23:00',sp=sensitivityParams(document.getElementById('setSensitivity').value);let q=new URLSearchParams({fanOn:setFanOn.value,fanOff:setFanOff.value,gasWarn:setGasWarn.value,gasDanger:setGasDanger.value,ldr:setLdr.value,water:setWaterEnabled.value,ledStart:st,ledEnd:en,ledHold:setLedHold.value,soundMedium:sp.medium,soundHigh:sp.high,soundStress:sp.stress,soundHits:sp.hits});try{let r=await fetch('/api/settings?'+q+'&ts='+Date.now());let d=await r.json();settingsFilled=false;processStatus(d,{silentCriticalToast:true});addToast('Ayarlar kaydedildi.','success');addEvent('Ayarlar güncellendi','success')}catch(e){addToast('Ayarlar kaydedilemedi.','danger')}}function loadDefaults(){setFanOn.value=30;setFanOff.value=28;setGasWarn.value=1800;setGasDanger.value=2200;setLdr.value=1500;setWaterEnabled.value=1;setLedStart.value='06:30';setLedEnd.value='23:00';setLedHold.value=10;setSensitivity.value='mid'}async function calibrate(type){try{let r=await fetch('/api/calibrate?type='+type+'&ts='+Date.now());let d=await r.json();settingsFilled=false;processStatus(d,{silentCriticalToast:true});addToast(type==='sound'?'Sessiz ortam kaydedildi.':type==='gas'?'Temiz hava gaz referansı güncellendi.':'Işık eşiği güncellendi.','success');addEvent('Kalibrasyon yapıldı: '+type,'success')}catch(e){addToast('Kalibrasyon yapılamadı.','danger')}}async function setDemo(){let v=document.getElementById('demoSelect').value;try{let r=await fetch('/api/demo?value='+v+'&ts='+Date.now());let d=await r.json();processStatus(d,{silentCriticalToast:true});addToast(v==='off'?'Demo modu kapatıldı.':'Demo senaryosu açıldı: '+v,v==='off'?'info':'warn');addEvent(v==='off'?'Demo kapatıldı':'Demo açıldı: '+v,'info')}catch(e){addToast('Demo modu değiştirilemedi.','danger')}}function showConnectionOverlay(show){document.getElementById('connectionOverlay').classList.toggle('show',show)}function toggleFullscreen(){if(!document.fullscreenElement)document.documentElement.requestFullscreen().catch(()=>{});else document.exitFullscreen().catch(()=>{})}function applyThemeFromStorage(){let light=localStorage.getItem('dkTheme')==='light',field=localStorage.getItem('dkField')==='1';document.body.classList.toggle('light-mode',light);document.body.classList.toggle('field-mode',field);document.getElementById('themeButton').innerText=light?'🌙 Tema':'☀️ Tema';setTimeout(drawAllCharts,80)}function toggleTheme(){let l=!document.body.classList.contains('light-mode');document.body.classList.toggle('light-mode',l);localStorage.setItem('dkTheme',l?'light':'dark');themeButton.innerText=l?'🌙 Tema':'☀️ Tema';drawAllCharts()}function toggleFieldMode(){let f=!document.body.classList.contains('field-mode');document.body.classList.toggle('field-mode',f);localStorage.setItem('dkField',f?'1':'0');addToast(f?'Saha modu açıldı.':'Saha modu kapatıldı.','info')}
function weatherCodeText(c){return({0:'Açık',1:'Genelde açık',2:'Parçalı bulutlu',3:'Bulutlu',45:'Sisli',48:'Kırağılı sis',51:'Hafif çisenti',53:'Orta çisenti',55:'Yoğun çisenti',61:'Hafif yağmur',63:'Orta yağmur',65:'Şiddetli yağmur',71:'Hafif kar',73:'Orta kar',75:'Yoğun kar',80:'Hafif sağanak',81:'Orta sağanak',82:'Şiddetli sağanak',95:'Gök gürültülü'}[c]||'Bilinmeyen hava')}async function fetchWeather(){try{let url=`https://api.open-meteo.com/v1/forecast?latitude=${WEATHER_LAT}&longitude=${WEATHER_LON}&current=temperature_2m,relative_humidity_2m,apparent_temperature,precipitation,weather_code,wind_speed_10m&timezone=auto`;let res=await fetch(url,{cache:'no-store'});if(!res.ok)throw Error();let cur=(await res.json()).current;let temp=Number(cur.temperature_2m||0),feels=Number(cur.apparent_temperature||0),hum=Number(cur.relative_humidity_2m||0),wind=Number(cur.wind_speed_10m||0),rain=Number(cur.precipitation||0),desc=weatherCodeText(Number(cur.weather_code||0));let tm=new Date().toLocaleTimeString('tr-TR',{hour:'2-digit',minute:'2-digit'});weatherTemp.innerText=`${temp.toFixed(1)} °C`;weatherStatus.innerText=`${WEATHER_CITY} | ${desc} | Hissedilen: ${feels.toFixed(1)} °C | Nem: %${hum} | Rüzgar: ${wind.toFixed(1)} km/s | Güncelleme: ${tm}`;setBadge('weatherBadge',rain>0?'YAĞIŞ':temp>=32?'SICAK':'NORMAL',rain>0||temp>=32?'badge-warn':'badge-ok')}catch(e){weatherTemp.innerText='-';weatherStatus.innerText='Hava durumu alınamadı. İnternet bağlantısı olmayabilir.';setBadge('weatherBadge','YOK','badge-danger')}}
function processStatus(d,opt={}){let now=new Date();connectionFailCount=0;lastSuccessfulFetch=now;showConnectionOverlay(false);lastSeen.innerText=secondsAgo(now);wifiInfo.innerText=d.apMode?`AP: ${d.ip}`:d.wifiRssi>-900?`${d.wifiRssi} dBm`:'Bağlı değil';uptimeInfo.innerText=formatUptime(d.uptimeSec);timeInfo.innerText=d.currentTime||'-';mode.innerText=d.autoMode?'OTOMATİK':'MANUEL';mode.className=d.autoMode?'status-ok':'status-warn';fillSettings(d);updateMainSummary(d);updateHealthScore(d);updateBarnMap(d);renderMaintenance(d);let lvl=levelOf(d),danger=lvl==='critical';bumpIfChanged('general',danger?'KONTROL':'NORMAL');general.className=danger?'value status-danger':lvl==='warn'?'value status-warn':'value status-ok';generalStatus.innerText=`${warningText(d)} | Fan 1: ${stateText(d.fan1State)} | Fan 2: ${stateText(d.fan2State)} | LED: ${stateText(d.ledState)}`;setCardDanger('generalCard',danger);setBadge('generalBadge',danger?'UYARI':lvl==='warn'?'DİKKAT':'NORMAL',danger?'badge-danger':lvl==='warn'?'badge-warn':'badge-ok');bumpIfChanged('dht1',d.dht1Ok?`${Number(d.temp1).toFixed(1)} °C`:'HATA');dht1Status.innerText=d.dht1Ok?`Nem: ${Number(d.hum1).toFixed(1)} %`:'DHT22-1 okunamadı';bumpIfChanged('dht2',d.dht2Ok?`${Number(d.temp2).toFixed(1)} °C`:'HATA');dht2Status.innerText=d.dht2Ok?`Nem: ${Number(d.hum2).toFixed(1)} %`:'DHT22-2 okunamadı';bumpIfChanged('avg',d.dhtAnyOk?`${Number(d.avgTemp).toFixed(1)} °C`:'HATA');avgStatus.innerText=d.dhtAnyOk?`Ortalama nem: ${Number(d.avgHum).toFixed(1)} % | En yüksek: ${Number(d.maxTemp).toFixed(1)} °C | Sensör farkı: ${Number(d.tempDiff).toFixed(1)} °C`:'Sıcaklık verisi yok';setBadge('tempBadge',d.tempHigh?'SICAK':'NORMAL',d.tempHigh?'badge-warn':'badge-ok');setBar('tempBar',d.avgTemp,45,d.tempHigh?'warn':'ok');setCardDanger('tempCard',d.tempVeryHigh);bumpIfChanged('mq4',String(d.mq4Avg));mq4Status.innerText=`Ortalama: ${d.mq4Avg} | MQ1: ${d.mq4Value1} | MQ2: ${d.mq4Value2} | En yüksek: ${d.mq4Max}`;setBadge('gasBadge',d.gasDanger?'KRİTİK':d.gasWarning?'DİKKAT':'NORMAL',d.gasDanger?'badge-danger':d.gasWarning?'badge-warn':'badge-ok');setBar('gasBar',d.mq4Max,2500,d.gasDanger?'danger':d.gasWarning?'warn':'ok');setCardDanger('gasCard',d.gasDanger);bumpIfChanged('sound',String(d.soundDiffMax));soundStatus.innerText=`A Kapısı: ${d.soundDiff1} | B Kapısı: ${d.soundDiff2} | Ham A/B: ${d.soundValue1}/${d.soundValue2} | Sayaç: ${d.soundHighCounter} | ${d.stressRisk?'Ses hareketliliği çok yüksek':d.soundHigh?'Yüksek ses':d.soundMedium?'Orta seviye ses':'Normal'}`;setBadge('soundBadge',d.stressRisk?'YÜKSEK':d.soundHigh?'DİKKAT':'NORMAL',d.stressRisk?'badge-danger':d.soundHigh?'badge-warn':'badge-ok');setBar('soundBar',d.soundDiffMax,500,d.stressRisk?'danger':d.soundHigh?'warn':'ok');setCardDanger('soundCard',d.stressRisk);bumpIfChanged('ldr',String(d.ldrValue));ldrStatus.innerText=d.ledRecheckActive?`LED kısa süre kapalı. LDR yeniden ölçüm yapıyor.`:d.ledHoldActive?`LED sabit açık. Yaklaşık ${Math.ceil((d.ledHoldRemainingSec||0)/60)} dk sonra LDR tekrar ölçülecek.`:(d.darkEnvironment?(d.ledTimeControlEnabled&&!d.ledTimeAllowed?`Karanlık; saat ${d.currentTime}. Dinlenme aralığında LED otomatik açılmaz.`:`Karanlık; LED ${d.ledHoldMinutes} dk sabit açık kalabilir. Saat: ${d.currentTime}`):`Ortam aydınlık. Saat: ${d.currentTime}`);setBadge('ldrBadge',d.darkEnvironment?'KARANLIK':'AYDINLIK',d.darkEnvironment?'badge-warn':'badge-ok');setBar('ldrBar',d.ldrValue,4095,d.darkEnvironment?'warn':'ok');bumpIfChanged('water',String(d.waterValue));waterStatus.innerText=d.waterSensorEnabled?(d.waterLow?'Su seviyesi düşük. Yalak kontrol edilmeli.':'Su seviyesi yeterli.'):'Su sensörü panelden pasif edildi.';setBadge('waterBadge',!d.waterSensorEnabled?'PASİF':d.waterLow?'SU AZ':'YETERLİ',!d.waterSensorEnabled?'badge-info':d.waterLow?'badge-danger':'badge-ok');setCardDanger('waterCard',d.waterSensorEnabled&&d.waterLow);fan1State.innerText='Durum: '+stateText(d.fan1State);fan2State.innerText='Durum: '+stateText(d.fan2State);ledState.innerText='Durum: '+stateText(d.ledState)+(d.ledTimeControlEnabled?` | Saat izni: ${d.ledTimeAllowed?'VAR':'YOK'}`:'')+(d.autoMode?` | Süre: ${d.ledHoldMinutes} dk`:``);pushHistory('temp',Math.round(Number(d.avgTemp||0)),now);pushHistory('gas',d.mq4Avg,now);pushHistory('soundA',d.soundDiff1,now);pushHistory('soundB',d.soundDiff2,now);pushHistory('ldr',d.ldrValue,now);pushFullRow(d,now);daily.maxTemp=Math.max(Number(daily.maxTemp||0),Number(d.avgTemp||0));daily.maxGas=Math.max(Number(daily.maxGas||0),Number(d.mq4Max||0));['fan1','fan2','led'].forEach(k=>{let v=d[k+'State'];if(lastState[k]!==undefined&&lastState[k]!==v){daily[k]++;addEvent(`${k==='led'?'LED':k==='fan1'?'Fan 1':'Fan 2'} ${stateText(v).toLowerCase()}`,'info')}lastState[k]=v});renderHealth(d);renderDaily();drawAllCharts();if(!opt.silentCriticalToast)notifyChanges(d)}
async function fetchStatus(){try{let r=await fetch('/api/status?ts='+Date.now(),{cache:'no-store'});if(!r.ok)throw Error();processStatus(await r.json())}catch(e){connectionFailCount++;if(connectionFailCount>=2)showConnectionOverlay(true)}}async function setMode(m){try{let d=await(await fetch('/api/mode?value='+m+'&ts='+Date.now())).json();addToast(m==='auto'?'Otomatik mod aktif.':'Manuel mod aktif.','success');addEvent(m==='auto'?'Otomatik mod açıldı':'Manuel mod açıldı','info');processStatus(d,{silentCriticalToast:true})}catch(e){showConnectionOverlay(true)}}async function setRelay(n,s){try{let d=await(await fetch('/api/relay?name='+n+'&state='+s+'&ts='+Date.now())).json();let labels={fan1:'Fan 1',fan2:'Fan 2',led:'LED aydınlatma'};addToast(`${labels[n]} ${s?'açıldı':'kapatıldı'}.`,'success');addEvent(`${labels[n]} ${s?'açıldı':'kapatıldı'}`,'success');processStatus(d,{silentCriticalToast:true})}catch(e){showConnectionOverlay(true)}}
setInterval(fetchStatus,1500);setInterval(()=>{lastSeen.innerText=secondsAgo(lastSuccessfulFetch)},1000);document.addEventListener('DOMContentLoaded',()=>{applyThemeFromStorage();prepareWidgets();setWidgetEditMode(widgetEditMode,true);registerPwa();renderEvents();renderDaily();fetchStatus();fetchWeather()});setInterval(fetchWeather,WEATHER_UPDATE_INTERVAL_MS);
</script>
</body>
</html>
)rawliteral";

// =======================
// YARDIMCI FONKSIYONLAR
// =======================
String boolJson(bool v) {
  return v ? "true" : "false";
}

// =======================
// NTP SAAT FONKSIYONLARI
// =======================
String currentTimeText();
bool isLedAllowedByTime();
String ledAllowedRangeText();

void startTimeSync() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Saat senkronizasyonu baslatilamadi. WiFi bagli degil.");
    return;
  }

  // Türkiye UTC+3. Yaz/kış saati kullanılmıyor.
  configTime(3 * 3600, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");

  Serial.println("Saat senkronizasyonu baslatildi. NTP bekleniyor...");

  struct tm timeinfo;
  if (getLocalTime(&timeinfo, 5000)) {
    Serial.print("Saat alindi: ");
    Serial.println(currentTimeText());
  } else {
    Serial.println("Saat henuz alinamadi. WiFi geldikce tekrar denenecek.");
  }
}

bool isTimeReady() {
  struct tm timeinfo;
  return getLocalTime(&timeinfo, 100);
}

int currentMinuteOfDay() {
  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 100)) {
    return -1;
  }

  return timeinfo.tm_hour * 60 + timeinfo.tm_min;
}

bool isLedAllowedByTime() {
  if (!LED_TIME_CONTROL_ENABLED) {
    return true;
  }

  int nowMin = currentMinuteOfDay();

  // Saat alınamazsa sistemi kilitlemiyoruz.
  // Böylece WiFi/NTP sorunu olursa eski LDR mantığı çalışmaya devam eder.
  if (nowMin < 0) {
    return true;
  }

  int startMin = LED_ALLOWED_START_HOUR * 60 + LED_ALLOWED_START_MIN;
  int endMin   = LED_ALLOWED_END_HOUR * 60 + LED_ALLOWED_END_MIN;

  // Örnek normal aralık: 06:30 - 23:00
  if (startMin < endMin) {
    return nowMin >= startMin && nowMin <= endMin;
  }

  // Geceyi aşan aralıklar için: 20:00 - 06:00 gibi
  return nowMin >= startMin || nowMin <= endMin;
}

String twoDigit(int value) {
  if (value < 10) return "0" + String(value);
  return String(value);
}

String currentTimeText() {
  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 100)) {
    return "Saat alinamadi";
  }

  return twoDigit(timeinfo.tm_hour) + ":" + twoDigit(timeinfo.tm_min);
}

String ledAllowedRangeText() {
  return twoDigit(LED_ALLOWED_START_HOUR) + ":" + twoDigit(LED_ALLOWED_START_MIN) +
         "-" +
         twoDigit(LED_ALLOWED_END_HOUR) + ":" + twoDigit(LED_ALLOWED_END_MIN);
}

void setRelayFixed(int pin, bool state, bool reversed) {
  if (!reversed) {
    digitalWrite(pin, state ? RELAY_LOW_ACTIVE_ON : RELAY_LOW_ACTIVE_OFF);
  } else {
    digitalWrite(pin, state ? RELAY_LOW_ACTIVE_OFF : RELAY_LOW_ACTIVE_ON);
  }
}

void applyRelays() {
  setRelayFixed(RELAY_FAN1, fan1State, FAN1_REVERSED);
  setRelayFixed(RELAY_FAN2, fan2State, FAN2_REVERSED);
  setRelayFixed(RELAY_LED, ledState, LED_REVERSED);
}

// =======================
// SES OKUMA - KY-037 A0 ANALOG
// =======================
int readSoundLevel(int soundPin) {
  int minDeger = 4095;
  int maxDeger = 0;

  for (int i = 0; i < 250; i++) {
    int okuma = analogRead(soundPin);

    if (okuma < minDeger) minDeger = okuma;
    if (okuma > maxDeger) maxDeger = okuma;

    delayMicroseconds(700);
  }

  int level = maxDeger - minDeger;


  if (level > 4095) level = 4095;

  return level;
}

// =======================
// SES BAZ KALIBRASYONU
// Açılışta ilk birkaç ölçümü sessiz ortam kabul eder.
// =======================
void calibrateSoundBaseline() {
  Serial.println();
  Serial.println("Ses sensorleri kalibre ediliyor...");
  Serial.println("Lutfen 3-4 saniye ortam sessiz kalsin.");

  long total1 = 0;
  long total2 = 0;
  const int calibrationCount = 8;

  for (int i = 0; i < calibrationCount; i++) {
    int s1 = readSoundLevel(SOUND_1_PIN);
    int s2 = readSoundLevel(SOUND_2_PIN);

    total1 += s1;
    total2 += s2;

    Serial.print("Kalibrasyon ");
    Serial.print(i + 1);
    Serial.print("/");
    Serial.print(calibrationCount);
    Serial.print(" | A: ");
    Serial.print(s1);
    Serial.print(" | B: ");
    Serial.println(s2);

    delay(80);
  }

  soundBase1 = total1 / (float)calibrationCount;
  soundBase2 = total2 / (float)calibrationCount;
  soundBaseReady = true;

  Serial.print("A Kapisi ses baz degeri: ");
  Serial.println(soundBase1, 1);
  Serial.print("B Kapisi ses baz degeri: ");
  Serial.println(soundBase2, 1);
  Serial.println("Ses kalibrasyonu tamamlandi.");
}

// =======================
// SENSOR OKUMA
// =======================
void updateSensors() {
  temp1 = dht1.readTemperature();
  hum1 = dht1.readHumidity();

  temp2 = dht2.readTemperature();
  hum2 = dht2.readHumidity();

  dht1Ok = !(isnan(temp1) || isnan(hum1));
  dht2Ok = !(isnan(temp2) || isnan(hum2));

  dhtAnyOk = false;
  avgTemp = 0;
  avgHum = 0;
  maxTemp = 0;
  tempDiff = 0;

  if (dht1Ok && dht2Ok) {
    avgTemp = (temp1 + temp2) / 2.0;
    avgHum = (hum1 + hum2) / 2.0;
    maxTemp = (temp1 > temp2) ? temp1 : temp2;
    tempDiff = fabs(temp1 - temp2);
    dhtAnyOk = true;
  } 
  else if (dht1Ok) {
    avgTemp = temp1;
    avgHum = hum1;
    maxTemp = temp1;
    tempDiff = 0;
    dhtAnyOk = true;
  } 
  else if (dht2Ok) {
    avgTemp = temp2;
    avgHum = hum2;
    maxTemp = temp2;
    tempDiff = 0;
    dhtAnyOk = true;
  }

  mq4Value1 = analogRead(MQ4_1_PIN);
  mq4Value2 = analogRead(MQ4_2_PIN);
  mq4Max = (mq4Value1 > mq4Value2) ? mq4Value1 : mq4Value2;
  mq4Avg = (mq4Value1 + mq4Value2) / 2;

  ldrValue = analogRead(LDR_PIN);
  waterValue = analogRead(WATER_PIN);

  soundValue1 = readSoundLevel(SOUND_1_PIN);
  soundValue2 = readSoundLevel(SOUND_2_PIN);
  soundMax = (soundValue1 > soundValue2) ? soundValue1 : soundValue2;

  if (!soundBaseReady) {
    soundBase1 = soundValue1;
    soundBase2 = soundValue2;
    soundBaseReady = true;
  }

  // Önce mevcut baz değere göre ani ses farkını hesapla.
  soundDiff1 = soundValue1 - (int)soundBase1;
  soundDiff2 = soundValue2 - (int)soundBase2;

  if (soundDiff1 < 0) soundDiff1 = 0;
  if (soundDiff2 < 0) soundDiff2 = 0;

  // Ortam baz değeri sadece gerçekten sakin durumda çok yavaş güncellensin.
  // Böylece normal konuşma/müzik/patlama sesi hemen “normal ortam” diye öğrenilmez.
  if (soundDiff1 < 50) {
    soundBase1 = (soundBase1 * 0.995) + (soundValue1 * 0.005);
  }

  if (soundDiff2 < 50) {
    soundBase2 = (soundBase2 * 0.995) + (soundValue2 * 0.005);
  }

  // Baz güncellendikten sonra farkı tekrar netleştir.
  soundDiff1 = soundValue1 - (int)soundBase1;
  soundDiff2 = soundValue2 - (int)soundBase2;

  if (soundDiff1 < 0) soundDiff1 = 0;
  if (soundDiff2 < 0) soundDiff2 = 0;

  soundDiffMax = (soundDiff1 > soundDiff2) ? soundDiff1 : soundDiff2;

  gasWarning = mq4Max > MQ4_WARNING;
  gasDanger = mq4Max > MQ4_DANGER;

  tempHigh = false;
  tempVeryHigh = false;
  tempDifferenceWarning = false;

  if (dhtAnyOk) {
    tempHigh = avgTemp >= TEMP_FAN_ON;
    tempVeryHigh = maxTemp >= TEMP_FAN_ON + 1.0;

    if (dht1Ok && dht2Ok && tempDiff >= TEMP_DIFFERENCE_WARNING) {
      tempDifferenceWarning = true;
    }
  }

  if (LDR_DARK_IS_LOW) {
    darkEnvironment = ldrValue < LDR_DARK_LIMIT;
  } else {
    darkEnvironment = ldrValue > LDR_DARK_LIMIT;
  }

  waterLow = WATER_SENSOR_ENABLED && (waterValue < WATER_LOW_LIMIT);

  soundMedium = soundDiffMax >= SOUND_MEDIUM_LIMIT;
  soundHigh = soundDiffMax >= SOUND_HIGH_LIMIT;

  // Yüksek ses ile stres/panik aynı şey değildir.
  // 70-130 arası küçük dalgalanmalar artık stres sayacını artırmaz.
  // Stres için ya tek sensörde çok güçlü ani fark gerekir,
  // ya da A ve B kapısı aynı anda yüksek tepki vermelidir.
  soundStressHit = (soundDiffMax >= SOUND_STRESS_LIMIT) ||
                   (soundDiff1 >= SOUND_HIGH_LIMIT && soundDiff2 >= SOUND_HIGH_LIMIT);

  if (soundStressHit) {
    soundHighCounter++;
  } else {
    soundHighCounter -= 3;
    if (soundHighCounter < 0) {
      soundHighCounter = 0;
    }
  }

  stressRisk = soundHighCounter >= SOUND_STRESS_HIT_LIMIT;

  applyDemoOverrides();
}


// =======================
// DEMO MODU OVERRIDE
// Sergide sensörleri fiziksel olarak tetiklemeden senaryo gösterir.
// Demo kapalıyken gerçek sensör verileri aynen kullanılır.
// =======================
void applyDemoOverrides() {
  if (!demoMode || demoScenario == "off") {
    return;
  }

  if (demoScenario == "gas") {
    mq4Value1 = MQ4_DANGER + 180;
    mq4Value2 = MQ4_DANGER + 90;
    mq4Max = mq4Value1;
    mq4Avg = (mq4Value1 + mq4Value2) / 2;
    gasWarning = true;
    gasDanger = true;
  } else if (demoScenario == "water") {
    waterValue = 0;
    waterLow = true;
  } else if (demoScenario == "sound") {
    soundDiff1 = SOUND_STRESS_LIMIT + 60;
    soundDiff2 = SOUND_HIGH_LIMIT + 50;
    soundDiffMax = soundDiff1;
    soundMedium = true;
    soundHigh = true;
    soundStressHit = true;
    soundHighCounter = SOUND_STRESS_HIT_LIMIT;
    stressRisk = true;
  } else if (demoScenario == "temp") {
    dhtAnyOk = true;
    dht1Ok = true;
    dht2Ok = true;
    temp1 = TEMP_FAN_ON + 1.5;
    temp2 = TEMP_FAN_ON + 1.0;
    avgTemp = (temp1 + temp2) / 2.0;
    avgHum = avgHum > 0 ? avgHum : 45.0;
    maxTemp = temp1;
    tempDiff = fabs(temp1 - temp2);
    tempHigh = true;
    tempVeryHigh = true;
  } else if (demoScenario == "dark") {
    if (LDR_DARK_IS_LOW) {
      ldrValue = max(0, LDR_DARK_LIMIT - 350);
    } else {
      ldrValue = min(4095, LDR_DARK_LIMIT + 650);
    }
    darkEnvironment = true;
  }
}

// =======================
// AKILLI LED - LDR BEKLEME
// =======================
unsigned long ledHoldDurationMs() {
  int minutes = LED_HOLD_MINUTES;
  if (minutes < 1) minutes = 1;
  if (minutes > 180) minutes = 180;
  return (unsigned long)minutes * 60000UL;
}

void resetLedHoldControl() {
  ledHoldUntilMs = 0;
  ledRecheckStartedMs = 0;
  ledRecheckActive = false;
}

bool ledHoldActiveNow() {
  return ledHoldUntilMs != 0 && ((long)(ledHoldUntilMs - millis()) > 0);
}

unsigned long ledHoldRemainingSec() {
  if (!ledHoldActiveNow()) return 0;
  return (ledHoldUntilMs - millis()) / 1000UL;
}

void updateSmartLedControl() {
  unsigned long now = millis();

  if (!isLedAllowedByTime()) {
    ledState = false;
    resetLedHoldControl();
    return;
  }

  if (ledRecheckActive) {
    ledState = false;
    if (now - ledRecheckStartedMs < LED_RECHECK_OFF_MS) {
      return;
    }

    ledRecheckActive = false;

    if (darkEnvironment) {
      ledState = true;
      ledHoldUntilMs = now + ledHoldDurationMs();
    } else {
      ledState = false;
      ledHoldUntilMs = 0;
    }
    return;
  }

  if (ledHoldActiveNow()) {
    ledState = true;
    return;
  }

  if (ledHoldUntilMs != 0 && !ledHoldActiveNow()) {
    ledState = false;
    ledHoldUntilMs = 0;
    ledRecheckActive = true;
    ledRecheckStartedMs = now;
    return;
  }

  if (darkEnvironment) {
    ledState = true;
    ledHoldUntilMs = now + ledHoldDurationMs();
  } else {
    ledState = false;
    ledHoldUntilMs = 0;
  }
}

// =======================
// AUTO KONTROL
// =======================
void updateAutoControl() {
  if (!autoMode) {
    return;
  }

  bool fanAutoState = false;

  if (dhtAnyOk) {
    if (tempHigh || tempVeryHigh || gasWarning) {
      fanAutoState = true;
    }

    if (avgTemp <= TEMP_FAN_OFF && maxTemp <= TEMP_FAN_OFF + 1.0 && !gasWarning) {
      fanAutoState = false;
    } else if (tempHigh || tempVeryHigh || gasWarning) {
      fanAutoState = true;
    }
  } else {
    fanAutoState = gasWarning;
  }

  fan1State = fanAutoState;
  fan2State = fanAutoState;

  // LED-LDR çakışmasını önlemek için akıllı bekleme kullanılır.
  // Karanlık algılanınca LED belirlenen süre boyunca sabit açık kalır.
  // Süre bitince kısa süre kapanıp LDR yeniden ölçülür.
  updateSmartLedControl();

  applyRelays();
}

// =======================
// JSON STATUS
// =======================
String statusJson() {
  String json = "{";

  json += "\"autoMode\":" + boolJson(autoMode) + ",";

  json += "\"dht1Ok\":" + boolJson(dht1Ok) + ",";
  json += "\"dht2Ok\":" + boolJson(dht2Ok) + ",";
  json += "\"dhtAnyOk\":" + boolJson(dhtAnyOk) + ",";

  json += "\"temp1\":" + String(dht1Ok ? temp1 : 0, 1) + ",";
  json += "\"hum1\":" + String(dht1Ok ? hum1 : 0, 1) + ",";
  json += "\"temp2\":" + String(dht2Ok ? temp2 : 0, 1) + ",";
  json += "\"hum2\":" + String(dht2Ok ? hum2 : 0, 1) + ",";

  json += "\"avgTemp\":" + String(avgTemp, 1) + ",";
  json += "\"avgHum\":" + String(avgHum, 1) + ",";
  json += "\"maxTemp\":" + String(maxTemp, 1) + ",";
  json += "\"tempDiff\":" + String(tempDiff, 1) + ",";

  json += "\"mq4Value1\":" + String(mq4Value1) + ",";
  json += "\"mq4Value2\":" + String(mq4Value2) + ",";
  json += "\"mq4Max\":" + String(mq4Max) + ",";
  json += "\"mq4Avg\":" + String(mq4Avg) + ",";

  json += "\"soundValue1\":" + String(soundValue1) + ",";
  json += "\"soundValue2\":" + String(soundValue2) + ",";
  json += "\"soundMax\":" + String(soundMax) + ",";
  json += "\"soundBase1\":" + String(soundBase1, 1) + ",";
  json += "\"soundBase2\":" + String(soundBase2, 1) + ",";
  json += "\"soundDiff1\":" + String(soundDiff1) + ",";
  json += "\"soundDiff2\":" + String(soundDiff2) + ",";
  json += "\"soundDiffMax\":" + String(soundDiffMax) + ",";
  json += "\"soundStressHit\":" + boolJson(soundStressHit) + ",";
  json += "\"soundHighCounter\":" + String(soundHighCounter) + ",";

  json += "\"ldrValue\":" + String(ldrValue) + ",";
  json += "\"waterValue\":" + String(waterValue) + ",";

  json += "\"gasWarning\":" + boolJson(gasWarning) + ",";
  json += "\"gasDanger\":" + boolJson(gasDanger) + ",";
  json += "\"tempHigh\":" + boolJson(tempHigh) + ",";
  json += "\"tempVeryHigh\":" + boolJson(tempVeryHigh) + ",";
  json += "\"tempDifferenceWarning\":" + boolJson(tempDifferenceWarning) + ",";
  json += "\"darkEnvironment\":" + boolJson(darkEnvironment) + ",";
  json += "\"waterLow\":" + boolJson(waterLow) + ",";
  json += "\"soundMedium\":" + boolJson(soundMedium) + ",";
  json += "\"soundHigh\":" + boolJson(soundHigh) + ",";
  json += "\"stressRisk\":" + boolJson(stressRisk) + ",";

  json += "\"fan1State\":" + boolJson(fan1State) + ",";
  json += "\"fan2State\":" + boolJson(fan2State) + ",";
  json += "\"ledState\":" + boolJson(ledState) + ",";

  json += "\"fan1RunSec\":" + String(fan1RunSec) + ",";
  json += "\"fan2RunSec\":" + String(fan2RunSec) + ",";
  json += "\"ledRunSec\":" + String(ledRunSec) + ",";
  json += "\"fanMaintenanceHours\":" + String(FAN_MAINTENANCE_HOURS) + ",";
  json += "\"ledMaintenanceHours\":" + String(LED_MAINTENANCE_HOURS) + ",";
  json += "\"fan1MaintenanceDue\":" + boolJson((fan1RunSec / 3600UL) >= (unsigned long)FAN_MAINTENANCE_HOURS) + ",";
  json += "\"fan2MaintenanceDue\":" + boolJson((fan2RunSec / 3600UL) >= (unsigned long)FAN_MAINTENANCE_HOURS) + ",";
  json += "\"ledMaintenanceDue\":" + boolJson((ledRunSec / 3600UL) >= (unsigned long)LED_MAINTENANCE_HOURS) + ",";

  json += "\"currentTime\":\"" + currentTimeText() + "\",";
  json += "\"ledTimeAllowed\":" + boolJson(isLedAllowedByTime()) + ",";
  json += "\"ledTimeControlEnabled\":" + boolJson(LED_TIME_CONTROL_ENABLED) + ",";
  json += "\"ledHoldMinutes\":" + String(LED_HOLD_MINUTES) + ",";
  json += "\"ledHoldActive\":" + boolJson(ledHoldActiveNow()) + ",";
  json += "\"ledRecheckActive\":" + boolJson(ledRecheckActive) + ",";
  json += "\"ledHoldRemainingSec\":" + String(ledHoldRemainingSec()) + ",";
  json += "\"ledAllowedRange\":\"" + ledAllowedRangeText() + "\",";
  json += "\"ledStart\":\"" + twoDigit(LED_ALLOWED_START_HOUR) + ":" + twoDigit(LED_ALLOWED_START_MIN) + "\",";
  json += "\"ledEnd\":\"" + twoDigit(LED_ALLOWED_END_HOUR) + ":" + twoDigit(LED_ALLOWED_END_MIN) + "\",";

  json += "\"tempFanOn\":" + String(TEMP_FAN_ON, 1) + ",";
  json += "\"tempFanOff\":" + String(TEMP_FAN_OFF, 1) + ",";
  json += "\"mq4Warning\":" + String(MQ4_WARNING) + ",";
  json += "\"mq4Danger\":" + String(MQ4_DANGER) + ",";
  json += "\"ldrDarkLimit\":" + String(LDR_DARK_LIMIT) + ",";
  json += "\"waterSensorEnabled\":" + boolJson(WATER_SENSOR_ENABLED) + ",";
  json += "\"soundMediumLimit\":" + String(SOUND_MEDIUM_LIMIT) + ",";
  json += "\"soundHighLimit\":" + String(SOUND_HIGH_LIMIT) + ",";
  json += "\"soundStressLimit\":" + String(SOUND_STRESS_LIMIT) + ",";
  json += "\"demoMode\":" + boolJson(demoMode) + ",";
  json += "\"demoScenario\":\"" + demoScenario + "\",";
  json += "\"apMode\":" + boolJson(apMode) + ",";

  json += "\"wifiRssi\":" + String(WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : -999) + ",";
  json += "\"uptimeSec\":" + String(millis() / 1000) + ",";
  json += "\"ip\":\"" + String(apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString()) + "\"";

  json += "}";

  return json;
}

// =======================
// WEB ROUTES
// =======================
void handleRoot() {
  server.send_P(200, "text/html", DASHBOARD_HTML);
}

void handleStatus() {
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "application/json", statusJson());
}

void handleMode() {
  if (server.hasArg("value")) {
    String value = server.arg("value");

    if (value == "auto") {
      autoMode = true;
      resetLedHoldControl();
      updateAutoControl();
    } else if (value == "manual") {
      autoMode = false;
      resetLedHoldControl();
      applyRelays();
    }
  }

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}

void handleRelay() {
  autoMode = false;
  resetLedHoldControl();

  if (server.hasArg("name") && server.hasArg("state")) {
    String name = server.arg("name");
    bool state = server.arg("state").toInt() == 1;

    if (name == "fan1") {
      fan1State = state;
    } else if (name == "fan2") {
      fan2State = state;
    } else if (name == "led") {
      ledState = state;
    }

    applyRelays();
  }

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}




void saveMaintenanceToPrefs() {
  prefs.begin("dk_maint", false);
  prefs.putULong("fan1Sec", fan1RunSec);
  prefs.putULong("fan2Sec", fan2RunSec);
  prefs.putULong("ledSec", ledRunSec);
  prefs.end();
}

void loadMaintenanceFromPrefs() {
  prefs.begin("dk_maint", true);
  fan1RunSec = prefs.getULong("fan1Sec", 0);
  fan2RunSec = prefs.getULong("fan2Sec", 0);
  ledRunSec = prefs.getULong("ledSec", 0);
  prefs.end();

  Serial.print("Bakim sayaclari yuklendi | Fan1 sn: ");
  Serial.print(fan1RunSec);
  Serial.print(" | Fan2 sn: ");
  Serial.print(fan2RunSec);
  Serial.print(" | LED sn: ");
  Serial.println(ledRunSec);
}

void updateMaintenanceCounters() {
  unsigned long now = millis();

  if (lastMaintenanceTick == 0) {
    lastMaintenanceTick = now;
    return;
  }

  unsigned long elapsedSec = (now - lastMaintenanceTick) / 1000UL;
  if (elapsedSec == 0) {
    return;
  }

  lastMaintenanceTick += elapsedSec * 1000UL;

  if (fan1State) fan1RunSec += elapsedSec;
  if (fan2State) fan2RunSec += elapsedSec;
  if (ledState) ledRunSec += elapsedSec;

  if (now - lastMaintenanceSave >= MAINTENANCE_SAVE_INTERVAL) {
    lastMaintenanceSave = now;
    saveMaintenanceToPrefs();
  }
}

void resetMaintenanceCounter(String target) {
  if (target == "fan1" || target == "all") fan1RunSec = 0;
  if (target == "fan2" || target == "all") fan2RunSec = 0;
  if (target == "led" || target == "all") ledRunSec = 0;
  saveMaintenanceToPrefs();
}

void saveSettingsToPrefs() {
  prefs.begin("dk_settings", false);
  prefs.putFloat("fanOn", TEMP_FAN_ON);
  prefs.putFloat("fanOff", TEMP_FAN_OFF);
  prefs.putInt("gasWarn", MQ4_WARNING);
  prefs.putInt("gasDanger", MQ4_DANGER);
  prefs.putInt("ldrLimit", LDR_DARK_LIMIT);
  prefs.putBool("waterEn", WATER_SENSOR_ENABLED);
  prefs.putBool("ledTimeEn", LED_TIME_CONTROL_ENABLED);
  prefs.putInt("ledSH", LED_ALLOWED_START_HOUR);
  prefs.putInt("ledSM", LED_ALLOWED_START_MIN);
  prefs.putInt("ledEH", LED_ALLOWED_END_HOUR);
  prefs.putInt("ledEM", LED_ALLOWED_END_MIN);
  prefs.putInt("ledHold", LED_HOLD_MINUTES);
  prefs.putInt("sndMed", SOUND_MEDIUM_LIMIT);
  prefs.putInt("sndHigh", SOUND_HIGH_LIMIT);
  prefs.putInt("sndStress", SOUND_STRESS_LIMIT);
  prefs.putInt("sndHits", SOUND_STRESS_HIT_LIMIT);
  prefs.end();

  Serial.println("Ayarlar kalici hafizaya kaydedildi.");
}

void loadSettingsFromPrefs() {
  prefs.begin("dk_settings", true);

  TEMP_FAN_ON = prefs.getFloat("fanOn", TEMP_FAN_ON);
  TEMP_FAN_OFF = prefs.getFloat("fanOff", TEMP_FAN_OFF);
  MQ4_WARNING = prefs.getInt("gasWarn", MQ4_WARNING);
  MQ4_DANGER = prefs.getInt("gasDanger", MQ4_DANGER);
  LDR_DARK_LIMIT = prefs.getInt("ldrLimit", LDR_DARK_LIMIT);
  WATER_SENSOR_ENABLED = prefs.getBool("waterEn", WATER_SENSOR_ENABLED);
  LED_TIME_CONTROL_ENABLED = prefs.getBool("ledTimeEn", LED_TIME_CONTROL_ENABLED);
  LED_ALLOWED_START_HOUR = prefs.getInt("ledSH", LED_ALLOWED_START_HOUR);
  LED_ALLOWED_START_MIN = prefs.getInt("ledSM", LED_ALLOWED_START_MIN);
  LED_ALLOWED_END_HOUR = prefs.getInt("ledEH", LED_ALLOWED_END_HOUR);
  LED_ALLOWED_END_MIN = prefs.getInt("ledEM", LED_ALLOWED_END_MIN);
  LED_HOLD_MINUTES = prefs.getInt("ledHold", LED_HOLD_MINUTES);
  if (LED_HOLD_MINUTES < 1) LED_HOLD_MINUTES = 1;
  if (LED_HOLD_MINUTES > 180) LED_HOLD_MINUTES = 180;
  SOUND_MEDIUM_LIMIT = prefs.getInt("sndMed", SOUND_MEDIUM_LIMIT);
  SOUND_HIGH_LIMIT = prefs.getInt("sndHigh", SOUND_HIGH_LIMIT);
  SOUND_STRESS_LIMIT = prefs.getInt("sndStress", SOUND_STRESS_LIMIT);
  SOUND_STRESS_HIT_LIMIT = prefs.getInt("sndHits", SOUND_STRESS_HIT_LIMIT);

  prefs.end();

  Serial.println("Kalici hafizadaki ayarlar yuklendi.");
  Serial.print("Fan: ");
  Serial.print(TEMP_FAN_ON, 1);
  Serial.print(" / ");
  Serial.print(TEMP_FAN_OFF, 1);
  Serial.print(" | Metan: ");
  Serial.print(MQ4_WARNING);
  Serial.print(" / ");
  Serial.print(MQ4_DANGER);
  Serial.print(" | LED saat: ");
  Serial.print(ledAllowedRangeText());
  Serial.print(" | LED sabit sure dk: ");
  Serial.println(LED_HOLD_MINUTES);
}

void parseHourMinute(String value, int &hourOut, int &minOut) {
  if (value.length() >= 5) {
    int h = value.substring(0, 2).toInt();
    int m = value.substring(3, 5).toInt();
    if (h >= 0 && h <= 23 && m >= 0 && m <= 59) {
      hourOut = h;
      minOut = m;
    }
  }
}

void handleSettings() {
  if (server.hasArg("fanOn")) TEMP_FAN_ON = server.arg("fanOn").toFloat();
  if (server.hasArg("fanOff")) TEMP_FAN_OFF = server.arg("fanOff").toFloat();
  if (server.hasArg("gasWarn")) MQ4_WARNING = server.arg("gasWarn").toInt();
  if (server.hasArg("gasDanger")) MQ4_DANGER = server.arg("gasDanger").toInt();
  if (server.hasArg("ldr")) LDR_DARK_LIMIT = server.arg("ldr").toInt();
  if (server.hasArg("water")) WATER_SENSOR_ENABLED = server.arg("water").toInt() == 1;
  if (server.hasArg("soundMedium")) SOUND_MEDIUM_LIMIT = server.arg("soundMedium").toInt();
  if (server.hasArg("soundHigh")) SOUND_HIGH_LIMIT = server.arg("soundHigh").toInt();
  if (server.hasArg("soundStress")) SOUND_STRESS_LIMIT = server.arg("soundStress").toInt();
  if (server.hasArg("soundHits")) SOUND_STRESS_HIT_LIMIT = server.arg("soundHits").toInt();
  if (server.hasArg("ledStart")) parseHourMinute(server.arg("ledStart"), LED_ALLOWED_START_HOUR, LED_ALLOWED_START_MIN);
  if (server.hasArg("ledEnd")) parseHourMinute(server.arg("ledEnd"), LED_ALLOWED_END_HOUR, LED_ALLOWED_END_MIN);
  if (server.hasArg("ledHold")) {
    LED_HOLD_MINUTES = server.arg("ledHold").toInt();
    if (LED_HOLD_MINUTES < 1) LED_HOLD_MINUTES = 1;
    if (LED_HOLD_MINUTES > 180) LED_HOLD_MINUTES = 180;
    resetLedHoldControl();
  }

  saveSettingsToPrefs();

  updateSensors();
  updateAutoControl();

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}

void handleCalibrate() {
  String type = server.hasArg("type") ? server.arg("type") : "sound";

  if (type == "sound") {
    calibrateSoundBaseline();
    soundHighCounter = 0;
  } else if (type == "gas") {
    int total = 0;
    const int count = 12;
    for (int i = 0; i < count; i++) {
      total += (analogRead(MQ4_1_PIN) + analogRead(MQ4_2_PIN)) / 2;
      delay(60);
    }
    int base = total / count;
    MQ4_WARNING = base + 700;
    MQ4_DANGER = base + 1100;
  } else if (type == "ldr") {
    int sample = analogRead(LDR_PIN);
    if (LDR_DARK_IS_LOW) {
      LDR_DARK_LIMIT = min(3900, sample + 150);
    } else {
      LDR_DARK_LIMIT = max(100, sample - 150);
    }
  }

  saveSettingsToPrefs();

  updateSensors();
  updateAutoControl();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}

void handleDemo() {
  if (server.hasArg("value")) {
    demoScenario = server.arg("value");
    demoMode = demoScenario != "off";
  }

  updateSensors();
  updateAutoControl();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}


void handleMaintenanceReset() {
  String target = server.hasArg("target") ? server.arg("target") : "all";
  resetMaintenanceCounter(target);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", statusJson());
}

void handleManifest() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "application/manifest+json", R"json({"name":"Dijital Kangal Ahır Takip Paneli","short_name":"Dijital Kangal","start_url":"/","display":"standalone","background_color":"#07111f","theme_color":"#07111f","orientation":"portrait"})json");
}

void handleServiceWorker() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "application/javascript", R"js(self.addEventListener('install',e=>self.skipWaiting());self.addEventListener('activate',e=>self.clients.claim());self.addEventListener('fetch',e=>{});)js");
}

// =======================
// WIFI BASLAT
// =======================
void startWiFi() {
  Serial.println();
  Serial.print("WiFi baglaniyor: ");
  Serial.println(ssid);

  apMode = false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  int tryCount = 0;

  while (WiFi.status() != WL_CONNECTED && tryCount < 30) {
    delay(500);
    Serial.print(".");
    tryCount++;
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi baglandi.");
    Serial.print("Dashboard IP adresi: http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi baglanamadi. AP modu aciliyor...");
    WiFi.mode(WIFI_AP);
    WiFi.softAP(apSsid, apPassword);
    apMode = true;
    Serial.print("AP Adi: ");
    Serial.println(apSsid);
    Serial.print("AP Sifre: ");
    Serial.println(apPassword);
    Serial.print("Panel Adresi: http://");
    Serial.println(WiFi.softAPIP());
  }
}

void ensureWiFiConnection() {
  if (apMode) {
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();

  if (now - lastWiFiCheck >= WIFI_RECONNECT_INTERVAL) {
    lastWiFiCheck = now;

    Serial.println("WiFi baglantisi koptu. Yeniden baglaniliyor...");
    WiFi.disconnect();
    WiFi.begin(ssid, password);
  }
}

// =======================
// SETUP
// =======================
void setup() {
  Serial.begin(115200);
  delay(2000);

  Serial.println();
  Serial.println("==========================================");
  Serial.println("DIJITAL KANGAL GELISMIS SAHA PANELI FINAL");
  Serial.println("IN1 kullanilmiyor | IN2 Fan2 | IN3 LED | IN4 Fan1");
  Serial.println("KY-037 A0 analog okuma aktif");
  Serial.println("==========================================");

  loadSettingsFromPrefs();
  loadMaintenanceFromPrefs();

  pinMode(DHT1_PIN, INPUT_PULLUP);
  pinMode(DHT2_PIN, INPUT_PULLUP);

  dht1.begin();
  dht2.begin();

  analogReadResolution(12);

  analogSetPinAttenuation(MQ4_1_PIN, ADC_11db);
  analogSetPinAttenuation(MQ4_2_PIN, ADC_11db);
  analogSetPinAttenuation(SOUND_1_PIN, ADC_11db);
  analogSetPinAttenuation(SOUND_2_PIN, ADC_11db);
  analogSetPinAttenuation(LDR_PIN, ADC_11db);
  analogSetPinAttenuation(WATER_PIN, ADC_11db);

  pinMode(MQ4_1_PIN, INPUT);
  pinMode(MQ4_2_PIN, INPUT);
  pinMode(SOUND_1_PIN, INPUT);
  pinMode(SOUND_2_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(WATER_PIN, INPUT);

  pinMode(RELAY_FAN1, OUTPUT);
  pinMode(RELAY_FAN2, OUTPUT);
  pinMode(RELAY_LED, OUTPUT);

  fan1State = false;
  fan2State = false;
  ledState = false;
  applyRelays();

  calibrateSoundBaseline();

  startWiFi();
  startTimeSync();

  server.on("/", handleRoot);
  server.on("/api/status", handleStatus);
  server.on("/api/mode", handleMode);
  server.on("/api/relay", handleRelay);
  server.on("/api/settings", handleSettings);
  server.on("/api/calibrate", handleCalibrate);
  server.on("/api/demo", handleDemo);
  server.on("/api/maintenance/reset", handleMaintenanceReset);
  server.on("/manifest.json", handleManifest);
  server.on("/sw.js", handleServiceWorker);

  server.begin();

  Serial.println("Web server baslatildi.");
  Serial.println("Sistem hazir.");

  updateSensors();
  updateAutoControl();
}

// =======================
// LOOP
// =======================
void loop() {
  server.handleClient();
  ensureWiFiConnection();
  updateMaintenanceCounters();

  if (WiFi.status() == WL_CONNECTED && !isTimeReady()) {
    static unsigned long lastTimeRetry = 0;
    if (millis() - lastTimeRetry > 30000) {
      lastTimeRetry = millis();
      startTimeSync();
    }
  }

  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL) {
    lastSensorRead = now;

    updateSensors();
    updateAutoControl();

    Serial.println();
    Serial.println("========== DIJITAL KANGAL FINAL RAPOR ==========");
    Serial.print("Mod: ");
    Serial.println(autoMode ? "AUTO" : "MANUEL");

    Serial.print("DHT1: ");
    if (dht1Ok) {
      Serial.print(temp1, 1);
      Serial.print(" C | ");
      Serial.print(hum1, 1);
      Serial.println(" %");
    } else {
      Serial.println("OKUMA HATASI");
    }

    Serial.print("DHT2: ");
    if (dht2Ok) {
      Serial.print(temp2, 1);
      Serial.print(" C | ");
      Serial.print(hum2, 1);
      Serial.println(" %");
    } else {
      Serial.println("OKUMA HATASI");
    }

    Serial.print("Ortalama Sicaklik: ");
    Serial.println(avgTemp, 1);

    Serial.print("MQ4-1: ");
    Serial.print(mq4Value1);
    Serial.print(" | MQ4-2: ");
    Serial.print(mq4Value2);
    Serial.print(" | Ortalama: ");
    Serial.print(mq4Avg);
    Serial.print(" | Max: ");
    Serial.println(mq4Max);

    Serial.print("A Kapisi Ham Ses: ");
    Serial.print(soundValue1);
    Serial.print(" | B Kapisi Ham Ses: ");
    Serial.print(soundValue2);
    Serial.print(" | A Baz: ");
    Serial.print(soundBase1, 1);
    Serial.print(" | B Baz: ");
    Serial.print(soundBase2, 1);
    Serial.print(" | A Fark: ");
    Serial.print(soundDiff1);
    Serial.print(" | B Fark: ");
    Serial.print(soundDiff2);
    Serial.print(" | Max Fark: ");
    Serial.print(soundDiffMax);
    Serial.print(" | Stres Vurusu: ");
    Serial.print(soundStressHit ? "EVET" : "HAYIR");
    Serial.print(" | Sayac: ");
    Serial.println(soundHighCounter);

    Serial.print("LDR: ");
    Serial.print(ldrValue);
    Serial.print(" | Karanlik: ");
    Serial.println(darkEnvironment ? "EVET" : "HAYIR");

    Serial.print("Saat: ");
    Serial.print(currentTimeText());
    Serial.print(" | LED Saat Araligi: ");
    Serial.print(ledAllowedRangeText());
    Serial.print(" | LED Saat Izni: ");
    Serial.println(isLedAllowedByTime() ? "EVET" : "HAYIR");

    Serial.print("Su: ");
    Serial.print(waterValue);
    Serial.print(" | Su Az: ");
    Serial.println(waterLow ? "EVET" : "HAYIR");

    Serial.print("Bakim sureleri | Fan1: ");
    Serial.print(fan1RunSec / 3600.0, 2);
    Serial.print(" saat | Fan2: ");
    Serial.print(fan2RunSec / 3600.0, 2);
    Serial.print(" saat | LED: ");
    Serial.print(ledRunSec / 3600.0, 2);
    Serial.println(" saat");

    Serial.print("Fan 1: ");
    Serial.print(fan1State ? "ACIK" : "KAPALI");
    Serial.print(" | Fan 2: ");
    Serial.print(fan2State ? "ACIK" : "KAPALI");
    Serial.print(" | LED: ");
    Serial.println(ledState ? "ACIK" : "KAPALI");

    if (apMode) {
      Serial.print("Dashboard AP: http://");
      Serial.println(WiFi.softAPIP());
    } else if (WiFi.status() == WL_CONNECTED) {
      Serial.print("Dashboard: http://");
      Serial.println(WiFi.localIP());
      Serial.print("WiFi RSSI: ");
      Serial.println(WiFi.RSSI());
    }

    Serial.println("==============================================");
  }
}