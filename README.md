# TPMS Renault/Dacia Emulator (HackRF und ESP32)

Dieses Projekt bildet die vier Reifendruck-Sensoren (TPMS) von Renault- und
Dacia-Fahrzeugen nach. Es gibt zwei Varianten, die dasselbe Funktelegramm senden:

| Variante | Hardware | Bedienung | Ordner |
|---|---|---|---|
| **PC** | HackRF One | Python-Programm mit grafischer Oberfläche | `tpms_renault_gui.py` |
| **Eigenständig** | ESP32 + CC1101 | Weboberfläche oder serieller Monitor | `esp32_cc1101_tpms_web/` |

Für die ESP32-Variante gibt es eine passende [Steckplatine](#platine) als
KiCad-Projekt.

Entwickelt an einem **Dacia Dokker (2016)**. Die HackRF-Variante ist dort
erfolgreich getestet.

![Platine mit Steckplätzen für ESP32 und CC1101](bilder/platine.png)

> ⚠️ **Nur für das eigene Fahrzeug bzw. den geschirmten Laboraufbau.**
> 433-MHz-Dauersenden ist nicht zugelassen, und weder HackRF noch Eigenbau
> sind geprüfte Funkgeräte. Als Dauerlösung im Fahrbetrieb ungeeignet, da ein
> echter Druckverlust dann nicht mehr erkannt wird. Nutzung auf eigene
> Verantwortung.

---

## Hintergrund: das Protokoll

Renault/Dacia-Sensoren (auch solche von Schrader-Fertigung) sprechen das
FSK-Protokoll, das `rtl_433` als **Renault** bezeichnet. Das Telegramm hat
9 Byte:

| Byte  | Inhalt                                             |
|-------|----------------------------------------------------|
| b0    | Bits 7..2 = Flags, Bits 1..0 = Druck (High-Bits)   |
| b1    | Druck (Low-Byte); Druck = Rohwert × 0,75 kPa       |
| b2    | Temperatur = Byte − 30 (°C)                         |
| b3–b5 | 24-bit Sensor-ID (little-endian)                   |
| b6–b7 | fix `0xFF 0xFF`                                     |
| b8    | CRC-8 (Polynom `0x07`, Init `0x00`) über b0..b7    |

**Stolperfalle:** `rtl_433` zeigt die Flags in **Hexadezimal** an. Ein Sensor,
der `flags : 30` meldet, sendet also `0x30` – nicht dezimal 30. Falsche Flags
sind der häufigste Grund, warum das Fahrzeug ein sonst korrektes Paket verwirft.

## Variante 1: HackRF und PC

### Was das Python-Programm kann

- Erzeugt gültige Renault-TPMS-Telegramme (FSK, Manchester, CRC-8) – dasselbe
  Format, das `rtl_433` als `tpms_renault` dekodiert.
- Grafische Oberfläche für alle vier Räder: Sensor-ID, Druck, Temperatur.
- Einstellbar: Frequenz, FSK-Hub, Flags, Sendeleistung, Wiederholungen,
  Manchester-Polarität.
- **Dauersenden** per Schleife mit Stopp-Knopf.
- Schreibt die Signale als `.cs8`-Dateien und sendet sie über `hackrf_transfer`.

### Hardware

- **HackRF One** (zum Senden)
- 433-MHz-Antenne (oder ein 17,3 cm langer Draht als Viertelwellen-Antenne)
- Optional: ein **RTL-SDR-Stick** zum Empfangen/Prüfen (dringend empfohlen)

### Installation

```bash
pip install -r requirements.txt
```

`tkinter` ist bei den meisten Python-Installationen dabei
(unter Debian/Ubuntu: `sudo apt install python3-tk`).

Zum Senden werden die **HackRF-Tools** benötigt (`hackrf_transfer`):

- Linux: `sudo apt install hackrf`
- macOS: `brew install hackrf`
- Windows: im Paket **PothosSDR** enthalten

Unter Windows ggf. oben im Skript den Pfad `HACKRF_BIN` auf den
PothosSDR-`bin`-Ordner anpassen.

### Bedienung

```bash
python tpms_renault_gui.py
```

1. Pro Rad **Sensor-ID**, **Druck** (kPa) und **Temperatur** (°C) eintragen.
2. **Paket-Vorschau** zeigt die Hex-Telegramme.
3. **Nur Datei(en)** schreibt die `.cs8`, **Senden** feuert den HackRF.
4. Für Dauerbetrieb das Häkchen **Dauersenden** setzen.

### Die eigenen Sensor-IDs herausfinden

Zwei Wege:

- **Diagnose:** mit DDT4All die `TPMS_WHEEL_ID`-Werte auslesen.
- **Funk:** mit RTL-SDR und `rtl_433` live mitschneiden, während am Reifen
  kurz Luft abgelassen wird:

  ```bash
  rtl_433 -f 433.92M -R 90
  ```

### Vor dem Einsatz am Auto: Loopback prüfen

Der sicherste Test – ganz ohne Fahrzeug. Die erzeugte Datei direkt in
`rtl_433` einlesen:

```bash
rtl_433 -r tpms_vorne_links.cs8 -s 2000000 -R 90
```

Erscheint `model : Renault … id : <deine ID>`, stimmt das Signal. Noch besser
mit einem zweiten SDR: HackRF senden lassen und parallel mit dem RTL-SDR
empfangen – dann siehst du, was wirklich auf der Luft ankommt.

### Fehlersuche

| Symptom | Ursache / Lösung |
|---|---|
| `hackrf_transfer nicht gefunden` | PothosSDR-`bin` in den PATH oder `HACKRF_BIN` im Skript setzen |
| `hackrf_transfer` Exit 1 / „resource busy" | HackRF ab- und wieder anstecken; andere SDR-Programme schließen |
| `rtl_433 -r` dekodiert nichts | Samplerate fehlt – `-s 2000000` angeben |
| Auto reagiert nicht | Flags prüfen (Hex!), Antenne/Nähe/Leistung, Signal per Loopback gegenchecken |

## Variante 2: ESP32 und CC1101

Läuft ohne PC und ohne HackRF. Die Firmware liegt als PlatformIO-Projekt in
[`esp32_cc1101_tpms_web/`](esp32_cc1101_tpms_web).

### Was die Firmware kann

- Sendet nacheinander die Telegramme aller vier Räder auf 433,92 MHz.
- Sensor-ID, Druck und Temperatur sind pro Rad einstellbar, dazu Flags und
  Sendeintervall.
- Einstellung über Weboberfläche oder seriellen Monitor. Die Werte bleiben im
  Flash gespeichert.
- Updates über WLAN (ArduinoOTA).
- Die LED an GPIO 2 leuchtet beim Senden auf.

### Bauteile

- ESP32-Board mit ESP32-WROOM-32, 38 Pins
- CC1101-Modul **E07-M1101D** (433 MHz) mit Antenne
- Kondensatoren: 100 nF (Keramik) und 100 µF (Elko, 16 V)
- Für die Platine: zwei Buchsenleisten 1×19 und eine 2×4, Raster 2,54 mm

### Verdrahtung

| CC1101 (E07-M1101D) | ESP32 |
|---|---|
| 1 GND | GND |
| 2 VCC | 3V3 |
| 3 GDO0 | GPIO 4 |
| 4 CSN | GPIO 5 |
| 5 SCK | GPIO 18 |
| 6 MOSI | GPIO 23 |
| 7 MISO/GDO1 | GPIO 19 |
| 8 GDO2 | frei |

Beide Kondensatoren kommen direkt am Modul zwischen VCC und GND.

> ⚠️ Das CC1101 verträgt höchstens 3,6 V. **Nicht an 5 V anschließen.**

### Flashen

Mit [PlatformIO](https://platformio.org) in VS Code den Ordner
`esp32_cc1101_tpms_web` öffnen und hochladen, oder im Terminal:

```bash
cd esp32_cc1101_tpms_web
pio run -t upload
pio device monitor
```

Beim Start muss im seriellen Monitor `CC1101 erkannt` stehen.

### Einrichten

1. Ohne gespeichertes WLAN öffnet der ESP32 den Access Point `TPMS-Setup`.
   Das Passwort steht als `AP_PASS` in `main.cpp` und wird beim Start im
   seriellen Monitor angezeigt. Vor dem Flashen ein eigenes eintragen.
2. Mit dem Access Point verbinden und die Adresse aus dem seriellen Monitor
   öffnen (normalerweise `http://192.168.4.1`).
3. Die vier Sensor-IDs des eigenen Fahrzeugs, Druck und Temperatur eintragen
   und speichern. Optional das eigene WLAN hinterlegen.

Die Weboberfläche und die WLAN-Updates haben keinen Passwortschutz. Den ESP32
deshalb nur im eigenen Netz betreiben.

### Befehle im seriellen Monitor (115200 Baud)

| Befehl | Wirkung |
|---|---|
| `zeige` | aktuelle Einstellungen und Hilfe |
| `id <1-4> <hex>` | Sensor-ID setzen |
| `druck <1-4> <kPa>` | Druck setzen |
| `temp <1-4> <°C>` | Temperatur setzen |
| `flags <hex>` | Flags setzen, z. B. `0x30` |
| `intervall <ms>` | Pause zwischen zwei Sendezyklen |
| `invert` | Polarität umschalten |
| `wlan <ssid> <passwort>` | WLAN speichern und neu starten |
| `reset` | Standardwerte wiederherstellen |
| `neustart` | ESP32 neu starten |

Räder: 1 vorne links, 2 vorne rechts, 3 hinten links, 4 hinten rechts.

### Prüfen

Mit einem RTL-SDR-Stick mithören, ganz ohne Fahrzeug:

```bash
rtl_433 -f 433.92M -R 90
```

| Symptom | Ursache / Lösung |
|---|---|
| `CC1101 NICHT erkannt` | Verdrahtung und 3,3 V prüfen, MISO und MOSI nicht vertauschen |
| LED leuchtet dauerhaft | Verbindung GDO0 – GPIO 4 prüfen |
| `rtl_433` zeigt nichts | Antenne prüfen, mit `invert` die Polarität umschalten |

## Platine

Das KiCad-Projekt (ab Version 7) liegt in [`ESP32_CC1101/`](ESP32_CC1101),
der Schaltplan auch als [PDF](ESP32_CC1101/Schaltplan.pdf).

- 51 × 52 mm, zweilagig, Masseflächen auf beiden Seiten
- ESP32 und CC1101 werden gesteckt, nicht eingelötet
- Zwei Lochreihen für ESP32-Boards mit 22,86 mm oder 25,4 mm Reihenabstand.
  Nur die passende bestücken.
- Gerber-Dateien zum Bestellen:
  [`Gerber_Bestellung.zip`](ESP32_CC1101/Gerber_Bestellung.zip)

> **Stand:** Rev 1, noch nicht gefertigt und getestet. Vor dem Bestellen den
> Aufdruck des eigenen ESP32-Boards mit dem Schaltplan vergleichen und die
> Platine 1:1 ausdrucken, um die Module aufzulegen.

## Haftungsausschluss

Dieses Projekt dient dem Lernen über Funkprotokolle und dem Betrieb am eigenen
Fahrzeug. Der Autor übernimmt keine Haftung. Reifendruck-Überwachung ist ein
Sicherheitssystem – manipuliere es nicht in einer Weise, die dich oder andere
im Straßenverkehr gefährdet.

## Lizenz

MIT – siehe [LICENSE](LICENSE).
