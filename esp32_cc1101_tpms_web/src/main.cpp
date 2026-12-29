/*
 * TPMS Renault/Dacia Emulator - ESP32 + CC1101  (Web + Serial + OTA)
 * ==================================================================
 * Sendet die Renault-TPMS-Telegramme (FSK, Manchester, CRC-8) autark.
 * Parametrierbar ueber Weboberflaeche UND seriellen Monitor:
 *   - pro Rad: Sensor-ID, Druck (kPa), Temperatur (C)
 *   - global: Flags, Sendeintervall
 * Werte werden dauerhaft im Flash (NVS) gespeichert.
 * OTA-Updates ueber ArduinoOTA.
 *
 * NUR fuer das eigene Fahrzeug / geschirmten Aufbau.
 *
 * Bibliothek: "SmartRC-CC1101-Driver-Lib" (LSatan).
 * Verdrahtung (ESP32 VSPI):
 *   GPIO18->SCK  GPIO19->SO  GPIO23->SI  GPIO5->CSN  GPIO2->GDO0
 *   3V3->VCC  GND->GND  ANT = 17,3 cm Draht
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <math.h>

// ---- Pins (ESP32 VSPI) -----------------------------------------------------
#define PIN_SCK  18
#define PIN_MISO 19
#define PIN_MOSI 23
#define PIN_CSN   5
#define PIN_GDO0  4      // GDO0 auf GPIO4 (GPIO2 bleibt frei fuer die LED)
#define PIN_LED   2      // Onboard-LED vieler WROOM-Boards; blinkt beim Senden

#define N_WHEELS 4
const char *WHEEL_NAME[N_WHEELS] =
    {"Vorne links", "Vorne rechts", "Hinten links", "Hinten rechts"};

// ---- Konfiguration (Laufzeit) ---------------------------------------------
struct Wheel { uint32_t id; uint16_t p_kpa; int16_t t_c; };
Wheel    wheels[N_WHEELS];
uint8_t  g_flags    = 0x30;
uint32_t g_interval = 1000;          // ms zwischen zwei Sendezyklen
String   g_ssid     = "";
String   g_pass     = "";
bool     g_invert   = false;         // Polaritaet (normal aus; war nie das Problem)

// Defaults (wie bisher eingestellt)
const uint32_t DEF_ID[N_WHEELS] = {0xb1c2e9, 0xb1c3b1, 0xb1c2c6, 0xb1c3b5};

const char *OTA_HOST = "tpms-esp32";
const char *AP_SSID  = "TPMS-Setup";
const char *AP_PASS  = "tpms12345";

Preferences prefs;
WebServer   server(80);
uint32_t    lastSend = 0;

// ---- NVS laden / speichern -------------------------------------------------
void setDefaults() {
  for (int i = 0; i < N_WHEELS; i++) {
    wheels[i].id = DEF_ID[i]; wheels[i].p_kpa = 240; wheels[i].t_c = 15;
  }
  g_flags = 0x30; g_interval = 1000; g_invert = false;
}

void loadConfig() {
  prefs.begin("tpms", true);
  setDefaults();
  for (int i = 0; i < N_WHEELS; i++) {
    wheels[i].id    = prefs.getUInt((String("id") + i).c_str(), wheels[i].id);
    wheels[i].p_kpa = prefs.getUShort((String("p") + i).c_str(), wheels[i].p_kpa);
    wheels[i].t_c   = prefs.getShort((String("t") + i).c_str(), wheels[i].t_c);
  }
  g_flags    = prefs.getUChar("flags", g_flags);
  g_interval = prefs.getUInt("interval", g_interval);
  g_invert   = prefs.getBool("inv", g_invert);
  g_ssid     = prefs.getString("ssid", "");
  g_pass     = prefs.getString("pass", "");
  prefs.end();
}

void saveConfig() {
  prefs.begin("tpms", false);
  for (int i = 0; i < N_WHEELS; i++) {
    prefs.putUInt((String("id") + i).c_str(), wheels[i].id);
    prefs.putUShort((String("p") + i).c_str(), wheels[i].p_kpa);
    prefs.putShort((String("t") + i).c_str(), wheels[i].t_c);
  }
  prefs.putUChar("flags", g_flags);
  prefs.putUInt("interval", g_interval);
  prefs.putBool("inv", g_invert);
  prefs.putString("ssid", g_ssid);
  prefs.putString("pass", g_pass);
  prefs.end();
}

// ---- Telegramm-Aufbau ------------------------------------------------------
uint8_t crc8(const uint8_t *d, int n) {
  uint8_t crc = 0x00;
  for (int i = 0; i < n; i++) {
    crc ^= d[i];
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

void buildPacket(const Wheel &w, uint8_t out[9]) {
  uint16_t praw = (uint16_t)lround(w.p_kpa / 0.75) & 0x3ff;
  out[0] = ((g_flags & 0x3f) << 2) | ((praw >> 8) & 0x03);
  out[1] = praw & 0xff;
  out[2] = (uint8_t)(w.t_c + 30);
  out[3] =  w.id        & 0xff;
  out[4] = (w.id >> 8)  & 0xff;
  out[5] = (w.id >> 16) & 0xff;
  out[6] = 0xff; out[7] = 0xff;
  out[8] = crc8(out, 8);
}

const uint8_t PREAMBLE[] = {0x55,0x55,0x55,0x55,0x55,0x55,0x56};
#define PRE_BYTES   (sizeof(PREAMBLE))
#define TAIL_BYTES  3                              // Fuellbytes: CC1101 kappt sonst das letzte (CRC-)Byte
#define FRAME_BYTES (PRE_BYTES + 18 + TAIL_BYTES)
uint8_t frame[FRAME_BYTES];

void buildFrame(const Wheel &w) {
  uint8_t pkt[9];
  buildPacket(w, pkt);
  bool chips[FRAME_BYTES * 8];
  int c = 0;
  for (unsigned i = 0; i < PRE_BYTES; i++)
    for (int b = 7; b >= 0; b--) chips[c++] = (PREAMBLE[i] >> b) & 1;
  for (int i = 0; i < 9; i++)
    for (int b = 7; b >= 0; b--) {
      bool bit = (pkt[i] >> b) & 1;
      chips[c++] = bit ? 1 : 0;
      chips[c++] = bit ? 0 : 1;
    }
  while (c < (int)(FRAME_BYTES * 8)) chips[c++] = 0;   // Fuellchips (schuetzen das CRC-Byte)
  for (int i = 0; i < FRAME_BYTES; i++) {
    uint8_t v = 0;
    for (int b = 0; b < 8; b++) v = (v << 1) | (chips[i * 8 + b] ? 1 : 0);
    frame[i] = v;
  }
  if (g_invert)
    for (int i = 0; i < FRAME_BYTES; i++) frame[i] ^= 0xFF;   // alle Chips kippen
}

void sendAllWheels() {
  digitalWrite(PIN_LED, HIGH);          // LED an waehrend des Sendens
  for (int i = 0; i < N_WHEELS; i++) {
    buildFrame(wheels[i]);
    ELECHOUSE_cc1101.SendData(frame, FRAME_BYTES);
    delay(5);
  }
  digitalWrite(PIN_LED, LOW);           // LED aus
}

// ---- CC1101 ----------------------------------------------------------------
void initRadio() {
  ELECHOUSE_cc1101.setSpiPin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CSN);
  ELECHOUSE_cc1101.setGDO0(PIN_GDO0);
  ELECHOUSE_cc1101.Init();
  ELECHOUSE_cc1101.setCCMode(1);
  ELECHOUSE_cc1101.setModulation(0);     // 2-FSK
  ELECHOUSE_cc1101.setMHZ(433.92);
  ELECHOUSE_cc1101.setDeviation(40.0);
  ELECHOUSE_cc1101.setDRate(19.23);
  ELECHOUSE_cc1101.setSyncMode(0);
  ELECHOUSE_cc1101.setCrc(0);
  ELECHOUSE_cc1101.setLengthConfig(0);
  ELECHOUSE_cc1101.setPacketLength(FRAME_BYTES);
}

// ---- Weboberflaeche --------------------------------------------------------
String htmlPage() {
  String h =
    "<!DOCTYPE html><html lang='de'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>TPMS Emulator</title><style>"
    "body{font-family:system-ui,Arial,sans-serif;margin:0;background:#f0f4f5;color:#213}"
    ".wrap{max-width:560px;margin:0 auto;padding:16px}"
    "h1{background:#1e4a5a;color:#fff;margin:0 -16px 16px;padding:16px;font-size:20px}"
    "table{width:100%;border-collapse:collapse;margin-bottom:16px;background:#fff}"
    "th{background:#1e4a5a;color:#fff;padding:8px;font-weight:600}"
    "td{padding:6px 8px;border-bottom:1px solid #d9e4e6}"
    "tr:nth-child(odd) td{background:#f0f4f5}tr:nth-child(even) td{background:#fff}"
    "input{width:100%;box-sizing:border-box;padding:6px;border:1px solid #b0c4c8;border-radius:4px}"
    "label{display:block;margin:10px 0 4px;font-size:14px}"
    "button{background:#1e4a5a;color:#fff;border:0;padding:12px 20px;border-radius:6px;font-size:16px;cursor:pointer;width:100%}"
    ".row{display:flex;gap:10px}.row>div{flex:1}"
    ".note{font-size:13px;color:#567;margin-top:14px}"
    "</style></head><body><div class='wrap'><h1>TPMS Emulator</h1>"
    "<form method='POST' action='/save'>"
    "<table><tr><th>Rad</th><th>Sensor-ID (hex)</th><th>Druck kPa</th><th>Temp &deg;C</th></tr>";
  for (int i = 0; i < N_WHEELS; i++) {
    char idhex[9]; sprintf(idhex, "%06x", wheels[i].id);
    h += "<tr><td>" + String(WHEEL_NAME[i]) + "</td>";
    h += "<td><input name='id" + String(i) + "' value='" + String(idhex) + "'></td>";
    h += "<td><input name='p" + String(i) + "' type='number' value='" + String(wheels[i].p_kpa) + "'></td>";
    h += "<td><input name='t" + String(i) + "' type='number' value='" + String(wheels[i].t_c) + "'></td></tr>";
  }
  char fx[5]; sprintf(fx, "0x%02x", g_flags);
  h += "</table><div class='row'>"
       "<div><label>Flags</label><input name='flags' value='" + String(fx) + "'></div>"
       "<div><label>Sendeintervall (ms)</label><input name='interval' type='number' value='" + String(g_interval) + "'></div>"
       "</div>"
       "<label>WLAN-SSID</label><input name='ssid' value='" + g_ssid + "'>"
       "<label>WLAN-Passwort (leer = unveraendert)</label><input name='pass' type='password' value=''>"
       "<label></label><button type='submit'>Speichern &amp; anwenden</button></form>"
       "<p class='note'>IP: " + (WiFi.isConnected() ? WiFi.localIP().toString() : WiFi.softAPIP().toString()) +
       " &middot; OTA-Host: " + String(OTA_HOST) + ".local</p>"
       "</div></body></html>";
  return h;
}

void handleRoot() { server.send(200, "text/html", htmlPage()); }

void handleSave() {
  for (int i = 0; i < N_WHEELS; i++) {
    if (server.hasArg("id" + String(i)))
      wheels[i].id = (uint32_t)strtoul(server.arg("id" + String(i)).c_str(), NULL, 16) & 0xffffff;
    if (server.hasArg("p" + String(i)))
      wheels[i].p_kpa = server.arg("p" + String(i)).toInt();
    if (server.hasArg("t" + String(i)))
      wheels[i].t_c = server.arg("t" + String(i)).toInt();
  }
  if (server.hasArg("flags"))
    g_flags = (uint8_t)strtoul(server.arg("flags").c_str(), NULL, 0);
  if (server.hasArg("interval"))
    g_interval = server.arg("interval").toInt();
  bool wifiChanged = false;
  if (server.hasArg("ssid") && server.arg("ssid") != g_ssid) { g_ssid = server.arg("ssid"); wifiChanged = true; }
  if (server.hasArg("pass") && server.arg("pass").length()) { g_pass = server.arg("pass"); wifiChanged = true; }
  saveConfig();
  server.sendHeader("Location", "/");
  server.send(303);
  if (wifiChanged) { delay(300); ESP.restart(); }
}

// ---- Serieller Monitor -----------------------------------------------------
void printConfig() {
  Serial.println(F("--- TPMS Konfiguration ---"));
  for (int i = 0; i < N_WHEELS; i++)
    Serial.printf("  %d %-14s ID=%06x  Druck=%u kPa  Temp=%d C\n",
                  i + 1, WHEEL_NAME[i], wheels[i].id, wheels[i].p_kpa, wheels[i].t_c);
  Serial.printf("  Flags=0x%02x  Intervall=%u ms  Invert=%d\n", g_flags, g_interval, g_invert);
  Serial.printf("  WLAN='%s'  IP=%s\n", g_ssid.c_str(),
                WiFi.isConnected() ? WiFi.localIP().toString().c_str()
                                   : WiFi.softAPIP().toString().c_str());
  Serial.println(F("Befehle: zeige | id <1-4> <hex> | druck <1-4> <kpa> | temp <1-4> <c>"));
  Serial.println(F("         flags <hex> | intervall <ms> | invert | wlan <ssid> <pass> | reset | neustart"));
}

void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (line.length()) {
        line.trim();
        int sp = line.indexOf(' ');
        String cmd = sp < 0 ? line : line.substring(0, sp);
        String arg = sp < 0 ? ""   : line.substring(sp + 1);
        cmd.toLowerCase();

        if (cmd == "zeige") { printConfig(); }
        else if (cmd == "id" || cmd == "druck" || cmd == "temp") {
          int sp2 = arg.indexOf(' ');
          int n = arg.substring(0, sp2).toInt() - 1;
          String val = arg.substring(sp2 + 1);
          if (n >= 0 && n < N_WHEELS && sp2 > 0) {
            if (cmd == "id")    wheels[n].id = (uint32_t)strtoul(val.c_str(), NULL, 16) & 0xffffff;
            if (cmd == "druck") wheels[n].p_kpa = val.toInt();
            if (cmd == "temp")  wheels[n].t_c = val.toInt();
            saveConfig(); Serial.println(F("OK")); printConfig();
          } else Serial.println(F("Format: <befehl> <1-4> <wert>"));
        }
        else if (cmd == "flags")     { g_flags = (uint8_t)strtoul(arg.c_str(), NULL, 0); saveConfig(); Serial.println(F("OK")); }
        else if (cmd == "intervall") { g_interval = arg.toInt(); saveConfig(); Serial.println(F("OK")); }
        else if (cmd == "invert")    { g_invert = !g_invert; saveConfig(); Serial.printf("Invert = %d\n", g_invert); }
        else if (cmd == "wlan") {
          int sp2 = arg.indexOf(' ');
          g_ssid = sp2 < 0 ? arg : arg.substring(0, sp2);
          g_pass = sp2 < 0 ? ""  : arg.substring(sp2 + 1);
          saveConfig(); Serial.println(F("WLAN gespeichert - Neustart...")); delay(300); ESP.restart();
        }
        else if (cmd == "reset")    { setDefaults(); saveConfig(); Serial.println(F("Defaults wiederhergestellt")); printConfig(); }
        else if (cmd == "neustart") { ESP.restart(); }
        else Serial.println(F("Unbekannt. 'zeige' fuer Hilfe."));
      }
      line = "";
    } else if (line.length() < 120) line += c;
  }
}

// ---- WLAN / OTA ------------------------------------------------------------
void setupWifi() {
  WiFi.mode(WIFI_STA);
  if (g_ssid.length()) {
    WiFi.begin(g_ssid.c_str(), g_pass.c_str());
    Serial.printf("Verbinde mit '%s'", g_ssid.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) { delay(300); Serial.print('.'); }
    Serial.println();
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    Serial.printf("Kein WLAN - Access Point '%s' (PW %s), http://%s\n",
                  AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());
  } else {
    Serial.printf("WLAN verbunden: http://%s\n", WiFi.localIP().toString().c_str());
  }
}

void setupOTA() {
  ArduinoOTA.setHostname(OTA_HOST);
  ArduinoOTA.onStart([]() { Serial.println(F("OTA Start")); });
  ArduinoOTA.onEnd([]()   { Serial.println(F("\nOTA fertig")); });
  ArduinoOTA.begin();
}

// ---- Setup / Loop ----------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  loadConfig();
  initRadio();
  if (ELECHOUSE_cc1101.getCC1101()) Serial.println(F("CC1101 erkannt"));
  else Serial.println(F("CC1101 NICHT erkannt - Verdrahtung pruefen!"));
  setupWifi();
  setupOTA();
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.begin();
  printConfig();
}

void loop() {
  ArduinoOTA.handle();
  server.handleClient();
  handleSerial();
  if (millis() - lastSend >= g_interval) {
    lastSend = millis();
    sendAllWheels();
  }
}
