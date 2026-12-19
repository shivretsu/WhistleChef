#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <arduinoFFT.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESP32Servo.h>
#include "qrcode.h"  // Bundled with sketch: Richard Moore QRCode

// No home Wi-Fi credentials are stored in source code.
// Temporary access point used only during initial setup / recovery.
const char* SETUP_SSID = "WhistleChef-Setup";
const char* SETUP_PASSWORD = "REPLACE_BEFORE_USE";  // Change before sharing device.
const IPAddress SETUP_IP(192, 168, 4, 1);
DNSServer dnsServer;
bool setupMode = false;
String savedSSID;
String savedPassword;
bool pendingWiFiTest = false;
unsigned long pendingWiFiAt = 0;
unsigned long lastReconnectAttempt = 0;
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 15000;


constexpr int MIC_PIN = 34;
constexpr int SERVO_PIN = 18;
constexpr int OLED_SDA = 21;
constexpr int OLED_SCL = 22;

// DS3230 position control: matches the user's working test sketch.
constexpr int SERVO_MIN_PULSE = 500;
constexpr int SERVO_MAX_PULSE = 2500;
int servoInitialAngle = 0;
int servoFinalAngle = 180;
int servoGoalAngle = 0;
unsigned long lastServoStep = 0;
constexpr unsigned long SERVO_STEP_INTERVAL_MS = 15; // smooth bidirectional travel

// FFT: 8000 Hz, 256 samples; Nyquist = 4000 Hz.
constexpr uint16_t SAMPLES = 256;
constexpr double SAMPLE_RATE = 8000.0;
constexpr double MIN_WHISTLE_HZ = 1000.0;
constexpr double MAX_WHISTLE_HZ = 3500.0;
// Software threshold: 1% = 10000, 100% = 500 (higher = more sensitive)
int micSensitivity = 50;
double micThreshold() {
    return 10000.0 - (micSensitivity - 1) * 9500.0 / 99.0;
}
constexpr unsigned long ALLOWED_GAP_MS = 250;
constexpr int MAX_PROFILES = 10;

WebServer server(80);
Preferences prefs;
Adafruit_SSD1306 display(128, 64, &Wire, -1);
Servo servo;
bool oledOK = false;
constexpr unsigned long QR_DISPLAY_MS = 15000;
unsigned long qrShownAt = 0;
bool qrStartupVisible = false;

double realData[SAMPLES];
double imagData[SAMPLES];
ArduinoFFT<double> fft(realData, imagData, SAMPLES, SAMPLE_RATE);

struct Profile { String name; int duration; int target; };
Profile profiles[MAX_PROFILES];
int profileCount = 0;
String activeProfile;
int requiredDuration = 5;
int targetCount = 5;
unsigned long whistleCount = 0;
bool whistleActive = false;
bool alreadyCounted = false;
unsigned long whistleStart = 0;
unsigned long lastDetected = 0;
bool targetReached = false;
bool alertPending = false;
bool servoActivated = false;
int currentAngle = 0;
String statusText = "Listening";

void setServoAngle(int angle) {
    angle = constrain(angle, 0, 360);
      int pulse = map(angle, 0, 360, SERVO_MIN_PULSE, SERVO_MAX_PULSE);
        servo.writeMicroseconds(pulse);
          currentAngle = angle;
            // Avoid logging each step during smooth movement.
}

void moveServoTo(int angle) {
    servoGoalAngle = constrain(angle, 0, 360);
      Serial.printf("Servo moving from %d to %d degrees\n", currentAngle, servoGoalAngle);
}

void serviceServo() {
    if (currentAngle == servoGoalAngle) return;
      unsigned long now = millis();
        if (now - lastServoStep < SERVO_STEP_INTERVAL_MS) return;
          lastServoStep = now;
            int nextAngle = currentAngle + ((servoGoalAngle > currentAngle) ? 1 : -1);
              setServoAngle(nextAngle);
}

void resetSystem() {
    whistleCount = 0;
      whistleActive = false;
        alreadyCounted = false;
          whistleStart = 0;
            lastDetected = 0;
              targetReached = false;
                alertPending = false;
                  servoActivated = false;
                    statusText = "Listening";
                      moveServoTo(servoInitialAngle);
}

void triggerTarget() {
    Serial.println("triggerTarget() called");
      if (targetReached) {
            Serial.println("Target already triggered; reset counter to re-arm");
                return;
      }
        targetReached = true;
          alertPending = true;
            statusText = "TARGET REACHED";
              servoActivated = true;
                moveServoTo(servoFinalAngle);
                  Serial.printf("Target reached: servo moving to %d degrees (NO BUZZER)\n", servoFinalAngle);
}

void saveSettings() {
    prefs.putInt("duration", requiredDuration);
      prefs.putInt("target", targetCount);
        prefs.putInt("servoInit", servoInitialAngle);
          prefs.putInt("servoFinal", servoFinalAngle);
            prefs.putString("active", activeProfile);
}

String profileKey(int i, char field) {
    return "p" + String(i) + String(field);
}

void saveProfiles() {
    prefs.putInt("pcount", profileCount);
      for (int i = 0; i < profileCount; ++i) {
            prefs.putString(profileKey(i, 'n').c_str(), profiles[i].name);
                prefs.putInt(profileKey(i, 'd').c_str(), profiles[i].duration);
                    prefs.putInt(profileKey(i, 't').c_str(), profiles[i].target);
      }
}

