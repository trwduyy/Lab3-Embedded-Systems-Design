/* ============================================================
 *  HE THONG QUAN LY DEN LED QUANG CAO - HTTP POLLING (LAB 3.2)
 *  Phan cung: ESP32 DevKit v1 + 4 x MAX7219 (32x8) + 2 LED + 1 Button
 *  Toi uu Dual-Core: Core 0 chay HTTPS Polling, Core 1 chay chu muot 100%
 * ============================================================ */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>

/* ---------- 1. CAU HINH PHAN CUNG ---------- */
#define HARDWARE_TYPE  MD_MAX72XX::PAROLA_HW
#define MAX_DEVICES    4
#define CS_PIN         5
#define PIN_LED_ONLINE 2
#define PIN_LED_ALERT  4
#define PIN_BUTTON     15

MD_Parola P = MD_Parola(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);

/* ---------- 2. CAU HINH MANG & SERVER HTTP ---------- */
const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASS = "";

// DAN LINK PINGGY CUA BAN VAO DAY (GIU DUOI /api/esp/sync)
const char* SERVER_SYNC_URL = "https://yosid-27-67-149-157.run.pinggy-free.link/api/esp/sync";
const char* DEVICE_KEY      = "ledads-duy-2026";

// !!! DOI THANH "LED02" VA TEN TUONG UNG CHO DU AN WOKWI THU 2
#define DEVICE_ID   "LED01"
#define DEVICE_NAME "Bien LED Cong truong KMA"

const unsigned long SYNC_INTERVAL_MS = 1500; // Chu ky polling 1.5 giay

/* ---------- 3. TRANG THAI BIEN LED ---------- */
struct AdState {
  bool    power      = true;
  uint8_t brightness = 10;              // 0..15
  uint8_t speed      = 45;              // ms/cot dich chuyen
  char    effect[16] = "scroll_left";   // scroll_left | scroll_right | static | blink
  char    text[160]  = "CHAO MUNG DEN HVKTMM * LIEN HE 0900 000 000 *";
};

AdState sharedSt;   // Trang thai dung chung giua Core 0 (HTTP) va Core 1 (LED)
AdState renderSt;   // Ban sao rieng cho Core 1 hien thi len MAX7219 (tranh xung dot bo nho)

SemaphoreHandle_t stateMux;
Preferences prefs;

volatile bool needApplyFromNet = false;
volatile bool needQuickSync    = true;
volatile bool needReboot       = false;
volatile int  lastAckSeq       = 0;

bool blinkVisible = true;
unsigned long lastBlinkMs = 0;
bool lastBtn = HIGH;
unsigned long lastBtnMs = 0;

bool isValidEffect(const char* e) {
  return e && (strcmp(e, "scroll_left") == 0 ||
               strcmp(e, "scroll_right") == 0 ||
               strcmp(e, "static") == 0 ||
               strcmp(e, "blink") == 0);
}

/* ---------- 4. LUU / DOC BO NHO NVS (CHI GOI TU CORE 1) ---------- */
void saveState(const AdState& s) {
  prefs.begin("ledads_http", false);
  prefs.putBool("power", s.power);
  prefs.putUChar("bright", s.brightness);
  prefs.putUChar("speed", s.speed);
  prefs.putString("effect", s.effect);
  prefs.putString("text", s.text);
  prefs.end();
}

void loadState(AdState& s) {
  prefs.begin("ledads_http", true);
  s.power      = prefs.getBool("power", s.power);
  s.brightness = prefs.getUChar("bright", s.brightness);
  s.speed      = prefs.getUChar("speed", s.speed);
  String e = prefs.getString("effect", s.effect);
  String t = prefs.getString("text", s.text);
  prefs.end();

  if (isValidEffect(e.c_str())) e.toCharArray(s.effect, sizeof(s.effect));
  else strlcpy(s.effect, "scroll_left", sizeof(s.effect));
  t.toCharArray(s.text, sizeof(s.text));
}

/* ---------- 5. DIEU KHIEN HIEN THI MAX7219 (CORE 1) ---------- */
void setMatrixShutdown(bool off) {
  P.getGraphicObject()->control(
    MD_MAX72XX::SHUTDOWN,
    off ? MD_MAX72XX::ON : MD_MAX72XX::OFF
  );
}

