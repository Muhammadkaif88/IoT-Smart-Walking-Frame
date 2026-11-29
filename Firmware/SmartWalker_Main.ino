#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <Wire.h>
#include <SoftwareSerial.h>
#include <TinyGPSPlus.h>
#include <EEPROM.h>
#include <math.h>

// SMART WALKER - ESP8266 MAIN CONTROLLER

#define MPU_SDA D2
#define MPU_SCL D1
#define GPS_RX D5
#define GPS_TX D0
#define SOS_PIN D6
#define BUZZER_PIN D7
#define BUZZER_ACTIVE HIGH

#define EEPROM_SIZE 512
#define CONFIG_MAGIC 0x57414C32UL

// -------- CHANGE THESE SETTINGS --------
const char DEFAULT_WIFI_SSID[] = "RAYAN7";
const char DEFAULT_WIFI_PASSWORD[] = "11223344";
const char DEFAULT_CAMERA_URL[] = "http://10.235.116.208:81/stream";

const char TELEGRAM_BOT_TOKEN[] = "PASTE_NEW_BOT_TOKEN_HERE";
const char TELEGRAM_CHAT_ID[] = "1898372058";
// ----------------------------------------

struct Settings {
  uint32_t magic;
  char ssid[33];
  char password[65];
  char cameraURL[128];
  float tiltLimit;
  uint16_t tiltConfirmSec;
  uint16_t recoverySec;
  uint16_t sosDurationSec;
  uint16_t longPressSec;
  uint8_t buzzerEnabled;
};

Settings cfg;
ESP8266WebServer server(80);
SoftwareSerial gpsSerial(GPS_RX, GPS_TX);
TinyGPSPlus gps;

float refX = 0, refY = 0, refZ = 1;
float tiltAngle = 0;

bool mpuOK = false;
bool calibrated = false;
bool gpsFix = false;
bool tiltAlert = false;
bool sosAlert = false;
bool buzzerMuted = false;
bool tiltTiming = false;
bool recoveryTiming = false;

double latitude = 0, longitude = 0, gpsAltitude = 0;

// MPU6050 sampled every 50 ms for quicker tilt response
unsigned long lastMpuRead = 0;
unsigned long tiltStart = 0;
unsigned long recoveryStart = 0;
unsigned long sosStart = 0;
unsigned long lastWiFiAttempt = 0;

bool lastRawButton = HIGH;
bool stableButton = HIGH;
bool buttonDown = false;
bool longPressHandled = false;

unsigned long rawChangedAt = 0;
unsigned long pressStartedAt = 0;

bool previousTiltAlert = false;
bool previousSOSAlert = false;

// ---------------- SETTINGS ----------------

void setDefaultSettings() {
  memset(&cfg, 0, sizeof(cfg));

  cfg.magic = CONFIG_MAGIC;
  strlcpy(cfg.ssid, DEFAULT_WIFI_SSID, sizeof(cfg.ssid));
  strlcpy(cfg.password, DEFAULT_WIFI_PASSWORD, sizeof(cfg.password));
  strlcpy(cfg.cameraURL, DEFAULT_CAMERA_URL, sizeof(cfg.cameraURL));

  cfg.tiltLimit = 35.0;
  cfg.tiltConfirmSec = 2;  // 0.2 seconds (0.1-second units)
  cfg.recoverySec = 3;     // 0.3 seconds (0.1-second units)
  cfg.sosDurationSec = 2;
  cfg.longPressSec = 2;
  cfg.buzzerEnabled = 1;
}

void loadSettings() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.get(0, cfg);

  if (cfg.magic != CONFIG_MAGIC) {
    setDefaultSettings();
    EEPROM.put(0, cfg);
    EEPROM.commit();
  }
}

void saveSettings() {
  cfg.magic = CONFIG_MAGIC;
  EEPROM.put(0, cfg);
  EEPROM.commit();
}

// ---------------- MPU6050 ----------------

bool readAcceleration(float &x, float &y, float &z) {
  Wire.beginTransmission(0x68);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(0x68, 6) != 6) return false;

  int16_t rx = (Wire.read() << 8) | Wire.read();
  int16_t ry = (Wire.read() << 8) | Wire.read();
  int16_t rz = (Wire.read() << 8) | Wire.read();

  x = rx / 16384.0;
  y = ry / 16384.0;
  z = rz / 16384.0;

  return true;
}