void loadSavedData() {
    prefs.begin("whistle", false);
      requiredDuration = constrain(prefs.getInt("duration", 5), 1, 15);
        targetCount = constrain(prefs.getInt("target", 5), 1, 50);
          activeProfile = prefs.getString("active", "");
            micSensitivity = constrain(prefs.getInt("micSens", 50), 1, 100);
              servoInitialAngle = constrain(prefs.getInt("servoInit", 0), 0, 360);
                servoFinalAngle = constrain(prefs.getInt("servoFinal", 180), 0, 360);
                  profileCount = constrain(prefs.getInt("pcount", 0), 0, MAX_PROFILES);
                    for (int i = 0; i < profileCount; ++i) {
                          profiles[i].name = prefs.getString(profileKey(i, 'n').c_str(), "");
                              profiles[i].duration = constrain(prefs.getInt(profileKey(i, 'd').c_str(), 5), 1, 15);
                                  profiles[i].target = constrain(prefs.getInt(profileKey(i, 't').c_str(), 5), 1, 50);
                    }
}

String cleanName(String name) {
    name.trim();
      String out;
        for (size_t i = 0; i < name.length() && out.length() < 20; ++i) {
              char c = name[i];
                  if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_') out += c;
        }
          out.trim();
            return out;
}

int findProfile(const String& name) {
    for (int i = 0; i < profileCount; ++i)
        if (profiles[i].name == name) return i;
          return -1;
}

// The iPhone camera recognizes this as a Wi-Fi joining QR code.
// Joining the AP does not automatically guarantee the setup webpage opens;
// iOS captive-portal detection usually opens it, otherwise browse 192.168.4.1.
void showSetupQR() {
    if (!oledOK) return;
      String wifiQR = String("WIFI:T:WPA;S:") + SETUP_SSID + ";P:" + SETUP_PASSWORD + ";;";
        QRCode qr;
          uint8_t qrData[qrcode_getBufferSize(3)];
            if (qrcode_initText(&qr, qrData, 3, ECC_LOW, wifiQR.c_str()) != 0) return;
              display.clearDisplay();
                const int scale = 2;
                  const int x0 = (128 - qr.size * scale) / 2;
                    const int y0 = (64 - qr.size * scale) / 2;
                      for (int y = 0; y < qr.size; ++y)
                          for (int x = 0; x < qr.size; ++x)
                                if (qrcode_getModule(&qr, x, y))
                                        display.fillRect(x0 + x * scale, y0 + y * scale, scale, scale, SSD1306_WHITE);
                                          display.display();
                                            qrStartupVisible = true;
                                              qrShownAt = millis();
                                                Serial.println("First-time setup: scan OLED Wi-Fi QR; open http://192.168.4.1");
}

const char setupPage[] PROGMEM = R"SETUPHTML(
<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>WhistleChef Wi-Fi Setup</title>
<style>*{box-sizing:border-box}body{background:#0c1015;color:#eaf1f6;font:16px system-ui,-apple-system,Arial;margin:0;padding:22px}main{max-width:420px;margin:35px auto;background:#1b242c;border:1px solid #34414c;border-radius:22px;padding:24px}h1{font-size:24px}p{color:#aab8c4;line-height:1.5}label{display:block;margin:20px 0 7px}input,select{width:100%;padding:14px;font-size:16px;border-radius:10px;background:#0e171e;color:white;border:1px solid #50606d}button{width:100%;margin-top:22px;border:0;border-radius:12px;background:#75e6ee;color:#102028;font-size:16px;font-weight:bold;padding:15px}.hint{font-size:13px}</style></head><body><main>
<h1>Connect WhistleChef</h1><p>Select your home Wi-Fi and enter its password. Your ESP32 will remember it for future use.</p>
<form method="POST" action="/configure"><label for="ssid">Wi-Fi network</label><select id="ssid" name="ssid"><option value="">Scanning...</option></select>
<label for="custom">Or enter network name manually</label><input id="custom" name="custom" placeholder="Optional hidden network name" autocomplete="off">
<label for="password">Wi-Fi password</label><input id="password" name="password" type="password" autocomplete="off" placeholder="Wi-Fi password">
<button type="submit">Save and connect</button></form><p class="hint">Use a 2.4 GHz Wi-Fi network. After connecting, rejoin your home Wi-Fi on your phone.</p>
</main><script>fetch('/networks').then(r=>r.json()).then(a=>{const s=document.getElementById('ssid');s.innerHTML='<option value="">Select a network</option>';a.forEach(n=>{let o=document.createElement('option');o.value=n;o.textContent=n;s.appendChild(o)})}).catch(()=>{document.getElementById('ssid').innerHTML='<option value="">Enter name manually</option>'});</script></body></html>
)SETUPHTML";

void beginSetupMode() {
    setupMode = true;
      WiFi.disconnect();
        WiFi.mode(WIFI_AP_STA);  // AP serves setup page; STA scans available home networks.
          WiFi.softAPConfig(SETUP_IP, SETUP_IP, IPAddress(255, 255, 255, 0));
            WiFi.softAP(SETUP_SSID, SETUP_PASSWORD);
              dnsServer.start(53, "*", SETUP_IP); // Captive-portal DNS.
                Serial.print("Setup AP: "); Serial.println(SETUP_SSID);
                  Serial.println("Setup page: http://192.168.4.1");
                    showSetupQR();
}

void connectSavedWiFi() {
    WiFi.mode(WIFI_STA);
      WiFi.setHostname("whistlechef");
        WiFi.begin(savedSSID.c_str(), savedPassword.c_str());
          Serial.print("Connecting to saved Wi-Fi: "); Serial.println(savedSSID);
            unsigned long start = millis();
              while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) {
                    serviceServo();
                        delay(100);
              }
                if (WiFi.status() == WL_CONNECTED) {
                      setupMode = false;
                          Serial.print("Dashboard: http://"); Serial.println(WiFi.localIP());
                              showStartupQR();
                } else {
                      Serial.println("Saved Wi-Fi unavailable. Entering setup mode.");
                          beginSetupMode();
                }
}

