#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Arduino_JSON.h>

#define MQ2_PIN 34
const float R_TOP = 10.0;
const float R_BOTTOM = 22.0;

const char* WIFI_SSID = "Sooraj";
const char* WIFI_PASSWORD = "Sooraj9526";

WebServer server(80);

int adcRaw = 0;
float espVoltage = 0.0;
float mq2Vout = 0.0;
int filteredADC = 0;
int baselineADC = 0;
int gasPercentage = 0;
String gasStatusStr = "Initializing";
bool isDanger = false;

bool calibrationComplete = false;
unsigned long calibrationStart = 0;
const unsigned long CALIBRATION_TIME = 10000;
int adcValues[10] = {0};
int filterIndex = 0;

unsigned long lastSensorRead = 0;
const long READ_INTERVAL = 50;

int confirmedStatus = 0;
int statusConfirmCount = 0;
const int STATUS_CONFIRM_COUNT = 3;
int lastGasPercent = 0;

void readSensorFiltered() {
  long sum = 0;
  for (int i = 0; i < 8; i++) {
    sum += analogRead(MQ2_PIN);
    delayMicroseconds(500);
  }
  adcRaw = sum / 8;
  
  espVoltage = adcRaw * (3.3 / 4095.0);
  mq2Vout = espVoltage * ((R_TOP + R_BOTTOM) / R_BOTTOM);
}

void applyMovingAverage() {
  adcValues[filterIndex] = adcRaw;
  filterIndex = (filterIndex + 1) % 10;
  
  long sum = 0;
  for (int i = 0; i < 10; i++) sum += adcValues[i];
  filteredADC = sum / 10;
}

void updateGasStatus() {
  if (!calibrationComplete) {
    gasStatusStr = "Calibrating";
    gasPercentage = 0;
    isDanger = false;
    return;
  }
  
  int delta = filteredADC - baselineADC;
  int deadBand = max(5, (int)(baselineADC * 0.05));
  
  if (delta < 0) delta = 0;
  if (delta < deadBand) delta = 0;
  
  gasPercentage = int((float)delta / baselineADC * 100.0);
  if (gasPercentage < 0) gasPercentage = 0;
  if (gasPercentage > 100) gasPercentage = 100;
  
  int newStatus = 0;
  if (gasPercentage >= 50) newStatus = 2;
  else if (gasPercentage >= 20) newStatus = 1;
  else newStatus = 0;
  
  if (newStatus != confirmedStatus) {
    statusConfirmCount++;
    if (statusConfirmCount >= STATUS_CONFIRM_COUNT) {
      confirmedStatus = newStatus;
      statusConfirmCount = 0;
    }
  } else {
    statusConfirmCount = 0;
  }
  
  switch (confirmedStatus) {
    case 2:
      gasStatusStr = "Danger";
      isDanger = true;
      break;
    case 1:
      gasStatusStr = "Warning";
      isDanger = false;
      break;
    default:
      gasStatusStr = "Normal";
      isDanger = false;
      break;
  }
  lastGasPercent = gasPercentage;
}

String getUptime() {
  unsigned long secs = millis() / 1000;
  return String(secs / 3600) + "h " + String((secs % 3600) / 60) + "m " + String(secs % 60) + "s";
}

