/*
 * TPMS Renault/Dacia Emulator - ESP32-WROOM-32 + CC1101
 * =====================================================
 * Sendet autark die Renault-TPMS-Telegramme (FSK, Manchester, CRC-8),
 * identisch zum Python/HackRF-Tool. Deine vier Sensor-IDs, Flags 0x30.
 *
 * NUR fuer das eigene Fahrzeug / geschirmten Aufbau.
 *
 * Bibliothek: "SmartRC-CC1101-Driver-Lib" von LSatan
 *   Arduino IDE -> Bibliotheksverwalter -> "SmartRC-CC1101" suchen, installieren.
 * Board: "ESP32 Dev Module" (esp32 by Espressif).
 *
 * Verdrahtung (ESP32 VSPI):
 *   GPIO18->SCK  GPIO19->SO(MISO)  GPIO23->SI(MOSI)  GPIO5->CSN  GPIO2->GDO0
 *   3V3->VCC  GND->GND  ANT = 17,3 cm Draht
 *
 * WICHTIG: Vor dem Einsatz am Auto per RTL-SDR gegenpruefen
 *   rtl_433 -d 0 -f 433.92M -g 40
 * Es muss "model: Renault  id: b1c2e9 ...  flags: 30" erscheinen.
 * Falls nicht: setDeviation()/setDRate() leicht variieren.
 */

#include <ELECHOUSE_CC1101_SRC_DRV.h>
#include <math.h>

// ---- Pins (ESP32 VSPI) -----------------------------------------------------
#define PIN_SCK  18
#define PIN_MISO 19
#define PIN_MOSI 23
#define PIN_CSN   5
#define PIN_GDO0  2

// ---- Sensoren: 24-bit ID, Druck [kPa], Temp [C], Flags ---------------------
struct Wheel { uint32_t id; uint16_t p_kpa; int8_t t_c; uint8_t flags; };
Wheel wheels[] = {
  {0xb1c2e9, 240, 15, 0x30},  // Vorne links
  {0xb1c3b1, 240, 15, 0x30},  // Vorne rechts
  {0xb1c2c6, 240, 15, 0x30},  // Hinten links
  {0xb1c3b5, 240, 15, 0x30},  // Hinten rechts
};
const int N_WHEELS = sizeof(wheels) / sizeof(wheels[0]);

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
  uint16_t praw = (uint16_t)lround(w.p_kpa / 0.75) & 0x3ff;   // 0,75 kPa/LSB
  out[0] = ((w.flags & 0x3f) << 2) | ((praw >> 8) & 0x03);
  out[1] = praw & 0xff;
  out[2] = (uint8_t)(w.t_c + 30);
  out[3] =  w.id        & 0xff;      // 24-bit ID little-endian
  out[4] = (w.id >> 8)  & 0xff;
  out[5] = (w.id >> 16) & 0xff;
  out[6] = 0xff; out[7] = 0xff;      // unbekannt, fix
  out[8] = crc8(out, 8);
}

// Preambel (etwas laenger fuer den CC1101-Sendeanlauf) + Manchester-Daten
const uint8_t PREAMBLE[] = {0x55,0x55,0x55,0x55,0x55,0x55,0x56};
#define PRE_BYTES  (sizeof(PREAMBLE))
#define FRAME_BYTES (PRE_BYTES + 18)   // 7 + 18 (9 Datenbytes * 2 Chips) = 25
uint8_t frame[FRAME_BYTES];

void buildFrame(const Wheel &w) {
  uint8_t pkt[9];
  buildPacket(w, pkt);

  bool chips[FRAME_BYTES * 8];
  int c = 0;
  for (unsigned i = 0; i < PRE_BYTES; i++)
    for (int b = 7; b >= 0; b--) chips[c++] = (PREAMBLE[i] >> b) & 1;
  // Manchester: Datenbit 1 -> {1,0}, 0 -> {0,1}
  for (int i = 0; i < 9; i++)
    for (int b = 7; b >= 0; b--) {
      bool bit = (pkt[i] >> b) & 1;
      chips[c++] = bit ? 1 : 0;
      chips[c++] = bit ? 0 : 1;
    }
  // Chips MSB-first in Bytes packen
  for (int i = 0; i < FRAME_BYTES; i++) {
    uint8_t v = 0;
    for (int b = 0; b < 8; b++) v = (v << 1) | (chips[i * 8 + b] ? 1 : 0);
    frame[i] = v;
  }
}

// ---- Setup / Loop ----------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);

  ELECHOUSE_cc1101.setSpiPin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CSN);
  ELECHOUSE_cc1101.setGDO0(PIN_GDO0);
  ELECHOUSE_cc1101.Init();

  ELECHOUSE_cc1101.setCCMode(1);        // interner Paket-/FIFO-Modus
  ELECHOUSE_cc1101.setModulation(0);    // 0 = 2-FSK
  ELECHOUSE_cc1101.setMHZ(433.92);      // Traegerfrequenz
  ELECHOUSE_cc1101.setDeviation(40.0);  // FSK-Hub [kHz]
  ELECHOUSE_cc1101.setDRate(19.23);     // Chip-Rate [kBaud] (= 1 / 52us)
  ELECHOUSE_cc1101.setSyncMode(0);      // keine HW-Preamble/Sync - wir senden roh
  ELECHOUSE_cc1101.setCrc(0);           // keine HW-CRC (ist im Paket)
  ELECHOUSE_cc1101.setLengthConfig(0);  // feste Paketlaenge
  ELECHOUSE_cc1101.setPacketLength(FRAME_BYTES);

  if (ELECHOUSE_cc1101.getCC1101())
    Serial.println("CC1101 erkannt - TPMS-Sender bereit");
  else
    Serial.println("CC1101 NICHT erkannt - Verdrahtung pruefen!");
}

void loop() {
  for (int i = 0; i < N_WHEELS; i++) {
    buildFrame(wheels[i]);
    ELECHOUSE_cc1101.SendData(frame, FRAME_BYTES);
    delay(60);
  }
  delay(800);   // ~einmal pro Sekunde alle vier Raeder
}