void handleSetupSave() {
    String ssid = server.arg("custom"); ssid.trim();
      if (ssid.isEmpty()) { ssid = server.arg("ssid"); ssid.trim(); }
        String password = server.arg("password");
          if (ssid.isEmpty() || ssid.length() > 32 || password.length() > 63) {
                server.send(400, "text/plain; charset=utf-8", "Invalid network name or password");
                    return;
          }
            // Test before persisting: incorrect passwords should not overwrite good settings.
              server.send(200, "text/html; charset=utf-8", "<!doctype html><meta name='viewport' content='width=device-width,initial-scale=1'><body style='font:18px system-ui;background:#101820;color:white;padding:30px'><h2>Connecting...</h2><p>The ESP32 is testing your Wi-Fi. Wait about 15 seconds, then reconnect your phone to your home Wi-Fi.</p><p>If it fails, reconnect to WhistleChef-Setup and open 192.168.4.1.</p></body>");
                savedSSID = ssid;
                  savedPassword = password;
                    // Delayed test occurs in loop so HTTP response is sent first.
                      pendingWiFiTest = true;
                        pendingWiFiAt = millis();
}

// Show a scannable QR code for the ESP32 local dashboard address.
// QRCode library: Richard Moore (ricmoo), qrcode.h.
void showStartupQR() {
    if (!oledOK) return;
      String url = "http://" + WiFi.localIP().toString();
        QRCode qr;
          uint8_t qrData[qrcode_getBufferSize(3)];
            qrcode_initText(&qr, qrData, 3, ECC_LOW, url.c_str());

              display.clearDisplay();
                // Version 3 QR: 29x29 modules. At 2 pixels/module = 58x58.
                  // White quiet zone around code; center in 128x64 OLED.
                    const int scale = 2;
                      const int x0 = (128 - qr.size * scale) / 2;
                        const int y0 = (64 - qr.size * scale) / 2;
                          for (int y = 0; y < qr.size; ++y) {
                                for (int x = 0; x < qr.size; ++x) {
                                        if (qrcode_getModule(&qr, x, y)) {
                                                  display.fillRect(x0 + x * scale, y0 + y * scale,
                                                                           scale, scale, SSD1306_WHITE);
                                        }
                                }
                          }
                            display.display();
                              qrShownAt = millis();
                                qrStartupVisible = true;
                                  Serial.print("Scan QR to open: ");
                                    Serial.println(url);
}

void updateOLED() {
    if (!oledOK) return;
      display.clearDisplay();
        display.setTextColor(SSD1306_WHITE);
          display.setTextSize(1);
            display.setCursor(0, 0);
              display.print("WHISTLE TRACKER");
                display.drawLine(0, 11, 127, 11, SSD1306_WHITE);
                  display.setTextSize(2);
                    display.setCursor(0, 17);
                      display.print(whistleCount);
                        display.print("/");
                          display.print(targetCount);
                            display.setTextSize(1);
                              display.setCursor(0, 40);
                                display.print("Duration: ");
                                  display.print(requiredDuration);
                                    display.print("s");
                                      display.setCursor(0, 53);
                                        if (targetReached) display.print("TARGET REACHED!");
                                          else if (whistleActive) {
                                                display.print("Whistling: ");
                                                    display.print((millis() - whistleStart) / 1000);
                                                        display.print("s");
                                          } else display.print("Listening...");
                                            display.display();
}

bool detectAudioWhistle() {
    const unsigned long periodUs = (unsigned long)(1000000.0 / SAMPLE_RATE);
      unsigned long nextSample = micros();
        double mean = 0;
          for (uint16_t i = 0; i < SAMPLES; ++i) {
                while ((int32_t)(micros() - nextSample) < 0) { /* wait for ADC sample */ }
                    realData[i] = analogRead(MIC_PIN);
                        imagData[i] = 0;
                            mean += realData[i];
                                nextSample += periodUs;
          }
            mean /= SAMPLES;
              for (uint16_t i = 0; i < SAMPLES; ++i) realData[i] -= mean;
                fft.windowing(FFTWindow::Hamming, FFTDirection::Forward);
                  fft.compute(FFTDirection::Forward);
                    fft.complexToMagnitude();
                      double peak = 0;
                        int peakIndex = 0;
                          for (int i = 2; i < SAMPLES / 2; ++i) {
                                if (realData[i] > peak) { peak = realData[i]; peakIndex = i; }
                          }
                            double hz = peakIndex * SAMPLE_RATE / SAMPLES;
                              return hz >= MIN_WHISTLE_HZ && hz <= MAX_WHISTLE_HZ && peak >= micThreshold();
}

void processWhistle() {
    bool detected = detectAudioWhistle();
      unsigned long now = millis();
        if (detected) {
              lastDetected = now;
                  if (!whistleActive) {
                          whistleActive = true;
                                alreadyCounted = false;
                                      whistleStart = now;
                                            if (!targetReached) statusText = "Whistling";
                  }
        }
          if (!whistleActive) return;
            if (now - lastDetected > ALLOWED_GAP_MS) {
                  whistleActive = false;
                      alreadyCounted = false;
                          if (!targetReached) statusText = "Listening";
                              return;
            }
              if (!alreadyCounted && now - whistleStart >= (unsigned long)requiredDuration * 1000UL) {
                    alreadyCounted = true;
                        ++whistleCount;
                            Serial.printf("Whistle count: %lu | Target: %d | Previously triggered: %s\n",
                                              whistleCount, targetCount, targetReached ? "yes" : "no");
                                                  if (whistleCount >= (unsigned long)targetCount) triggerTarget();
                                                      else statusText = "Counted";
              }
}