bool calibrateMPU() {
  Serial.println("Keep walker upright for calibration.");
  delay(1000);

  float sx = 0, sy = 0, sz = 0;
  int count = 0;

  for (int i = 0; i < 150; i++) {
    float x, y, z;

    if (readAcceleration(x, y, z)) {
      sx += x;
      sy += y;
      sz += z;
      count++;
    }

    delay(20);
    yield();
  }

  if (count < 120) return false;

  refX = sx / count;
  refY = sy / count;
  refZ = sz / count;

  float n = sqrt(refX * refX + refY * refY + refZ * refZ);

  if (n < 0.1) return false;

  refX /= n;
  refY /= n;
  refZ /= n;

  Serial.println("MPU6050 calibration complete.");
  return true;
}

void updateTilt() {
  float x, y, z;

  if (!readAcceleration(x, y, z)) {
    mpuOK = false;
    calibrated = false;
    tiltAlert = false;
    tiltTiming = false;
    recoveryTiming = false;
    return;
  }

  mpuOK = true;

  if (!calibrated) return;

  float n = sqrt(x*x + y*y + z*z);
  if (n < 0.1) return;

  x /= n;
  y /= n;
  z /= n;

  float dot = constrain(
    x * refX + y * refY + z * refZ,
    -1.0, 1.0
  );

  tiltAngle = acos(dot) * 180.0 / PI;

  unsigned long now = millis();

  if (tiltAngle >= cfg.tiltLimit) {
    recoveryTiming = false;

    if (!tiltTiming) {
      tiltTiming = true;
      tiltStart = now;
    }

    if (now - tiltStart >= (unsigned long)cfg.tiltConfirmSec * 100UL) {
      tiltAlert = true;
    }
  } else {
    tiltTiming = false;

    if (tiltAlert) {
      if (!recoveryTiming) {
        recoveryTiming = true;
        recoveryStart = now;
      }

      if (now - recoveryStart >= (unsigned long)cfg.recoverySec * 100UL) {
        tiltAlert = false;
        recoveryTiming = false;
      }
    } else {
      recoveryTiming = false;
    }
  }
}

// ---------------- GPS ----------------

void updateGPS() {
  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }

  gpsFix = gps.location.isValid() && gps.location.age() < 5000;

  if (gpsFix) {
    latitude = gps.location.lat();
    longitude = gps.location.lng();

    if (gps.altitude.isValid()) {
      gpsAltitude = gps.altitude.meters();
    }
  }
}

// ---------------- TELEGRAM ----------------

String urlEncode(const String &s) {
  String out;
  const char hex[] = "0123456789ABCDEF";

  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];

    if ((c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') ||
        c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else if (c == ' ') {
      out += "%20";
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0x0F];
    }
  }

  return out;
}

bool telegramConfigured() {
  return strlen(TELEGRAM_BOT_TOKEN) > 20 &&
         String(TELEGRAM_BOT_TOKEN) != "PASTE_YOUR_BOT_TOKEN" &&
         String(TELEGRAM_BOT_TOKEN) != "PASTE_NEW_BOT_TOKEN_HERE" &&
         strlen(TELEGRAM_CHAT_ID) > 2;
}

void sendTelegramAlert(const String &title, const String &detail) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Telegram: WiFi disconnected.");
    return;
  }

  if (!telegramConfigured()) {
    Serial.println("Telegram token not configured.");
    return;
  }

  String msg = "SMART WALKER SAFETY ALERT\n";
  msg += title + "\n";
  msg += detail;
  msg += "\nTilt angle: " + String(tiltAngle, 1) + " degrees";

  if (gpsFix) {
    msg += "\nGPS location: https://www.google.com/maps?q=";
    msg += String(latitude, 6) + "," + String(longitude, 6);
  } else {
    msg += "\nGPS location: no valid fix yet";
  }

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(7000);

  HTTPClient https;

  String url = "https://api.telegram.org/bot";
  url += TELEGRAM_BOT_TOKEN;
  url += "/sendMessage";

  if (!https.begin(client, url)) {
    Serial.println("Telegram HTTPS connection failed.");
    return;
  }

  https.setTimeout(7000);
  https.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String body = "chat_id=" + urlEncode(String(TELEGRAM_CHAT_ID));
  body += "&text=" + urlEncode(msg);

  int code = https.POST(body);

  Serial.printf("Telegram HTTP response: %d\n", code);

  if (code > 0) {
    Serial.println(https.getString());
  }

  https.end();
}