void applyRenderState() {
  P.setIntensity(constrain(renderSt.brightness, 0, 15));

  if (!renderSt.power) {
    setMatrixShutdown(false);
    P.displayClear();
    P.displaySuspend(true);
    digitalWrite(PIN_LED_ALERT, HIGH);
    return;
  }

  digitalWrite(PIN_LED_ALERT, LOW);
  setMatrixShutdown(false);
  P.displaySuspend(false);
  P.displayClear();

  blinkVisible = true;
  lastBlinkMs  = millis();

  String e = String(renderSt.effect);
  if (e == "scroll_left") {
    P.displayText(renderSt.text, PA_LEFT, renderSt.speed, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
  } else if (e == "scroll_right") {
    P.displayText(renderSt.text, PA_LEFT, renderSt.speed, 0, PA_SCROLL_RIGHT, PA_SCROLL_RIGHT);
  } else {
    P.displayText(renderSt.text, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  }
  P.displayReset();
}

/* ---------- 6. TAC VU HTTP POLLING CHAY SONG SONG TREN CORE 0 ---------- */
void httpSyncTask(void* param) {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  unsigned long lastSyncMs = 0;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      digitalWrite(PIN_LED_ONLINE, LOW);
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }

    unsigned long now = millis();
    if (!needQuickSync && (now - lastSyncMs < SYNC_INTERVAL_MS)) {
      vTaskDelay(pdMS_TO_TICKS(80));
      continue;
    }

    needQuickSync = false;
    lastSyncMs = now;

    // 1. Chup nhanh trang thai hien tai trong vung khoa Mutex
    AdState snap;
    int ackCopy = 0;
    xSemaphoreTake(stateMux, portMAX_DELAY);
    snap = sharedSt;
    ackCopy = lastAckSeq;
    xSemaphoreGive(stateMux);

    // 2. Dong goi JSON gui len Server
    StaticJsonDocument<512> reqDoc;
    reqDoc["id"]         = DEVICE_ID;
    reqDoc["name"]       = DEVICE_NAME;
    reqDoc["power"]      = snap.power;
    reqDoc["text"]       = snap.text;
    reqDoc["brightness"] = snap.brightness;
    reqDoc["speed"]      = snap.speed;
    reqDoc["effect"]     = snap.effect;
    reqDoc["ip"]         = WiFi.localIP().toString();
    reqDoc["rssi"]       = WiFi.RSSI();
    reqDoc["uptime"]     = (uint32_t)(millis() / 1000);
    reqDoc["ackSeq"]     = ackCopy;

    String reqBody;
    serializeJson(reqDoc, reqBody);

    // 3. Gui HTTPS POST (tai su dung ket noi TLS de tang toc do)
    http.setReuse(true);
    http.setTimeout(4000);
    if (http.begin(client, SERVER_SYNC_URL)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("X-Device-Key", DEVICE_KEY);

      int code = http.POST(reqBody);
      if (code == 200) {
        digitalWrite(PIN_LED_ONLINE, HIGH);
        String resBody = http.getString();
        StaticJsonDocument<512> resDoc;

        if (!deserializeJson(resDoc, resBody) && !resDoc["cmd"].isNull()) {
          JsonObject cmd = resDoc["cmd"].as<JsonObject>();
          int cmdSeq = resDoc["cmdSeq"] | 0;
          Serial.printf("[HTTP <- CMD #%d] %s\n", cmdSeq, resBody.c_str());

          xSemaphoreTake(stateMux, portMAX_DELAY);
          if (cmd.containsKey("text"))       strlcpy(sharedSt.text, cmd["text"] | sharedSt.text, sizeof(sharedSt.text));
          if (cmd.containsKey("brightness")) sharedSt.brightness = constrain((int)cmd["brightness"], 0, 15);
          if (cmd.containsKey("speed"))      sharedSt.speed      = constrain((int)cmd["speed"], 15, 200);
          if (cmd.containsKey("effect") && isValidEffect(cmd["effect"])) {
            strlcpy(sharedSt.effect, cmd["effect"], sizeof(sharedSt.effect));
          }
          if (cmd.containsKey("power"))      sharedSt.power      = cmd["power"].as<bool>();
          if (cmd.containsKey("reboot") && cmd["reboot"].as<bool>()) {
            needReboot = true;
          }
          lastAckSeq = cmdSeq;
          needApplyFromNet = true;
          needQuickSync = true; // Bao xac nhan nguoc len Server ngay lap tuc
          xSemaphoreGive(stateMux);
        }
      } else {
        digitalWrite(PIN_LED_ONLINE, LOW);
        Serial.printf("[HTTP LOI] Code = %d (%s)\n", code, http.errorToString(code).c_str());
        http.end();
      }
    } else {
      digitalWrite(PIN_LED_ONLINE, LOW);
      http.end();
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

/* ---------- 7. KET NOI WIFI & NUT BAM LOCAL ---------- */
void connectWiFi() {
  setMatrixShutdown(false);
  P.displayClear();
  P.print("WiFi..");
  WiFi.disconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS, 6);
  Serial.print("[WiFi] Dang ket noi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(250);
    Serial.print(".");
  }
  Serial.printf("\n[WiFi] OK - IP: %s\n", WiFi.localIP().toString().c_str());
}

void pollButton() {
  bool b = digitalRead(PIN_BUTTON);
  if (lastBtn == HIGH && b == LOW && millis() - lastBtnMs > 250) {
    lastBtnMs = millis();

    xSemaphoreTake(stateMux, portMAX_DELAY);
    sharedSt.power = !sharedSt.power;
    renderSt = sharedSt;
    needQuickSync = true;
    xSemaphoreGive(stateMux);

    Serial.printf("[BTN] Power -> %s\n", renderSt.power ? "ON" : "OFF");
    applyRenderState();
    saveState(renderSt);
  }
  lastBtn = b;
}

/* ---------- 8. SETUP & LOOP (CORE 1) ---------- */
void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n=== LED ADS HTTP POLLING - LAB 3.2 ===");

  pinMode(PIN_LED_ONLINE, OUTPUT);
  pinMode(PIN_LED_ALERT, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  digitalWrite(PIN_LED_ONLINE, LOW);
  digitalWrite(PIN_LED_ALERT, LOW);

  stateMux = xSemaphoreCreateMutex();

  P.begin();
  P.setIntensity(sharedSt.brightness);
  P.displayClear();

  loadState(sharedSt);
  renderSt = sharedSt;

  connectWiFi();
  applyRenderState();

  // Khoi chay tac vu HTTP Polling tren Core 0 voi stack 10KB cho ket noi HTTPS
  xTaskCreatePinnedToCore(httpSyncTask, "HttpSync", 10240, NULL, 1, NULL, 0);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    digitalWrite(PIN_LED_ONLINE, LOW);
    connectWiFi();
  }

  // Nhan trang thai moi tu Core 0 va ap dung len MAX7219
  if (needApplyFromNet) {
    bool doReboot = false;
    xSemaphoreTake(stateMux, portMAX_DELAY);
    renderSt = sharedSt;
    needApplyFromNet = false;
    doReboot = needReboot;
    xSemaphoreGive(stateMux);

    applyRenderState();
    saveState(renderSt);

    if (doReboot) {
      Serial.println("[CMD] Khoi dong lai mach...");
      delay(300);
      ESP.restart();
    }
  }

  pollButton();

  // Quet khung hinh MAX7219 muot ma khong bi chan boi HTTP
  if (renderSt.power) {
    String e = String(renderSt.effect);
    if (e == "scroll_left" || e == "scroll_right") {
      if (P.displayAnimate()) {
        P.displayReset();
      }
    } else {
      P.displayAnimate();
      if (e == "blink") {
        unsigned long blinkPeriod = (unsigned long)renderSt.speed * 8;
        if (millis() - lastBlinkMs >= blinkPeriod) {
          lastBlinkMs = millis();
          blinkVisible = !blinkVisible;
          setMatrixShutdown(!blinkVisible);
        }
      }
    }
  }
}