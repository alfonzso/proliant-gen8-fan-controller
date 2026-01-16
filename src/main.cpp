/*
 * HP Microserver Gen8 PWM Fan Inverter + Web UI
 * Wemos D1 Mini (ESP8266)
 *
 * Wiring:
 * - D7 (GPIO13) = HP PWM input (dark blue wire) + voltage divider
 * - D1 (GPIO5) = Fan PWM output (Arctic blue wire)
 * - GND = Common GND (HP black+green connected together)
 * - 5V = From USB
 *
 * HP 12V (yellow) -> directly to fan yellow wire
 * Fan green (tach) -> not needed, insulate it
 */
#include <ArduinoOTA.h>
#include <EEPROM.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <WiFiManager.h>

// === PIN DEFINITIONS ===
#define HP_PWM_IN D7    // GPIO13 - HP server PWM signal (input)
#define FAN_PWM_OUT D6  // GPIO5 - Arctic fan PWM (output)

// === SETTINGS ===
#define HP_THRESHOLD 75  // If HP requests more than this (%), override disables
#define EEPROM_SIZE 64
#define EEPROM_ADDR_OVERRIDE 0
#define EEPROM_ADDR_FANSPEED 1

#include "webpage.h"

// hp_gen8_fan_controller.ino

// === GLOBAL VARIABLES ===
ESP8266WebServer server(80);

bool overrideEnabled = false;
uint8_t overrideFanSpeed = 30;
byte hpPwmRaw = 0;
byte hpPwmStable = 50;
byte validPwmOfHPE = 0;
byte currentFanPwm = 128;

WiFiServer telnetServer(23);
WiFiClient telnetClient;

void telnet_init() {
    telnetServer.begin();
    telnetServer.setNoDelay(true);
}

void telnet_log(const String& msg) {
    if (telnetClient && telnetClient.connected()) {
        telnetClient.println(msg);
    }
}

void telnet_logf(const char* fmt, ...) {
    if (!telnetClient || !telnetClient.connected()) return;

    char buf[128];  // adjust size if needed
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    // Ha buffer megtelt, várjunk, ne szemeteljünk
    if (telnetClient.availableForWrite() >= (int)(strlen(buf) + 2)) {
        telnetClient.println(buf);
    }

    yield();  // watchdog-safe
}

void telnet_loop() {
    if (telnetServer.hasClient()) {
        if (!telnetClient || !telnetClient.connected()) {
            if (telnetClient) telnetClient.stop();
            telnetClient = telnetServer.accept();
            telnetClient.println("Telnet logger connected");
        } else {
            telnetServer.accept().stop();  // reject extra clients
        }
    }
}

// === EEPROM FUNCTIONS ===
void loadSettings() {
    EEPROM.begin(EEPROM_SIZE);
    overrideEnabled = EEPROM.read(EEPROM_ADDR_OVERRIDE) == 1;
    overrideFanSpeed = EEPROM.read(EEPROM_ADDR_FANSPEED);
    if (overrideFanSpeed > 100) overrideFanSpeed = 30;
    EEPROM.end();

    Serial.print("Settings: Override=");
    Serial.print(overrideEnabled ? "ON" : "OFF");
    Serial.print(", Speed=");
    Serial.println(overrideFanSpeed);
}

void saveSettings() {
    EEPROM.begin(EEPROM_SIZE);
    EEPROM.write(EEPROM_ADDR_OVERRIDE, overrideEnabled ? 1 : 0);
    EEPROM.write(EEPROM_ADDR_FANSPEED, overrideFanSpeed);
    EEPROM.commit();
    EEPROM.end();
    Serial.print(overrideEnabled);
    Serial.print(" ");
    Serial.print(overrideFanSpeed);
    Serial.println(" ... Settings saved!");
}

// === PWM READING ===
byte GetPWMOLD(byte pin) {
    unsigned long highTime = pulseIn(pin, HIGH, 2000UL);
    unsigned long lowTime = pulseIn(pin, LOW, 2000UL);

    if (highTime == 0 || lowTime == 0) return 255;

    unsigned long period = highTime + lowTime;

    if (period < 35 || period > 45) return 255;

    return (100 * highTime) / period;
}

