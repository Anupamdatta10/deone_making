// ESP32-C3 quad: Arduino-ESP32 core 3.x, library "WebSockets" by Markus Sattler
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <Wire.h>
#include <Preferences.h>
#include <math.h>
#include "controller_html.h"

const char* SSID = "C3-Drone";
const char* PASS = "fly12345";               // change this (min 8 chars)

const int MOTOR[4] = {1, 10, 4, 3};         // FL, FR, RR, RL
const int PIN_BAT = 0, PIN_SDA = 6, PIN_SCL = 7;
const float BAT_CAL = 1.000f;                // multimeter volts / shown volts
const uint8_t MPU = 0x68;

// Body axes: X forward, Y left, Z up.
// For this build: MPU chip down, +Y forward, +X left.
const uint8_t SENSOR_AXIS[3] = {1, 0, 2};
const float SENSOR_SIGN[3] = {1, 1, -1};

// Motor spin: M1 FL CW, M2 FR CCW, M3 RR CW, M4 RL CCW
const float MAX_THR = 255;
const float ANGLE_P = 4.0f;
volatile float kp = 0.3f, ki = 0.2f, kd = 0.005f;
const float YKP = 0.5f, YKI = 0.125f;

WebServer http(80);
WebSocketsServer ws(81);
Preferences prefs;

volatile float cThr = 0;
volatile uint32_t lastCmd = 0;
volatile bool armed = false, armReq = false, calReq = false, imuOk = false;
volatile float roll = 0, pitch = 0, vbat = 0;
const char* volatile msg = "Starting";
int pilot = -1;
float gOff[3], rollTrim = 0, pitchTrim = 0;

bool wr(uint8_t r, uint8_t v) {
  Wire.beginTransmission(MPU); Wire.write(r); Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool readImu(float a[3], float g[3]) {
  Wire.beginTransmission(MPU); Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU, (uint8_t)14) != 14) return false;
  int16_t v[7];
  for (int i = 0; i < 7; i++) { int h = Wire.read(); v[i] = (h << 8) | Wire.read(); }
  for (int i = 0; i < 3; i++) {
    a[i] = SENSOR_SIGN[i] * v[SENSOR_AXIS[i]] / 8192.0f;
    g[i] = SENSOR_SIGN[i] * v[SENSOR_AXIS[i] + 4] / 65.5f;
  }
  return true;
}

void motorsOff() { for (int i = 0; i < 4; i++) ledcWrite(MOTOR[i], 0); }

// Gyro zero; with level=true also stores the level trim. Drone must be still.
bool calibrate(bool level) {
  float a[3], g[3], sa[3] = {0}, sg[3] = {0}, mn[3], mx[3];
  for (int n = 0; n < 500; n++) {
    if (!readImu(a, g)) return false;
    for (int i = 0; i < 3; i++) {
      sa[i] += a[i]; sg[i] += g[i];
      if (!n || g[i] < mn[i]) mn[i] = g[i];
      if (!n || g[i] > mx[i]) mx[i] = g[i];
    }
    vTaskDelay(pdMS_TO_TICKS(3));
  }
  for (int i = 0; i < 3; i++) if (mx[i] - mn[i] > 8) return false;   // moved
  for (int i = 0; i < 3; i++) { gOff[i] = sg[i] / 500; sa[i] /= 500; }
  float r = atan2f(sa[1], sa[2]) * RAD_TO_DEG;
  float p = atan2f(-sa[0], hypotf(sa[1], sa[2])) * RAD_TO_DEG;
  if (level) {
    if (fabsf(r) > 10 || fabsf(p) > 10) return false;
    rollTrim = r; pitchTrim = p;
    prefs.putFloat("rt", r); prefs.putFloat("pt", p);
  }
  roll = r - rollTrim; pitch = p - pitchTrim;
  return true;
}

void disarm(const char* why) { armed = false; armReq = false; motorsOff(); msg = why; }

// 250 Hz flight loop, higher priority than networking
void flightTask(void*) {
  float iR = 0, iP = 0, iY = 0, lr = 0, lp = 0, dR = 0, dP = 0;
  int fails = 0;
  bool gyroOk = imuOk && calibrate(false);
  msg = gyroOk ? "Ready" : "IMU error or moved. Press Calibrate";
  TickType_t wake = xTaskGetTickCount();
  uint32_t prev = micros();

  for (;;) {
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(4));
    if (calReq) {
      calReq = false;
      if (!armed) {
        msg = "Calibrating, keep still";
        gyroOk = calibrate(true);
        msg = gyroOk ? "Calibrated" : "Calibration failed: keep flat and still";
        wake = xTaskGetTickCount(); prev = micros();
      }
    }
    float a[3], g[3];
    uint32_t now = micros();
    float dt = (now - prev) * 1e-6f; prev = now;
    if (!readImu(a, g)) {
      if (++fails > 5 && armed) disarm("IMU lost");
      continue;
    }
    fails = 0;
    for (int i = 0; i < 3; i++) g[i] -= gOff[i];
    float aR = atan2f(a[1], a[2]) * RAD_TO_DEG - rollTrim;
    float aP = atan2f(-a[0], hypotf(a[1], a[2])) * RAD_TO_DEG - pitchTrim;
    roll  = 0.996f * (roll  + g[0] * dt) + 0.004f * aR;
    pitch = 0.996f * (pitch + g[1] * dt) + 0.004f * aP;

    if (armReq) {
      armReq = false;
      if (!gyroOk) msg = "Calibrate first";
      else if (cThr > 20) msg = "Lower throttle to arm";
      else if (fabsf(roll) > 15 || fabsf(pitch) > 15) msg = "Not level";
      else if (vbat < 3.5f) msg = "Battery too low";
      else { armed = true; msg = "Armed"; }
    }
    if (armed && millis() - lastCmd > 500) disarm("Link lost");
    if (armed && (fabsf(roll) > 60 || fabsf(pitch) > 60)) disarm("Tilt cutoff");

    float thr = min(cThr * 0.001f * MAX_THR, MAX_THR);
    if (!armed || thr < 50) {
      iR = iP = iY = dR = dP = 0; lr = g[0]; lp = g[1];
      motorsOff(); continue;
    }
    float eR = -ANGLE_P * roll - g[0];
    float eP = -ANGLE_P * pitch - g[1];
    float eY = -g[2];
    iR = constrain(iR + ki * eR * dt, -25.0f, 25.0f);
    iP = constrain(iP + ki * eP * dt, -25.0f, 25.0f);
    iY = constrain(iY + YKI * eY * dt, -25.0f, 25.0f);
    dR += 0.3f * ((g[0] - lr) / dt - dR); lr = g[0];   // D on measurement, filtered
    dP += 0.3f * ((g[1] - lp) / dt - dP); lp = g[1];
    float r = kp * eR + iR - kd * dR;
    float p = kp * eP + iP - kd * dP;
    float y = YKP * eY + iY;
    float m[4] = { thr + r - p + y, thr - r - p - y, thr - r + p + y, thr + r + p - y };
    for (int i = 0; i < 4; i++) ledcWrite(MOTOR[i], (int)constrain(m[i], 0.0f, 255.0f));
  }
}