// ---------------- BUTTON / BUZZER ----------------

void updateButton() {
  unsigned long now = millis();
  bool raw = digitalRead(SOS_PIN);

  if (raw != lastRawButton) {
    lastRawButton = raw;
    rawChangedAt = now;
  }

  if (now - rawChangedAt < 35) return;

  if (raw != stableButton) {
    stableButton = raw;

    if (stableButton == LOW) {
      buttonDown = true;
      pressStartedAt = now;
      longPressHandled = false;
    } else {
      if (buttonDown && !longPressHandled) {
        sosAlert = true;
        sosStart = now;
        buzzerMuted = false;
        Serial.println("SOS activated.");
      }

      buttonDown = false;
    }
  }

  if (buttonDown && !longPressHandled &&
      now - pressStartedAt >= (unsigned long)cfg.longPressSec * 1000UL) {
    longPressHandled = true;
    buzzerMuted = true;
    Serial.println("Buzzer muted.");
  }

  if (sosAlert &&
      now - sosStart >= (unsigned long)cfg.sosDurationSec * 1000UL) {
    sosAlert = false;
  }
}

bool buzzerIsOn() {
  return cfg.buzzerEnabled && !buzzerMuted && (sosAlert || tiltAlert);
}

// ---------------- DASHBOARD HTML ----------------
// IMPORTANT: Keep ALL HTML and JavaScript between R"HTML( and )HTML";

const char PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Smart Walker Safety</title>