byte GetPWM(byte pin) {
    byte readings[3];
    int count = 0;

    for (int i = 0; i < 5 && count < 3; i++) {
        unsigned long highTime = pulseIn(pin, HIGH, 2000UL);
        unsigned long lowTime = pulseIn(pin, LOW, 2000UL);

        if (highTime == 0 || lowTime == 0) continue;
        unsigned long period = highTime + lowTime;
        if (period < 35 || period > 45) continue;

        readings[count++] = (100 * highTime) / period;
    }

    if (count == 0) return 255;
    if (count == 1) return readings[0];
    if (count == 2) return (readings[0] + readings[1]) / 2;

    // 3 elem: median
    if (readings[0] > readings[1]) {
        byte t = readings[0];
        readings[0] = readings[1];
        readings[1] = t;
    }
    if (readings[1] > readings[2]) {
        byte t = readings[1];
        readings[1] = readings[2];
        readings[2] = t;
    }
    if (readings[0] > readings[1]) {
        byte t = readings[0];
        readings[0] = readings[1];
        readings[1] = t;
    }

    return readings[1];  // középső
}

byte stabilizePwm(byte raw) {
    static byte stable = 255;
    const byte STEP = 5;
    const byte HYST = 3;

    if (stable == 255) {
        stable = (raw / STEP) * STEP;
        return stable;
    }

    if (raw > stable + STEP + HYST) {
        stable += STEP;
    } else if (raw < stable - HYST) {
        stable -= STEP;
    }

    return stable;
}

// === FAN CONTROL ===
void updateFanOLD() {
    static unsigned long lastUpdate = 0;

    if (millis() - lastUpdate < 250) return;
    lastUpdate = millis();

    //   if (overrideEnabled && validPwmOfHPE < HP_THRESHOLD) {
    // HP_THRESHOLD calc not stable so i removed ...
    // should check temperature but i cannot right now
    if (overrideEnabled) {
        currentFanPwm = overrideFanSpeed;
        analogWrite(FAN_PWM_OUT, map(currentFanPwm, 0, 100, 0, 255));
        telnet_logf("OR --> Fan:%d", currentFanPwm);
        return;
    }

    // do not write and read pwm in same time
    // analogWrite(FAN_PWM_OUT, 0);
    // delayMicroseconds(100);

    pinMode(FAN_PWM_OUT, INPUT);
    delayMicroseconds(150);

    byte _hpPwmRaw = GetPWM(HP_PWM_IN);

    pinMode(FAN_PWM_OUT, OUTPUT);
    analogWrite(FAN_PWM_OUT, currentFanPwm);

    if (_hpPwmRaw == 255) {
        return;
    }

    hpPwmRaw = _hpPwmRaw;
    hpPwmStable = stabilizePwm(hpPwmRaw);
    currentFanPwm = validPwmOfHPE = 100 - hpPwmStable;

    telnet_logf("HP Raw:%d Stable:%d Fan:%d OVR:%s\n", hpPwmRaw, hpPwmStable,
                currentFanPwm, overrideEnabled ? "ON" : "OFF");
    analogWrite(FAN_PWM_OUT, map(currentFanPwm, 0, 100, 0, 255));
}

#define SAMPLE_INTERVAL_MS 150  // mérés gyakorisága
#define APPLY_INTERVAL_MS 1500  // venti állítás gyakorisága
#define HYSTERESIS 2            // %-ban
#define MAX_RAW_STEP 5          // egy lépésben max ekkora ugrás
#define CONFIRM_COUNT 3         // ennyiszer kell egymás után jönnie

unsigned long lastSampleMs = 0;
unsigned long lastApplyMs = 0;

// int currentFanPwm = 0;   // 0..100
// uint8_t hpPwmRaw = 0;

// EMA fixpontos (0..100 skála)
int hpPwmFiltered = 0;
int targetFanPwm = 0;