void onWs(uint8_t n, WStype_t type, uint8_t* data, size_t len) {
  if (type == WStype_CONNECTED) { if (pilot < 0) pilot = n; return; }
  if (type == WStype_DISCONNECTED) {
    if (n == pilot) { pilot = -1; disarm("Controller disconnected"); }
    return;
  }
  if (type != WStype_TEXT) return;
  char* s = (char*)data;
  if (s[0] == 'D') { disarm("Disarmed"); return; }   // any phone may stop
  if (n != pilot) return;
  float command[4];
  if (s[0] == 'C' && sscanf(s + 1, ",%f,%f,%f,%f",
                            &command[0], &command[1], &command[2], &command[3]) == 4) {
    cThr = constrain(command[0], 0.0f, 1000.0f);
    lastCmd = millis();
  } else if (s[0] == 'A') { lastCmd = millis(); armReq = true; }
  else if (s[0] == 'L') calReq = true;
  else if (s[0] == 'P' && !armed && !armReq && sscanf(s + 1, ",%f,%f,%f",
                                           &command[0], &command[1], &command[2]) == 3) {
    if (!isfinite(command[0]) || !isfinite(command[1]) || !isfinite(command[2])) {
      msg = "Invalid PID values";
      return;
    }
    kp = constrain(command[0], 0.0f, 1.0f);
    ki = constrain(command[1], 0.0f, 0.5f);
    kd = constrain(command[2], 0.0f, 0.02f);
    msg = "PID applied; save to keep";
  } else if (s[0] == 'S' && !armed && !armReq) {
    size_t saved = prefs.putFloat("kp8", kp) +
                   prefs.putFloat("ki8", ki) +
                   prefs.putFloat("kd8", kd);
    msg = saved == 3 * sizeof(float) ? "PID saved" : "PID save failed";
  }
}

float readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_BAT);
  return mv / 16.0f * 2.0f / 1000.0f * BAT_CAL;    // equal divider
}

int percent(float v) {   // approximate 1S LiPo resting curve
  const float V[] = {3.30, 3.60, 3.70, 3.75, 3.80, 3.87, 3.95, 4.05, 4.20};
  const float P[] = {0, 5, 12, 25, 40, 55, 70, 85, 100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 9; i++)
    if (v < V[i]) return P[i-1] + (v - V[i-1]) * (P[i] - P[i-1]) / (V[i] - V[i-1]);
  return 100;
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 4; i++) { ledcAttach(MOTOR[i], 20000, 8); ledcWrite(MOTOR[i], 0); }
  analogSetPinAttenuation(PIN_BAT, ADC_11db);
  vbat = readBattery();
  prefs.begin("drone");
  rollTrim = prefs.getFloat("rt", 0); pitchTrim = prefs.getFloat("pt", 0);
  kp = prefs.getFloat("kp8", kp);
  ki = prefs.getFloat("ki8", ki);
  kd = prefs.getFloat("kd8", kd);
  Wire.begin(PIN_SDA, PIN_SCL, 400000);
  Wire.setTimeOut(3);
  imuOk = wr(0x6B, 0x01);
  delay(100);
  imuOk = imuOk && wr(0x1A, 0x03) && wr(0x1B, 0x08) && wr(0x1C, 0x08);

  WiFi.softAP(SSID, PASS);
  WiFi.setSleep(false);
  http.on("/", []() { http.send_P(200, "text/html", PAGE); });
  http.begin();
  ws.begin();
  ws.onEvent(onWs);
  ws.enableHeartbeat(1000, 800, 2);
  xTaskCreate(flightTask, "flight", 4096, nullptr, 5, nullptr);
}

void loop() {
  static uint32_t t = 0;
  http.handleClient();
  ws.loop();
  if (millis() - t >= 100) {       // battery and telemetry at 10 Hz
    t = millis();
    vbat = 0.8f * vbat + 0.2f * readBattery();
    char out[128];
    snprintf(out, sizeof out, "%.2f|%d|%d|%.1f|%.1f|%.2f|%.2f|%.3f|%s",
             vbat, percent(vbat), armed, roll, pitch, kp, ki, kd, msg);
    ws.broadcastTXT(out);
  }
  delay(1);
}