<style>
*{box-sizing:border-box}
body{margin:0;background:#0b1220;color:#eef3ff;font-family:Arial}
header{padding:17px;background:#14223a;display:flex;justify-content:space-between;align-items:center;gap:10px}
h1{font-size:21px;margin:0}
.sub{font-size:13px;color:#aab9d2;line-height:1.5}
main{max-width:1050px;margin:auto;padding:14px}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}
.card{background:#17243a;border:1px solid #2b3d58;border-radius:14px;padding:16px;margin-bottom:12px;min-width:0}
.label{font-size:13px;color:#aab9d2}
.val{font-size:21px;font-weight:bold;margin-top:9px;overflow-wrap:anywhere}
.good{color:#58e0a0}
.bad{color:#ff6877}
.warn{color:#ffd166}
button,.btn{border:0;border-radius:9px;background:#326cf5;color:white;padding:11px 14px;cursor:pointer;text-decoration:none;display:inline-block}
input{width:100%;padding:11px;margin:7px 0 12px;border-radius:8px;border:1px solid #40516c;background:#0b1220;color:white}
#camera{width:100%;max-height:70vh;object-fit:contain;background:#000;border-radius:10px;min-height:150px}
a{color:#8bbcff}
/* Emergency popup */
#alertOverlay{display:none;position:fixed;inset:0;z-index:9999;background:rgba(3,8,18,.88);align-items:center;justify-content:center;padding:18px}
#alertOverlay.show{display:flex}
.alertBox{width:min(100%,520px);background:#241521;border:2px solid #ff4058;border-radius:18px;padding:24px;text-align:center;box-shadow:0 0 35px rgba(255,40,70,.35);animation:alertPulse 1s infinite alternate}
.alertBox.sos{border-color:#ff9f43;box-shadow:0 0 35px rgba(255,159,67,.3)}
.alertIcon{font-size:48px;margin-bottom:8px}
.alertTitle{font-size:25px;font-weight:800;color:#ff6877;margin:8px 0}
.alertBody{color:#f4dce1;line-height:1.6;margin:12px 0}
.alertMeta{background:#160e18;border-radius:10px;padding:12px;margin:14px 0;text-align:left;line-height:1.7;overflow-wrap:anywhere}
#ackBtn{width:100%;font-size:16px;font-weight:bold;background:#e52f49;padding:15px;margin-top:8px}
#ackBtn.sos{background:#d97706}
@keyframes alertPulse{from{transform:scale(1);border-color:#ff4058}to{transform:scale(1.015);border-color:#ff9aa7}}
@media(max-width:600px){.grid{grid-template-columns:1fr}h1{font-size:18px}.alertBox{padding:19px}.alertTitle{font-size:21px}}
</style>
</head>

<body>
<header>
<div>
<h1>Smart Walker Safety</h1>
<div class="sub">Local Wi-Fi monitoring dashboard</div>
</div>
<a class="btn" href="/settings">Settings</a>
</header>

<main>
<div class="grid">

<div class="card">
<div class="label">ESP8266 Connection</div>
<div class="val warn" id="online">Connecting...</div>
<div class="sub" id="ip"></div>
</div>

<div class="card">
<div class="label">MPU6050 Calibration</div>
<div class="val warn" id="cal">Checking...</div>
<div class="sub" id="ref"></div>
</div>

<div class="card">
<div class="label">Tilt Angle</div>
<div class="val" id="angle">--</div>
</div>

<div class="card">
<div class="label">Tilt / Possible Fall</div>
<div class="val" id="tilt">--</div>
</div>

<div class="card">
<div class="label">SOS Emergency</div>
<div class="val" id="sos">--</div>
<div class="sub">Short press: SOS. Long press: mute buzzer.</div>
</div>

<div class="card">
<div class="label">Buzzer</div>
<div class="val" id="buzzer">--</div>
<div class="sub" id="mute"></div>
</div>

<div class="card">
<div class="label">GPS Status</div>
<div class="val" id="gps">Waiting...</div>
<div class="sub" id="coords"></div>
<p><a id="map" target="_blank">Open Google Maps</a></p>
</div>

<div class="card">
<div class="label">GPS Altitude</div>
<div class="val" id="alt">--</div>
</div>

</div>

<div class="card">
<h3>Emergency Status</h3>
<div id="event">Waiting for device data...</div>
<p class="sub" id="updated"></p>
<button onclick="enableNotifications()">Enable Browser Notifications</button>
<button onclick="enableAlertSound()" style="background:#b4233c">Enable Alert Sound</button>
<span class="sub" id="notifyStatus">Allow notifications and enable sound once after opening the dashboard.</span>
<div class="sub" id="soundStatus">Alert sound: not enabled</div>
</div>

<div class="card">
<h3>Live Camera</h3>
<input id="camurl" placeholder="http://camera-ip:81/stream">
<button onclick="setCamera()">Connect Camera</button>
<p class="sub" id="camstatus">Enter camera URL and connect.</p>
<img id="camera" alt="Camera stream">
<p><a id="direct" target="_blank">Open stream separately</a></p>
</div>

<!-- Emergency popup: shown on a new tilt or SOS event -->
<div id="alertOverlay" role="alertdialog" aria-modal="true" aria-labelledby="alertTitle">
  <div class="alertBox" id="alertBox">
    <div class="alertIcon" id="alertIcon">⚠️</div>
    <div class="alertTitle" id="alertTitle">EMERGENCY ALERT</div>
    <div class="alertBody" id="alertBody">Please check the Smart Walker user immediately.</div>
    <div class="alertMeta" id="alertMeta"></div>
    <button id="ackBtn" onclick="acknowledgeAlert()">ACKNOWLEDGE ALERT</button>
  </div>
</div>

</main>

<script>
const $=id=>document.getElementById(id);
let prevTilt=false,prevSOS=false;
let audioCtx=null, soundEnabled=false, alarmTimer=null, activePopup=false;

let cam=localStorage.getItem('walkerCam')||'CAMERA_DEFAULT';
$('camurl').value=cam;

const enableNotifications = () => {
  if(!('Notification' in window)){
    $('notifyStatus').textContent='Browser notifications not supported.';
    return;
  }

  Notification.requestPermission().then(p=>{
    $('notifyStatus').textContent=
      p==='granted'
      ?'Browser notifications enabled while this page stays open.'
      :'Permission denied. Telegram alerts are separate.';
  });
}

const enableAlertSound = async () => {
  try{
    const AudioContextClass=window.AudioContext||window.webkitAudioContext;
    if(!AudioContextClass){
      $('soundStatus').textContent='Alert sound is not supported by this browser.';
      return;
    }
    if(!audioCtx) audioCtx=new AudioContextClass();
    if(audioCtx.state==='suspended') await audioCtx.resume();
    soundEnabled=true;
    $('soundStatus').textContent='Alert sound: ENABLED';
    $('notifyStatus').textContent='Sound enabled. Keep this dashboard tab open for live alerts.';
    if(activePopup) startAlarmSound();
  }catch(e){
    $('soundStatus').textContent='Could not enable sound. Check browser permissions.';
  }
};

// Ambulance-style electronic siren sweep. One sweep rises and falls
// between low and high tones, then repeats while the emergency is active.
const playSirenSweep = () => {
  if(!soundEnabled||!audioCtx||audioCtx.state!=='running') return;
  try{
    const now=audioCtx.currentTime;
    const oscillator=audioCtx.createOscillator();
    const gain=audioCtx.createGain();

    oscillator.type='sawtooth';
    oscillator.frequency.setValueAtTime(650,now);
    oscillator.frequency.linearRampToValueAtTime(1250,now+0.48);
    oscillator.frequency.linearRampToValueAtTime(650,now+0.96);

    gain.gain.setValueAtTime(0.0001,now);
    gain.gain.linearRampToValueAtTime(0.20,now+0.06);
    gain.gain.setValueAtTime(0.20,now+0.86);
    gain.gain.linearRampToValueAtTime(0.0001,now+1.02);

    oscillator.connect(gain);
    gain.connect(audioCtx.destination);
    oscillator.start(now);
    oscillator.stop(now+1.04);
    oscillator.onended=()=>{
      try{ oscillator.disconnect(); gain.disconnect(); }catch(e){}
    };
  }catch(e){}
};

const startAlarmSound = () => {
  if(!soundEnabled||alarmTimer) return;
  playSirenSweep();
  alarmTimer=window.setInterval(playSirenSweep,1150);
};

const stopAlarmSound = () => {
  if(alarmTimer){
    window.clearInterval(alarmTimer);
    alarmTimer=null;
  }
};

const showEmergencyPopup = (type, d) => {
  activePopup=true;
  const isSOS=type==='SOS';
  $('alertBox').className=isSOS?'alertBox sos':'alertBox';
  $('alertIcon').textContent=isSOS?'🆘':'⚠️';
  $('alertTitle').textContent=isSOS?'SOS EMERGENCY':'TILT ALERT / POSSIBLE FALL';
  $('alertTitle').style.color=isSOS?'#ffb45c':'#ff6877';
  $('alertBody').textContent=isSOS
    ?'The SOS button has been activated. Please check the Smart Walker user immediately.'
    :'Possible fall detected. Please check the Smart Walker user immediately.';
  let details='Tilt angle: '+Number(d.tilt||0).toFixed(1)+'°';
  if(d.gps_fix){
    details+='\\nGPS: '+Number(d.lat).toFixed(6)+', '+Number(d.lon).toFixed(6);
    details+='\\n<a target="_blank" rel="noopener" href="https://www.google.com/maps?q='+d.lat+','+d.lon+'">Open live location in Google Maps</a>';
  }else{
    details+='\\nGPS: Waiting for a valid location fix';
  }
  $('alertMeta').innerHTML=details.replace(/\\n/g,'<br>');
  $('ackBtn').className=isSOS?'sos':'';
  $('alertOverlay').classList.add('show');
  startAlarmSound();

  if('Notification' in window && Notification.permission==='granted'){
    try{
      new Notification(isSOS?'SMART WALKER SOS':'SMART WALKER TILT ALERT',{
        body:isSOS?'SOS button activated. Check the user.':'Possible fall detected. Tilt: '+Number(d.tilt||0).toFixed(1)+' degrees.',
        tag:'smart-walker-'+type,
        renotify:true
      });
    }catch(e){}
  }
};

const acknowledgeAlert = () => {
  activePopup=false;
  $('alertOverlay').classList.remove('show');
  stopAlarmSound();
};

const setCamera = () => {
  let u=$('camurl').value.trim();

  if(!/^https?:\/\//i.test(u)){
    alert('Enter a valid camera stream URL');
    return;
  }

  cam=u;
  localStorage.setItem('walkerCam',u);
  $('camera').src=u;
  $('direct').href=u;
  $('camstatus').textContent='Camera stream requested: '+u;
};

if(cam){
  $('camera').src=cam;
  $('direct').href=cam;
}

$('camera').onerror=()=>{
  $('camstatus').textContent='Camera stream unavailable. Check camera IP and Wi-Fi.';
};

const setVal = (id,t,c) => {
  $(id).textContent=t;
  $(id).className='val '+c;
}

const refresh = async () => {
  try{
    let r=await fetch('/api?t='+Date.now(),{cache:'no-store'});
    if(!r.ok)throw Error('HTTP '+r.status);

    let d=await r.json();

    if(d.tilt_alert&&!prevTilt){
      showEmergencyPopup('TILT',d);
    }

    if(d.sos&&!prevSOS){
      showEmergencyPopup('SOS',d);
    }

    prevTilt=d.tilt_alert;
    prevSOS=d.sos;

    setVal('online','ONLINE','good');
    $('ip').textContent='http://'+location.host;

    setVal('cal',d.calibrated?'READY':'NOT READY',d.calibrated?'good':'bad');
    $('ref').textContent='Measured relative to the power-on reference position';

    setVal('angle',d.mpu_ok?d.tilt.toFixed(1)+'°':'SENSOR ERROR',d.mpu_ok?'good':'bad');
    setVal('tilt',d.tilt_alert?'TILT ALERT':'NORMAL',d.tilt_alert?'bad':'good');
    setVal('sos',d.sos?'SOS ACTIVE':'NORMAL',d.sos?'bad':'good');
    setVal('buzzer',d.buzzer?'ON':'OFF',d.buzzer?'bad':'good');

    $('mute').textContent=d.muted?'Buzzer muted':'Long press SOS to mute';

    $('gps').textContent=d.gps_fix?'GPS FIX OK':'Searching for satellites';

    $('coords').textContent=d.gps_fix
      ?d.lat.toFixed(6)+', '+d.lon.toFixed(6)
      :'No valid GPS fix';

    $('map').href=d.gps_fix
      ?'https://www.google.com/maps?q='+d.lat+','+d.lon
      :'#';

    $('alt').textContent=d.gps_fix?d.alt.toFixed(1)+' m':'--';

    let m=d.sos?'SOS EMERGENCY':
      d.tilt_alert?'TILT / POSSIBLE FALL':
      !d.mpu_ok?'MPU6050 ERROR':
      !d.calibrated?'CALIBRATION NOT READY':
      'SYSTEM NORMAL';

    $('event').textContent=m;
    $('event').className=(d.sos||d.tilt_alert||!d.mpu_ok||!d.calibrated)?'bad':'good';

    $('updated').textContent='Updated: '+new Date().toLocaleTimeString();

  }catch(e){
    setVal('online','API ERROR','bad');
    $('event').textContent='Cannot reach ESP8266 /api: '+e.message;
    $('event').className='bad';
  }
};

setInterval(refresh,200);
refresh();
</script>

</body>
</html>
)HTML";

// ---------------- SETTINGS PAGE ----------------

String settingsPage(){
  String p=R"HTML(
<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Walker Settings</title>
<style>
body{margin:0;background:#0b1220;color:#eef3ff;font-family:Arial}
main{max-width:650px;margin:auto;padding:16px}
.card{background:#17243a;border:1px solid #30415a;border-radius:14px;padding:18px}
label{display:block;margin-top:13px;color:#c4d1e5}
input{width:100%;padding:11px;margin-top:6px;border-radius:8px;border:1px solid #40516c;background:#0b1220;color:white}
button,a{display:inline-block;margin-top:18px;padding:12px 16px;border:0;border-radius:8px;background:#326cf5;color:white;text-decoration:none}
small{color:#aab9d2;line-height:1.6}
</style>
</head>
<body>
<main>
<div class="card">
<h2>Smart Walker Settings</h2>
<form action="/save" method="POST">

<label>Wi-Fi name (SSID)</label>
<input name="ssid" maxlength="32" required value=")HTML";

  p+=String(cfg.ssid);

  p+=R"HTML(">
<label>Wi-Fi password (blank keeps current password)</label>
<input name="pass" type="password" maxlength="64">

<label>ESP32-CAM stream URL</label>
<input name="cam" maxlength="127" required value=")HTML";

  p+=String(cfg.cameraURL);

  p+=R"HTML(">
<label>Tilt threshold (degrees, 10-80)</label>
<input name="tilt" type="number" min="10" max="80" required value=")HTML";

  p+=String(cfg.tiltLimit,1);

  p+=R"HTML(">
<label>Tilt detection delay (0.1-second units; 2 = 0.2 sec)</label>
<input name="tiltsec" type="number" min="1" max="10" required value=")HTML";

  p+=String(cfg.tiltConfirmSec);

  p+=R"HTML(">
<label>Alert clear delay (0.1-second units; 3 = 0.3 sec, range 1-10)</label>
<input name="recovery" type="number" min="1" max="10" required value=")HTML";

  p+=String(cfg.recoverySec);

  p+=R"HTML(">
<label>SOS duration (seconds, 1-30)</label>
<input name="sossec" type="number" min="1" max="30" required value=")HTML";

  p+=String(cfg.sosDurationSec);

  p+=R"HTML(">
<label>Long press to mute (seconds, 1-10)</label>
<input name="longsec" type="number" min="1" max="10" required value=")HTML";

  p+=String(cfg.longPressSec);

  p+=R"HTML(">
<label>
<input style="width:auto" name="buzzer" type="checkbox" value="1")HTML";

  if(cfg.buzzerEnabled) p+=" checked";

  p+=R"HTML(>
Enable buzzer
</label>

<small>
Telegram token and chat ID are configured in the Arduino sketch.
Saving restarts ESP8266.
</small>

<br>
<button type="submit">Save and Restart</button>
</form>

<a href="/">Back to Dashboard</a>
</div>
</main>
</body>
</html>
)HTML";

  return p;
}

// ---------------- WEB HANDLERS ----------------

void handleRoot(){
  String page=FPSTR(PAGE);
  page.replace("CAMERA_DEFAULT",String(cfg.cameraURL));

  server.sendHeader("Cache-Control","no-store");
  server.send(200,"text/html",page);
}

void handleAPI(){
  String j="{";

  j+="\"mpu_ok\":"+String(mpuOK?"true":"false");
  j+=",\"calibrated\":"+String(calibrated?"true":"false");
  j+=",\"normal_angle\":"+String(0.0,1);
  j+=",\"tilt\":"+String(tiltAngle,1);
  j+=",\"tilt_alert\":"+String(tiltAlert?"true":"false");
  j+=",\"sos\":"+String(sosAlert?"true":"false");
  j+=",\"buzzer\":"+String(buzzerIsOn()?"true":"false");
  j+=",\"muted\":"+String(buzzerMuted?"true":"false");
  j+=",\"gps_fix\":"+String(gpsFix?"true":"false");
  j+=",\"lat\":"+String(latitude,6);
  j+=",\"lon\":"+String(longitude,6);
  j+=",\"alt\":"+String(gpsAltitude,1);

  j+="}";

  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",j);
}

void handleSettings(){
  server.send(200,"text/html",settingsPage());
}

void handleSave(){
  if(!server.hasArg("ssid")||!server.hasArg("cam")||
     !server.hasArg("tilt")||!server.hasArg("tiltsec")||
     !server.hasArg("recovery")||!server.hasArg("sossec")||
     !server.hasArg("longsec")){
    server.send(400,"text/plain","Missing settings fields.");
    return;
  }

  String ssid=server.arg("ssid");
  String pass=server.arg("pass");
  String cam=server.arg("cam");

  float t=server.arg("tilt").toFloat();
  int ts=server.arg("tiltsec").toInt();
  int rs=server.arg("recovery").toInt();
  int ss=server.arg("sossec").toInt();
  int ls=server.arg("longsec").toInt();

  if(ssid.length()<1||ssid.length()>32||pass.length()>64||
     cam.length()<8||cam.length()>127||t<10||t>80||
     ts<1||ts>10||rs<1||rs>10||ss<1||ss>30||ls<1||ls>10){

    server.send(400,"text/plain","Invalid settings values.");
    return;
  }

  strlcpy(cfg.ssid,ssid.c_str(),sizeof(cfg.ssid));

  if(pass.length()>0){
    strlcpy(cfg.password,pass.c_str(),sizeof(cfg.password));
  }

  strlcpy(cfg.cameraURL,cam.c_str(),sizeof(cfg.cameraURL));

  cfg.tiltLimit=t;
  cfg.tiltConfirmSec=ts;
  cfg.recoverySec=rs;
  cfg.sosDurationSec=ss;
  cfg.longPressSec=ls;
  cfg.buzzerEnabled=server.hasArg("buzzer")?1:0;

  saveSettings();

  server.send(200,"text/html",
    "<html><body><h2>Settings saved. ESP8266 restarting.</h2></body></html>");

  delay(1200);
  ESP.restart();
}

// ---------------- SETUP ----------------

void setup(){
  Serial.begin(115200);
  delay(300);

  loadSettings();

  pinMode(SOS_PIN,INPUT_PULLUP);
  pinMode(BUZZER_PIN,OUTPUT);

  digitalWrite(BUZZER_PIN,LOW);

  Wire.begin(MPU_SDA,MPU_SCL);
  Wire.setClock(100000);

  Wire.beginTransmission(0x68);
  Wire.write(0x6B);
  Wire.write(0x00);

  mpuOK=(Wire.endTransmission()==0);

  if(mpuOK){
    calibrated=calibrateMPU();
  }else{
    Serial.println("MPU6050 not detected. Check wiring.");
  }

  gpsSerial.begin(9600);

  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.ssid,cfg.password);

  Serial.print("Connecting to WiFi");

  unsigned long start=millis();

  while(WiFi.status()!=WL_CONNECTED && millis()-start<20000){
    delay(300);
    Serial.print(".");
  }

  Serial.println();

  if(WiFi.status()==WL_CONNECTED){
    Serial.print("Dashboard: http://");
    Serial.println(WiFi.localIP());
  }else{
    Serial.println("WiFi connection failed. Check credentials.");
  }

  server.on("/",HTTP_GET,handleRoot);
  server.on("/api",HTTP_GET,handleAPI);
  server.on("/settings",HTTP_GET,handleSettings);
  server.on("/save",HTTP_POST,handleSave);

  server.onNotFound([](){
    server.send(404,"text/plain","Not found");
  });

  server.begin();

  Serial.println("Smart Walker dashboard started.");
}

// ---------------- MAIN LOOP ----------------

void loop(){
  server.handleClient();

  updateGPS();

  if(millis()-lastMpuRead>=50){
    lastMpuRead=millis();
    updateTilt();
  }

  updateButton();

  if(tiltAlert&&!previousTiltAlert){
    sendTelegramAlert(
      "TILT / POSSIBLE FALL DETECTED",
      "MPU6050 tilt threshold exceeded."
    );
    buzzerMuted=false;
  }

  if(sosAlert&&!previousSOSAlert){
    sendTelegramAlert(
      "SOS BUTTON ACTIVATED",
      "The walker SOS button was pressed."
    );
    buzzerMuted=false;
  }

  previousTiltAlert=tiltAlert;
  previousSOSAlert=sosAlert;

  digitalWrite(
    BUZZER_PIN,
    buzzerIsOn()?BUZZER_ACTIVE:LOW
  );

  if(WiFi.status()!=WL_CONNECTED &&
     millis()-lastWiFiAttempt>15000){

    lastWiFiAttempt=millis();
    WiFi.disconnect();
    WiFi.begin(cfg.ssid,cfg.password);

    Serial.println("WiFi reconnect attempt...");
  }

  yield();
}