const char webpage[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="en"><head><meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>WhistleChef</title><style>
*{box-sizing:border-box}body{margin:0;background:#0c1015;color:#eaf1f6;font-family:system-ui,-apple-system,Arial,sans-serif}main{max-width:480px;margin:auto;padding:18px 16px 42px}
header{display:grid;grid-template-columns:44px 1fr 44px;align-items:center;margin:5px 0 18px}header h1{text-align:center;font-size:23px;margin:0;letter-spacing:-.6px}header .iconbtn{grid-column:3;grid-row:1}header h1{grid-column:2;grid-row:1}.iconbtn{width:44px;height:44px;border:1px solid #34414c;border-radius:14px;background:#1a232c;color:#fff;font-size:23px;cursor:pointer}
.card{background:linear-gradient(145deg,#1b242c,#131a21);border:1px solid #2c3943;border-radius:22px;padding:21px;margin:0 0 15px;box-shadow:0 12px 30px #0003}
.count{font-size:92px;font-weight:750;color:#75e6ee;text-align:center;line-height:1.05;font-variant-numeric:tabular-nums}.center{text-align:center}.muted{color:#94a3af;font-size:13px}.status{font-size:14px;margin:8px 0}.track{height:9px;background:#303c45;border-radius:12px;overflow:hidden;margin:19px 0 9px}.fill{height:100%;width:0;background:linear-gradient(90deg,#40bccd,#a0f2ed);transition:width .25s}
.controls{display:grid;grid-template-columns:1fr 1fr;gap:10px;text-align:center}.control-title{font-size:13px;color:#b8c5cf;margin:0 0 8px}.readout{font-size:19px;color:#8ef0eb;font-weight:700;margin:9px 0 0}.knob{--rotation:-135deg;touch-action:none;user-select:none;-webkit-user-select:none;position:relative;display:block;width:min(37vw,144px);height:min(37vw,144px);margin:0 auto;border-radius:50%;border:2px solid #35414c;background:conic-gradient(from 225deg,#65e5e6 0deg,var(--arc,0deg),#2b3640 var(--arc,0deg) 270deg,transparent 270deg 360deg);box-shadow:0 4px 14px #0008;cursor:grab}.knob:active{cursor:grabbing}.knob::before{content:'';position:absolute;inset:10px;border-radius:50%;background:radial-gradient(circle at 35% 28%,#505a64,#222a32 56%,#10151b 85%);border:3px solid #64717a;box-shadow:inset 0 2px 4px #ffffff2b,0 4px 8px #000a}.knob::after{content:'';position:absolute;left:50%;top:50%;width:5px;height:30%;border-radius:6px;background:#f5f8fa;transform-origin:50% 100%;transform:translate(-50%,-100%) rotate(var(--rotation));box-shadow:0 0 5px #0008}.knob:focus-visible{outline:3px solid #8ef0eb;outline-offset:4px}.knob{overscroll-behavior:contain}
button{border:0;border-radius:12px;padding:13px 14px;font-weight:700;background:#79e5e9;color:#09171c;cursor:pointer}button.secondary{background:#293640;color:#eaf1f6}button.danger{background:#80383c;color:#fff}.full{width:100%}.actions{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:17px}
.dual-calibration{text-align:center;padding:8px 0 12px}
.dual-knob{position:relative;width:min(75vw,290px);height:min(75vw,290px);margin:18px auto;touch-action:none;user-select:none;-webkit-user-select:none;border-radius:50%;background:radial-gradient(circle at 30% 25%,#47515a,#151c23 75%);box-shadow:0 0 0 5px #36424c,0 10px 25px #0009}
.dual-ring{position:absolute;border-radius:50%;inset:0;pointer-events:none}
.dual-ring.outer{background:conic-gradient(from 225deg,#ffb167 0deg,var(--outer-arc,0deg),#2a3540 var(--outer-arc,0deg) 270deg,transparent 270deg 360deg);-webkit-mask:radial-gradient(farthest-side,transparent calc(100% - 17px),#000 calc(100% - 16px));mask:radial-gradient(farthest-side,transparent calc(100% - 17px),#000 calc(100% - 16px))}
.dual-ring.inner{inset:35px;background:conic-gradient(from 225deg,#80e8e7 0deg,var(--inner-arc,0deg),#28343c var(--inner-arc,0deg) 270deg,transparent 270deg 360deg);-webkit-mask:radial-gradient(farthest-side,transparent calc(100% - 17px),#000 calc(100% - 16px));mask:radial-gradient(farthest-side,transparent calc(100% - 17px),#000 calc(100% - 16px))}
.dual-center{position:absolute;inset:83px;border-radius:50%;border:3px solid #8b969d;background:radial-gradient(circle at 30% 20%,#68747e,#202a32 70%,#10171d);display:flex;align-items:center;justify-content:center;font-weight:800;font-size:13px;color:#eaf1f6}
.dual-knob:focus-visible{outline:3px solid #80e8e7;outline-offset:8px}
.dual-indicator{position:absolute;left:50%;top:50%;height:40%;width:6px;border-radius:8px;transform-origin:50% 100%;transform:translate(-50%,-100%) rotate(var(--indicator-angle,-135deg));background:linear-gradient(#f0f5f8,#65727a);box-shadow:0 1px 5px #000}
.dual-values{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-top:12px}
.dual-value{border:1px solid #394650;border-radius:13px;padding:13px 8px;background:#10191f;font-weight:750;font-size:21px}
.dual-value small{display:block;font-size:12px;font-weight:600;margin-bottom:6px}
.dual-value.outer-selected{border-color:#ffb167}.dual-value.inner-selected{border-color:#80e8e7}
.dual-value.outer-selected small{color:#ffb167}.dual-value.inner-selected small{color:#80e8e7}
.dual-help{font-size:12px;color:#a2b1bc;line-height:1.6}
.drawer{display:none}.drawer.open{display:block}.section-title{font-size:17px;margin:0 0 18px}.subhead{font-size:15px;margin:22px 0 12px;border-top:1px solid #34414c;padding-top:18px}.mini{display:grid;grid-template-columns:1fr 1fr;gap:12px;text-align:center}.mini .knob{width:min(35vw,126px);height:min(35vw,126px)}.hint{color:#9eacb7;font-size:12px;line-height:1.5}.profile{background:#222e37;border:1px solid #35414c;border-radius:12px;padding:12px;margin-top:9px}.profile button{margin:8px 7px 0 0;padding:9px 13px}.name{width:100%;background:#0d151b;border:1px solid #40515d;border-radius:11px;padding:12px;color:#fff;font-size:15px}.pill{display:inline-block;border:1px solid #34434d;border-radius:999px;padding:5px 10px;color:#adbdc7;font-size:12px}
</style></head><body><main>
<header><h1>WhistleChef</h1><button class="iconbtn" id="settingsToggle" onclick="toggleSettings()" aria-label="Show settings" aria-expanded="false"><svg viewBox="0 0 24 24" width="23" height="23" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .34 1.87l.06.06-2.87 2.87-.06-.06A1.7 1.7 0 0 0 15 19.4a1.7 1.7 0 0 0-1.2 1.6v.1H10.2V21A1.7 1.7 0 0 0 9 19.4a1.7 1.7 0 0 0-1.87.34l-.06.06-2.87-2.87.06-.06A1.7 1.7 0 0 0 4.6 15 1.7 1.7 0 0 0 3 13.8H2.9v-3.6H3A1.7 1.7 0 0 0 4.6 9a1.7 1.7 0 0 0-.34-1.87L4.2 7.07 7.07 4.2l.06.06A1.7 1.7 0 0 0 9 4.6 1.7 1.7 0 0 0 10.2 3h3.6A1.7 1.7 0 0 0 15 4.6a1.7 1.7 0 0 0 1.87-.34l.06-.06 2.87 2.87-.06.06A1.7 1.7 0 0 0 19.4 9a1.7 1.7 0 0 0 1.6 1.2h.1v3.6H21a1.7 1.7 0 0 0-1.6 1.2Z"/></svg></button></header>
<section class="card"><div class="count" id="count">0</div><div class="center status" id="status">Listening</div><div class="track"><div class="fill" id="progress"></div></div><div class="center muted" id="progressText">0 / 5</div><p class="center"><span class="pill" id="profileLabel">No profile</span></p>
<div class="actions"><button onclick="resetCounter()">Reset</button><button class="secondary" onclick="toggleSettings()">Settings</button></div></section>
<section class="card"><h2 class="section-title">Whistle controls</h2><div class="controls"><div><div class="control-title">Duration</div><div class="knob" id="durationKnob" role="slider" tabindex="0" aria-label="Whistle duration"></div><div class="readout" id="durationValue">5s</div></div><div><div class="control-title">Target count</div><div class="knob" id="targetKnob" role="slider" tabindex="0" aria-label="Target count"></div><div class="readout" id="targetValue">5</div></div></div></section>
<div id="drawer" class="drawer"><section class="card"><h2 class="section-title">Advanced settings</h2>
<div class="calibration"><div class="control-title">Mic sensitivity</div><div class="knob" id="sensitivityKnob" role="slider" tabindex="0" aria-label="Microphone sensitivity"></div><div class="readout" id="sensValue">50%</div></div>
<h3 class="subhead">Stove knob calibration</h3>
<p class="dual-help center">Outer orange ring: initial position. Inner turquoise ring: final position.<br>Touch either ring and swipe up or down to adjust.</p>
<div class="dual-calibration">
<div id="dualKnob" class="dual-knob" tabindex="0" role="group" aria-label="Initial and final servo position controls">
<div class="dual-ring outer"></div><div class="dual-ring inner"></div><div class="dual-center">STOVE</div></div>
<div class="dual-values">
<div id="initialValue" class="dual-value outer-selected" role="button" tabindex="0" aria-label="Select initial position"><small>OUTER py arduino_autotyper.py WhistleChef.ino --cps 15 --mistakes 35 INITIAL</small><span id="initialSaved">0°</span></div>
<div id="finalValue" class="dual-value" role="button" tabindex="0" aria-label="Select final position"><small>INNER · FINAL</small><span id="finalSaved">180°</span></div>
</div>
<p class="dual-help">The servo follows your adjustment live. Positions are saved when you release the knob.</p>
</div>
<h3 class="subhead">Profiles</h3><input class="name" id="profileName" maxlength="20" placeholder="Profile name"><button class="full" style="margin-top:10px" onclick="saveProfile()">Save profile</button><div id="profiles"></div><h3 class="subhead">Wi-Fi</h3><button class="secondary full" onclick="forgetWifi()">Change Wi-Fi network</button></section></div>
</main><script>
const state={duration:5,target:5,sensitivity:50,servoInitial:0,servoFinal:180};let editing=new Set(),alertShown=false;
async function request(path){const r=await fetch(path,{cache:'no-store'});if(!r.ok)throw Error(await r.text());return r.json()}
function toggleSettings(){const d=document.getElementById('drawer');d.classList.toggle('open');document.getElementById('settingsToggle').setAttribute('aria-expanded',d.classList.contains('open'))}
const configs={duration:{min:1,max:15,unit:'s',label:'durationValue',id:'durationKnob'},target:{min:1,max:50,unit:'',label:'targetValue',id:'targetKnob'},sensitivity:{min:1,max:100,unit:'%',label:'sensValue',id:'sensitivityKnob'}};
function paint(key,value){const c=configs[key],el=document.getElementById(c.id);value=Math.min(c.max,Math.max(c.min,Math.round(value)));state[key]=value;const f=(value-c.min)/(c.max-c.min);el.style.setProperty('--rotation',(-135+270*f)+'deg');el.style.setProperty('--arc',(270*f)+'deg');el.setAttribute('aria-valuemin',c.min);el.setAttribute('aria-valuemax',c.max);el.setAttribute('aria-valuenow',value);document.getElementById(c.label).textContent=value+c.unit}
async function commit(key){try{if(key==='duration'||key==='target')await request('/set?'+key+'='+state[key]);else if(key==='sensitivity')await request('/sensitivity?value='+state[key]);}catch(e){alert('Could not save setting: '+e.message)}finally{editing.delete(key)}}
for(const key of Object.keys(configs)){const c=configs[key],el=document.getElementById(c.id);let active=false,startY=0,startValue=0,changed=false;
// Vertical swipe: 220 screen pixels cover the complete setting range.
// Drag upward to increase and downward to decrease; no angular finger motion required.
function setFromPointer(e){
    const deltaY=startY-e.clientY;
      const steps=(c.max-c.min)*deltaY/220;
        const v=Math.min(c.max,Math.max(c.min,Math.round(startValue+steps)));
          if(v!==state[key]){
                changed=true;paint(key,v);

          }
}
el.addEventListener('pointerdown',e=>{
    if(active)return;
      active=true;changed=false;startY=e.clientY;startValue=state[key];
        editing.add(key);el.setPointerCapture(e.pointerId);
});
el.addEventListener('pointermove',e=>{if(active)setFromPointer(e)});
async function finish(e){
    if(!active)return;
      if(e&&e.type==='pointerup')setFromPointer(e);
        active=false;
          if(!changed){editing.delete(key);return;}
            await commit(key);
}
el.addEventListener('pointerup',finish);el.addEventListener('pointercancel',finish);
el.addEventListener('keydown',e=>{if(!['ArrowLeft','ArrowDown','ArrowRight','ArrowUp','Home','End'].includes(e.key))return;e.preventDefault();editing.add(key);let v=state[key];if(e.key==='Home')v=c.min;else if(e.key==='End')v=c.max;else v+=['ArrowRight','ArrowUp'].includes(e.key)?1:-1;paint(key,v);clearTimeout(el.keyTimer);el.keyTimer=setTimeout(()=>commit(key),300)});paint(key,state[key]);}
async function update(){try{const s=await request('/state');document.getElementById('count').textContent=s.count;document.getElementById('status').textContent=s.status;document.getElementById('profileLabel').textContent=s.profile||'No profile';document.getElementById('progress').style.width=Math.min(100,100*s.count/Math.max(1,s.target))+'%';document.getElementById('progressText').textContent=s.count+' / '+s.target;for(const key of Object.keys(configs))if(!editing.has(key)&&Number.isFinite(s[key]))paint(key,s[key]);if(!dualDragging&&!dualSaving){state.servoInitial=s.servoInitial;state.servoFinal=s.servoFinal;drawDual();}if(s.alert)alert('Target reached! Servo activated.')}catch(e){console.log(e)}}
// Dual concentric rings: choose by radial distance, adjust vertically.
const dualKnob=document.getElementById('dualKnob');
let selectedRing='initial',dualDragging=false,dualSaving=false;
let dragStartY=0,dragStartAngle=0,lastPreview=0,previewPending=null,previewInFlight=false;
function drawDual(){
    const initial=state.servoInitial,final=state.servoFinal;
      dualKnob.style.setProperty('--outer-arc',(initial/360*270)+'deg');
        dualKnob.style.setProperty('--inner-arc',(final/360*270)+'deg');
          document.getElementById('initialSaved').textContent=initial+'°';
            document.getElementById('finalSaved').textContent=final+'°';
              document.getElementById('initialValue').classList.toggle('outer-selected',selectedRing==='initial');
                document.getElementById('finalValue').classList.toggle('inner-selected',selectedRing==='final');
}
function chooseRing(which){selectedRing=which;drawDual()}
document.getElementById('initialValue').addEventListener('click',()=>chooseRing('initial'));
document.getElementById('finalValue').addEventListener('click',()=>chooseRing('final'));
function queuePreview(angle){
    previewPending=angle;
      if(previewInFlight || Date.now()-lastPreview<90)return;
        flushPreview();
}
async function flushPreview(){
    if(previewInFlight||previewPending===null)return;
      const angle=previewPending;previewPending=null;
        previewInFlight=true;lastPreview=Date.now();
          try{await request('/servoPreview?angle='+angle)}catch(e){console.log('Preview failed',e)}
            finally{previewInFlight=false;if(previewPending!==null)setTimeout(flushPreview,90)}
}
dualKnob.addEventListener('pointerdown',e=>{
    if(dualDragging)return;
      const rect=dualKnob.getBoundingClientRect();
        const dx=e.clientX-(rect.left+rect.width/2),dy=e.clientY-(rect.top+rect.height/2);
          const r=Math.hypot(dx,dy)/(rect.width/2);
            // Outer edge selects initial; center/inner annulus selects final.
              selectedRing=r>=0.70?'initial':'final';
                dualDragging=true;dragStartY=e.clientY;
                  dragStartAngle=state[selectedRing==='initial'?'servoInitial':'servoFinal'];
                    dualKnob.setPointerCapture(e.pointerId);drawDual();
});
dualKnob.addEventListener('pointermove',e=>{
    if(!dualDragging)return;
      const key=selectedRing==='initial'?'servoInitial':'servoFinal';
        const angle=Math.max(0,Math.min(360,Math.round(dragStartAngle+(dragStartY-e.clientY)*360/240)));
          if(state[key]!==angle){state[key]=angle;drawDual();queuePreview(angle)}
});
async function finishDual(e){
    if(!dualDragging)return;
      dualDragging=false;dualSaving=true;
        const angle=state[selectedRing==='initial'?'servoInitial':'servoFinal'];
          // Complete the final preview before persisting both angles.
            previewPending=angle;
              try{
                    while(previewInFlight)await new Promise(resolve=>setTimeout(resolve,30));
                        await flushPreview();
                            await request('/servoSettings?initial='+state.servoInitial+'&final='+state.servoFinal);
              }catch(e){alert('Could not save servo calibration: '+e.message)}
                finally{dualSaving=false;drawDual()}
}
dualKnob.addEventListener('pointerup',finishDual);
dualKnob.addEventListener('pointercancel',finishDual);
dualKnob.addEventListener('keydown',async e=>{
    if(!['ArrowUp','ArrowDown','ArrowLeft','ArrowRight'].includes(e.key))return;
      e.preventDefault();
        const key=selectedRing==='initial'?'servoInitial':'servoFinal';
          state[key]=Math.max(0,Math.min(360,state[key]+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1)));
            drawDual();queuePreview(state[key]);
              clearTimeout(dualKnob.keyTimer);
                dualKnob.keyTimer=setTimeout(()=>request('/servoSettings?initial='+state.servoInitial+'&final='+state.servoFinal).catch(console.log),400);
});
drawDual();
async function forgetWifi(){if(!confirm('Forget saved Wi-Fi and restart setup mode?'))return;await fetch('/forget-wifi',{method:'POST'});alert('ESP32 is restarting. Scan the OLED QR code to configure Wi-Fi.');}
async function resetCounter(){await request('/reset');update()}
async function testServo(position){try{await request('/testServo?position='+position)}catch(e){alert('Servo test failed')}}
async function loadProfiles(){try{const data=await request('/profiles'),root=document.getElementById('profiles');root.replaceChildren();data.forEach(p=>{const div=document.createElement('div');div.className='profile';const label=document.createElement('div');label.textContent=p.name+' - '+p.duration+'s / '+p.target;div.appendChild(label);const load=document.createElement('button');load.textContent='Load';load.onclick=async()=>{await request('/load?name='+encodeURIComponent(p.name));update()};const del=document.createElement('button');del.textContent='Delete';del.className='danger';del.onclick=async()=>{if(confirm('Delete '+p.name+'?')){await request('/delete?name='+encodeURIComponent(p.name));loadProfiles();update()}};div.append(load,del);root.appendChild(div)})}catch(e){console.log(e)}}
async function saveProfile(){const name=document.getElementById('profileName').value.trim();if(!name)return alert('Enter profile name');try{await request('/save?name='+encodeURIComponent(name)+'&duration='+state.duration+'&target='+state.target);await loadProfiles();update()}catch(e){alert('Could not save profile')}}
setInterval(update,700);update();loadProfiles();
</script></body></html>
)HTML";

void sendOK() { server.send(200, "application/json", "{\"ok\":true}"); }

void handleState() {
    String json = "{\"count\":" + String(whistleCount) +
        ",\"duration\":" + String(requiredDuration) +
            ",\"target\":" + String(targetCount) +
                ",\"sensitivity\":" + String(micSensitivity) +
                    ",\"servoInitial\":" + String(servoInitialAngle) +
                        ",\"servoFinal\":" + String(servoFinalAngle) +
                            ",\"servoCurrent\":" + String(currentAngle) +
                                ",\"status\":\"" + statusText +
                                    "\",\"profile\":\"" + activeProfile +
                                        "\",\"alert\":" + (alertPending ? "true" : "false") + "}";
                                          alertPending = false;
                                            server.send(200, "application/json", json);
}

void handleSensitivity() {
    if (!server.hasArg("value")) {
          server.send(400, "text/plain", "Missing sensitivity value");
              return;
    }
      micSensitivity = constrain(server.arg("value").toInt(), 1, 100);
        prefs.putInt("micSens", micSensitivity);
          Serial.printf("Mic sensitivity: %d%% | FFT threshold: %.0f\n",
                          micSensitivity, micThreshold());
                            sendOK();
}

void handleServoSettings() {
    if (!server.hasArg("initial") || !server.hasArg("final")) {
          server.send(400, "text/plain", "Both servo positions required");
              return;
    }
      servoInitialAngle = constrain(server.arg("initial").toInt(), 0, 360);
        servoFinalAngle = constrain(server.arg("final").toInt(), 0, 360);
          saveSettings();
            Serial.printf("Servo initial=%d final=%d\n", servoInitialAngle, servoFinalAngle);
              sendOK();
}

void handleServoPreview() {
    if (!server.hasArg("angle")) {
          server.send(400, "text/plain", "Missing angle");
              return;
    }
      int angle = constrain(server.arg("angle").toInt(), 0, 360);
        moveServoTo(angle);  // Do not save settings while dragging.
          sendOK();
}

void handleTestServo() {
    String position = server.arg("position");
      if (position == "initial") moveServoTo(servoInitialAngle);
        else if (position == "final") moveServoTo(servoFinalAngle);
          else { server.send(400, "text/plain", "Use initial or final"); return; }
            sendOK();
}

void handleSet() {
    if (server.hasArg("duration")) requiredDuration = constrain(server.arg("duration").toInt(), 1, 15);
      if (server.hasArg("target")) targetCount = constrain(server.arg("target").toInt(), 1, 50);
        activeProfile = "";
          saveSettings();
            // If the new target is already met, activate it exactly once.
              if (!targetReached && whistleCount >= (unsigned long)targetCount) triggerTarget();
                sendOK();
}

void handleSaveProfile() {
    String name = cleanName(server.arg("name"));
      if (name.isEmpty()) { server.send(400, "text/plain", "Invalid name"); return; }
        int i = findProfile(name);
          if (i < 0) {
                if (profileCount >= MAX_PROFILES) { server.send(400, "text/plain", "Profile limit"); return; }
                    i = profileCount++;
          }
            profiles[i] = {name, constrain(server.arg("duration").toInt(), 1, 15), constrain(server.arg("target").toInt(), 1, 50)};
              requiredDuration = profiles[i].duration;
                targetCount = profiles[i].target;
                  activeProfile = name;
                    saveProfiles();
                      saveSettings();
                        if (!targetReached && whistleCount >= (unsigned long)targetCount) triggerTarget();
                          sendOK();
}

void handleLoadProfile() {
    int i = findProfile(server.arg("name"));
      if (i < 0) { server.send(404, "text/plain", "Not found"); return; }
        requiredDuration = profiles[i].duration;
          targetCount = profiles[i].target;
            activeProfile = profiles[i].name;
              resetSystem();
                saveSettings();
                  sendOK();
}

void handleDeleteProfile() {
    String name = server.arg("name");
      int i = findProfile(name);
        if (i < 0) { server.send(404, "text/plain", "Not found"); return; }
          for (int j = i; j < profileCount - 1; ++j) profiles[j] = profiles[j + 1];
            --profileCount;
              if (activeProfile == name) activeProfile = "";
                saveProfiles();
                  saveSettings();
                    sendOK();
}

void handleProfiles() {
    String json = "[";
      for (int i = 0; i < profileCount; ++i) {
            if (i) json += ",";
                json += "{\"name\":\"" + profiles[i].name + "\",\"duration\":" +
                      String(profiles[i].duration) + ",\"target\":" + String(profiles[i].target) + "}";
      }
        json += "]";
          server.send(200, "application/json", json);
}

void setup() {
    Serial.begin(115200);
      analogReadResolution(12);
        analogSetPinAttenuation(MIC_PIN, ADC_11db);
          Wire.begin(OLED_SDA, OLED_SCL);
            oledOK = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
              loadSavedData();
                servo.setPeriodHertz(50);
                  servo.attach(SERVO_PIN, SERVO_MIN_PULSE, SERVO_MAX_PULSE);
                    setServoAngle(servoInitialAngle);
                      servoGoalAngle = servoInitialAngle;
                        updateOLED();

                          savedSSID = prefs.getString("wifiSSID", "");
                            savedPassword = prefs.getString("wifiPass", "");
                              if (savedSSID.isEmpty()) beginSetupMode();
                                else connectSavedWiFi();

                                  server.on("/", HTTP_GET, []() {
                                        if (setupMode) server.send_P(200, "text/html; charset=utf-8", setupPage);
                                            else server.send_P(200, "text/html; charset=utf-8", webpage);
                                  });
                                    server.on("/networks", HTTP_GET, []() {
                                          if (!setupMode) { server.send(403, "text/plain", "Not in setup mode"); return; }
                                              int n = WiFi.scanNetworks(false, true);
                                                  String json = "[";
                                                      for (int i = 0; i < n; ++i) {
                                                              String ssid = WiFi.SSID(i);
                                                                    ssid.replace("\\", "\\\\"); ssid.replace("\"", "\\\"");
                                                                          if (i) json += ",";
                                                                                json += "\"" + ssid + "\"";
                                                      }
                                                          json += "]";
                                                              WiFi.scanDelete();
                                                                  server.send(200, "application/json", json);
                                    });
                                      server.on("/configure", HTTP_POST, []() {
                                            if (!setupMode) { server.send(403, "text/plain", "Not in setup mode"); return; }
                                                handleSetupSave();
                                      });
                                        server.on("/forget-wifi", HTTP_POST, []() {
                                              prefs.remove("wifiSSID"); prefs.remove("wifiPass");
                                                  server.send(200, "text/plain", "Wi-Fi erased. Restarting setup.");
                                                      delay(250); ESP.restart();
                                        });
                                          server.onNotFound([]() {
                                                if (setupMode) server.sendHeader("Location", "http://192.168.4.1/", true);
                                                    else server.sendHeader("Location", "/", true);
                                                        server.send(302, "text/plain", "Redirecting");
                                          });
                                            server.on("/state", HTTP_GET, handleState);
                                              server.on("/set", HTTP_GET, handleSet);
                                                server.on("/sensitivity", HTTP_GET, handleSensitivity);
                                                  server.on("/servoSettings", HTTP_GET, handleServoSettings);
                                                    server.on("/servoPreview", HTTP_GET, handleServoPreview);
                                                      server.on("/profiles", HTTP_GET, handleProfiles);
                                                        server.on("/save", HTTP_GET, handleSaveProfile);
                                                          server.on("/load", HTTP_GET, handleLoadProfile);
                                                            server.on("/delete", HTTP_GET, handleDeleteProfile);
                                                              server.on("/reset", HTTP_GET, []() { resetSystem(); sendOK(); });
                                                                server.on("/testServo", HTTP_GET, handleTestServo);
                                                                  server.begin();
}

void loop() {
    if (setupMode) dnsServer.processNextRequest();
      server.handleClient();
        if (pendingWiFiTest && millis() - pendingWiFiAt > 800) {
              pendingWiFiTest = false;
                  // Leave AP up during test; keep setup available if authentication fails.
                      WiFi.begin(savedSSID.c_str(), savedPassword.c_str());
                          unsigned long start = millis();
                              while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) {
                                      dnsServer.processNextRequest();
                                            serviceServo();
                                                  delay(100);
                              }
                                  if (WiFi.status() == WL_CONNECTED) {
                                          prefs.putString("wifiSSID", savedSSID);
                                                prefs.putString("wifiPass", savedPassword);
                                                      Serial.println("Wi-Fi verified and saved. Restarting...");
                                                            delay(350);
                                                                  ESP.restart();
                                  } else {
                                          Serial.println("Wi-Fi authentication failed; setup AP remains available.");
                                                WiFi.disconnect();
                                                      showSetupQR();
                                  }
        }
          serviceServo();
            if (!setupMode) processWhistle();
              static unsigned long lastOLED = 0;
                if (millis() - lastOLED >= 300) {
                      lastOLED = millis();
                          if (!setupMode && qrStartupVisible && millis() - qrShownAt >= QR_DISPLAY_MS) {
                                  qrStartupVisible = false;
                          }
                              if (setupMode) {
                                      if (!qrStartupVisible) showSetupQR();
                              } else if (!qrStartupVisible) updateOLED();
                }
}

                                        }
                                }
      }
}