String getHtmlPage() {
  return R"rawliteral(
<!DOCTYPE HTML>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>MQ-2 Gas Monitor</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      font-family: 'Segoe UI', system-ui, -apple-system, sans-serif;
      background: linear-gradient(135deg, #0a0a1a, #11112d, #1a1a3a);
      color: #e0e0ff;
      min-height: 100vh;
      padding: 15px;
    }
    .container { max-width: 1200px; margin: 0 auto; }
    h1 { text-align: center; color: #4cc9f0; margin: 15px 0; font-size: 1.8rem; }
    .cards { display: grid; grid-template-columns: repeat(auto-fit, minmax(150px, 1fr)); gap: 12px; margin-bottom: 15px; }
    .card {
      background: rgba(255,255,255,0.05);
      border-radius: 12px;
      padding: 12px;
      text-align: center;
      backdrop-filter: blur(10px);
      border: 1px solid rgba(255,255,255,0.1);
    }
    .card-value { font-size: 1.5rem; font-weight: bold; margin: 6px 0; }
    .card-label { font-size: 0.75rem; opacity: 0.7; }
    .graphs { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 15px; margin-bottom: 15px; }
    .graph-card {
      background: rgba(0,0,0,0.25);
      border-radius: 12px;
      padding: 12px;
      border: 1px solid rgba(255,255,255,0.08);
    }
    canvas { width: 100%; height: 140px; background: rgba(0,0,0,0.3); border-radius: 8px; display: block; }
    .panel {
      background: rgba(255,255,255,0.05);
      border-radius: 12px;
      padding: 15px;
      backdrop-filter: blur(10px);
      border: 1px solid rgba(255,255,255,0.1);
      margin-bottom: 15px;
    }
    .progress-container { background: rgba(255,255,255,0.1); border-radius: 8px; height: 22px; margin: 8px 0; overflow: hidden; }
    .progress-bar { height: 100%; border-radius: 8px; background: linear-gradient(90deg, #00ff00, #ffaa00, #ff0000); transition: width 0.3s; }
    .alert {
      position: fixed; top: 20px; left: 50%; transform: translateX(-50%);
      background: rgba(255,0,0,0.95); color: white; padding: 12px 25px;
      border-radius: 25px; z-index: 1000; display: none;
      animation: blink 0.5s infinite; font-weight: bold;
    }
    @keyframes blink { 0%,100%{opacity:0.7;} 50%{opacity:1;} }
    .status-badge { padding: 4px 12px; border-radius: 15px; font-size: 0.9rem; display: inline-block; }
    .status-normal { background: rgba(0,255,0,0.15); color: #00ff00; }
    .status-warning { background: rgba(255,170,0,0.15); color: #ffaa00; }
    .status-danger { background: rgba(255,0,0,0.15); color: #ff0000; }
    .calibrating { color: #ffaa00; font-style: italic; }
    #fetch-status { float: right; font-size: 0.8rem; opacity: 0.6; }
  </style>
</head>
<body>
  <div class="alert" id="alert">⚠️ GAS DETECTED - EVACUATE!</div>
  <div class="container">
    <h1>MQ-2 Gas & Smoke Monitor <span id="fetch-status">● Live</span></h1>
    
    <div class="cards">
      <div class="card">
        <div class="card-label">ADC Raw</div>
        <div class="card-value" id="adc-raw">--</div>
      </div>
      <div class="card">
        <div class="card-label">Filtered ADC</div>
        <div class="card-value" id="filtered-adc">--</div>
      </div>
      <div class="card">
        <div class="card-label">Baseline ADC</div>
        <div class="card-value" id="baseline-adc">--</div>
      </div>
      <div class="card">
        <div class="card-label">Gas Percent</div>
        <div class="card-value" id="gas-percent">--%</div>
      </div>
    </div>

    <div class="cards">
      <div class="card">
        <div class="card-label">Pin Voltage (ESP32)</div>
        <div class="card-value" id="pin-voltage">-- V</div>
      </div>
      <div class="card">
        <div class="card-label">MQ2 Voltage (Calc)</div>
        <div class="card-value" id="mq2-voltage">-- V</div>
      </div>
      <div class="card">
        <div class="card-label">Status</div>
        <div class="card-value" id="gas-status">--</div>
      </div>
      <div class="card">
        <div class="card-label">WiFi RSSI</div>
        <div class="card-value" id="wifi-rssi">-- dBm</div>
      </div>
    </div>

    <div class="cards">
      <div class="card">
        <div class="card-label">ESP32 IP</div>
        <div class="card-value" id="esp-ip" style="font-size:1.1rem">--</div>
      </div>
      <div class="card">
        <div class="card-label">Uptime</div>
        <div class="card-value" id="uptime">--</div>
      </div>
      <div class="card" style="grid-column: span 2;">
        <div class="card-label">Gas Level</div>
        <div class="progress-container"><div class="progress-bar" id="gas-percentage-bar" style="width:0%"></div></div>
        <div class="card-value" id="gas-percentage" style="font-size:1.1rem">0%</div>
      </div>
    </div>

    <div class="graphs">
      <div class="graph-card"><h3 style="margin-bottom:8px">Filtered ADC (0-4095)</h3><canvas id="adc-chart"></canvas></div>
      <div class="graph-card"><h3 style="margin-bottom:8px">Gas Percentage (0-100%)</h3><canvas id="gas-chart"></canvas></div>
    </div>

    <div class="panel">
      <h3>Sensor Information</h3>
      <p>MQ-2 on GPIO34 | Voltage Divider: 10kΩ top, 22kΩ bottom | Calibration: 10s baseline</p>
      <p class="calibrating" id="calibration-msg">Calibrating baseline...</p>
    </div>
  </div>

  <script>
    const HISTORY_SIZE = 100;
    let adcData = new Array(HISTORY_SIZE).fill(0);
    let gasData = new Array(HISTORY_SIZE).fill(0);
    
    const adcCanvas = document.getElementById('adc-chart');
    const gasCanvas = document.getElementById('gas-chart');
    const adcCtx = adcCanvas.getContext('2d');
    const gasCtx = gasCanvas.getContext('2d');

    function smoothDraw(ctx, data, color, maxVal) {
      const w = ctx.canvas.width;
      const h = ctx.canvas.height;
      ctx.clearRect(0, 0, w, h);
      
      ctx.fillStyle = 'rgba(0,0,0,0.2)';
      ctx.fillRect(0, 0, w, h);
      
      ctx.beginPath();
      ctx.strokeStyle = color;
      ctx.lineWidth = 2.5;
      ctx.lineCap = 'round';
      ctx.lineJoin = 'round';
      
      const step = w / (HISTORY_SIZE - 1);
      data.forEach((val, i) => {
        const x = i * step;
        const y = h - (val / maxVal) * (h - 20);
        if (i === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      });
      ctx.stroke();
      
      ctx.strokeStyle = 'rgba(255,255,255,0.05)';
      ctx.lineWidth = 1;
      for (let i = 0; i <= 4; i++) {
        const y = (h / 4) * i;
        ctx.beginPath();
        ctx.moveTo(0, y);
        ctx.lineTo(w, y);
        ctx.stroke();
      }
    }

    function updateData(d) {
      adcData.push(d.filteredADC);
      adcData.shift();
      gasData.push(d.gasPercentage);
      gasData.shift();
      
      smoothDraw(adcCtx, adcData, '#00ff88', 4095);
      smoothDraw(gasCtx, gasData, '#ff4444', 100);
      
      document.getElementById('adc-raw').textContent = d.adcRaw;
      document.getElementById('filtered-adc').textContent = d.filteredADC;
      document.getElementById('baseline-adc').textContent = d.baselineADC;
      document.getElementById('gas-percent').textContent = d.gasPercentage + '%';
      document.getElementById('pin-voltage').textContent = d.espVoltage.toFixed(3) + ' V';
      document.getElementById('mq2-voltage').textContent = d.mq2Vout.toFixed(3) + ' V';
      document.getElementById('wifi-rssi').textContent = d.wifiRSSI + ' dBm';
      document.getElementById('gas-percentage').textContent = d.gasPercentage + '%';
      document.getElementById('gas-percentage-bar').style.width = d.gasPercentage + '%';
      document.getElementById('uptime').textContent = d.uptime;
      document.getElementById('esp-ip').textContent = d.wifiIP;
      
      const statusEl = document.getElementById('gas-status');
      statusEl.textContent = d.gasStatus;
      statusEl.className = 'status-badge status-' + d.gasStatus.toLowerCase();
      
      document.getElementById('alert').style.display = d.isDanger ? 'block' : 'none';
      document.getElementById('calibration-msg').style.display = d.calibrating ? 'block' : 'none';
      document.getElementById('calibration-msg').textContent = d.calibrating ? 'Calibrating baseline...' : 'Baseline calibrated';
    }

    smoothDraw(adcCtx, adcData, '#00ff88', 4095);
    smoothDraw(gasCtx, gasData, '#ff4444', 100);
    
    setInterval(async () => {
      try {
        const res = await fetch('/data');
        const d = await res.json();
        updateData(d);
      } catch(e) { console.error(e); }
    }, 100);
  </script>
</body>
</html>
)rawliteral";
}

String getJsonData() {
  JSONVar json;
  json["adcRaw"] = adcRaw;
  json["filteredADC"] = filteredADC;
  json["baselineADC"] = baselineADC;
  json["espVoltage"] = espVoltage;
  json["mq2Vout"] = mq2Vout;
  json["gasStatus"] = gasStatusStr;
  json["gasPercentage"] = gasPercentage;
  json["wifiIP"] = WiFi.localIP().toString();
  json["wifiRSSI"] = WiFi.RSSI();
  json["uptime"] = getUptime();
  json["isDanger"] = isDanger;
  json["calibrating"] = !calibrationComplete;
  return JSON.stringify(json);
}

void handleRoot() {
  server.send(200, "text/html", getHtmlPage());
}

void handleData() {
  server.send(200, "application/json", getJsonData());
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(MQ2_PIN, ADC_11db);
  
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  
  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();
  Serial.println("HTTP server started");
  
  calibrationStart = millis();
}

void loop() {
  server.handleClient();
  
  if (millis() - lastSensorRead >= READ_INTERVAL) {
    lastSensorRead = millis();
    readSensorFiltered();
    applyMovingAverage();
    
    if (!calibrationComplete) {
      if (millis() - calibrationStart < CALIBRATION_TIME) {
        baselineADC = filteredADC;
      } else {
        calibrationComplete = true;
        Serial.println("Calibration complete. Baseline ADC: " + String(baselineADC));
      }
    }
    
    updateGasStatus();
  }
}