// GPT FAN Sample + EMA
void updateFan() {
    unsigned long now = millis();
    static uint8_t jumpCounter = 0;

    // --- SAMPLING ---
    if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
        lastSampleMs = now;

        pinMode(FAN_PWM_OUT, INPUT);
        delayMicroseconds(150);
        uint8_t raw = GetPWM(HP_PWM_IN);  // már median szűrt
        hpPwmRaw = raw;
        pinMode(FAN_PWM_OUT, OUTPUT);

        if (raw != 255) {
            hpPwmFiltered = (hpPwmFiltered * 4 + raw) / 5;  // EMA
        }
    }

    // if (now - lastSampleMs >= SAMPLE_INTERVAL_MS) {
    //     lastSampleMs = now;

    //     // tri-state, hogy ne zavarjon a PWM OUT
    //     pinMode(FAN_PWM_OUT, INPUT);
    //     delayMicroseconds(150);

    //     uint8_t raw = GetPWM(HP_PWM_IN);
    //     hpPwmRaw = raw;

    //     pinMode(FAN_PWM_OUT, OUTPUT);

    //     if (raw != 255) {
    //         int delta = raw - hpPwmFiltered;

    //         if (abs(delta) <= MAX_RAW_STEP) {
    //             // normál eset: reseteljük a számlálót
    //             jumpCounter = 0;

    //             hpPwmFiltered = (hpPwmFiltered * 8 + raw * 2) / 10;
    //         } else {
    //             // nagy ugrás → gyanús
    //             jumpCounter++;

    //             if (jumpCounter >= CONFIRM_COUNT) {
    //                 // OK, ez már VALÓDI változás
    //                 hpPwmFiltered = (hpPwmFiltered * 8 + raw * 2) / 10;
    //                 jumpCounter = 0;

    //                 telnet_logf("CONFIRMED JUMP raw=%d\n", raw);
    //             } else {
    //                 // még várunk, ignoráljuk
    //                 telnet_logf("WAIT raw=%d ema=%d (%d/%d)\n", raw,
    //                             hpPwmFiltered, jumpCounter, CONFIRM_COUNT);
    //             }
    //         }
    //     }
    // }

    if (now - lastApplyMs >= APPLY_INTERVAL_MS) {
        lastApplyMs = now;
        targetFanPwm = 100 - hpPwmFiltered;

        // Override logika
        if (targetFanPwm >= HP_THRESHOLD) {
            currentFanPwm = targetFanPwm;
        } else if (overrideEnabled) {
            currentFanPwm = overrideFanSpeed;
        } else if (abs(targetFanPwm - currentFanPwm) >= HYSTERESIS) {
            currentFanPwm = targetFanPwm;
        }

        analogWrite(FAN_PWM_OUT, map(currentFanPwm, 0, 100, 0, 255));
        telnet_logf("Raw:%d EMA:%d Fan:%d\n", hpPwmRaw, hpPwmFiltered,
                    currentFanPwm);
    }
}

// === WEB HANDLERS ===
void handleRoot() {
    String html = WEBPAGE_HTML;
    html.replace("{{HP_THRESHOLD}}", String(HP_THRESHOLD));
    server.send(200, "text/html", html);
}

void handleStatus() {
    String json = "{";
    json += "\"hpRaw\":" + String(hpPwmRaw) + ",";
    json += "\"hpValid\":" + String(validPwmOfHPE) + ",";
    json += "\"fanPwm\":" + String(currentFanPwm) + ",";
    json += "\"override\":" + String(overrideEnabled ? "true" : "false") + ",";
    json += "\"fanSpeed\":" + String(overrideFanSpeed);
    json += "}";
    server.send(200, "application/json", json);
}

void handleSave() {
    if (server.hasArg("override")) {
        overrideEnabled = server.arg("override") == "1";
    }
    if (server.hasArg("fanSpeed")) {
        overrideFanSpeed = server.arg("fanSpeed").toInt();
        if (overrideFanSpeed > 100) overrideFanSpeed = 100;
    }
    saveSettings();
    server.send(200, "text/plain", "OK");
}

// === SETUP ===
void setup() {
    Serial.begin(115200);
    Serial.setDebugOutput(false);
    Serial.println("\n=== HP Gen8 Fan Controller ===");

    pinMode(HP_PWM_IN, INPUT);
    pinMode(FAN_PWM_OUT, OUTPUT);

    analogWriteFreq(25000);
    analogWriteRange(255);
    analogWrite(FAN_PWM_OUT, 128);

    loadSettings();

    WiFiManager wifiManager;
    WiFi.hostname("plgen8-fan-ctl");
    wifiManager.setConfigPortalTimeout(180);

    Serial.println("Connecting to WiFi...");
    if (!wifiManager.autoConnect("HP-Fan-Controller")) {
        Serial.println("WiFi failed, restarting...");
        delay(3000);
        ESP.restart();
    }

    Serial.print("WiFi OK! IP: ");
    Serial.println(WiFi.localIP());

    ArduinoOTA.setHostname("plgen8-fan-ctl");
    ArduinoOTA.onStart([]() { Serial.println("OTA starting..."); });
    ArduinoOTA.onEnd([]() { Serial.println("OTA complete!"); });
    ArduinoOTA.onError(
        [](ota_error_t e) { Serial.printf("OTA error: %u\n", e); });
    ArduinoOTA.begin();
    Serial.println("OTA ready!");

    server.on("/", handleRoot);
    server.on("/status", handleStatus);
    server.on("/save", handleSave);

    server.begin();
    Serial.println("Web server started!");

    telnet_init();
    Serial.println("Telnet started! yey");
}

// === LOOP ===
void loop() {
    ArduinoOTA.handle();
    server.handleClient();
    yield();
    updateFan();
    telnet_loop();
    yield();

    static unsigned long lastDebug = 0;

    if (millis() - lastDebug > 5000 and !overrideEnabled) {
        lastDebug = millis();
        Serial.printf("HP Raw:%d Stable:%d Fan:%d\n", hpPwmRaw, hpPwmStable,
                      currentFanPwm);
    }
}
