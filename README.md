# TPMS Renault/Dacia Emulator (HackRF)

Ein kleines Python-Tool mit grafischer Oberfläche, das die Reifendruck-Sensoren
(TPMS) von Renault- und Dacia-Fahrzeugen nachbildet. Es erzeugt die
passenden Funktelegramme als IQ-Datei und sendet sie per **HackRF One**.

Entwickelt und erfolgreich getestet an einem **Dacia Dokker (2016)**.

> ⚠️ **Nur für das eigene Fahrzeug bzw. den geschirmten Laboraufbau.**
> 433-MHz-Dauersenden ist nicht zugelassen, und der HackRF ist kein
> geprüftes Funkgerät. Als Dauerlösung im Fahrbetrieb ungeeignet, da ein
> echter Druckverlust dann nicht mehr erkannt wird. Nutzung auf eigene
> Verantwortung.

---

## Was es kann

- Erzeugt gültige Renault-TPMS-Telegramme (FSK, Manchester, CRC-8) – dasselbe
  Format, das `rtl_433` als `tpms_renault` dekodiert.
- Grafische Oberfläche für alle vier Räder: Sensor-ID, Druck, Temperatur.
- Einstellbar: Frequenz, FSK-Hub, Flags, Sendeleistung, Wiederholungen,
  Manchester-Polarität.
- **Dauersenden** per Schleife mit Stopp-Knopf.
- Schreibt die Signale als `.cs8`-Dateien und sendet sie über `hackrf_transfer`.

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

## Hardware

- **HackRF One** (zum Senden)
- 433-MHz-Antenne (oder ein 17,3 cm langer Draht als Viertelwellen-Antenne)
- Optional: ein **RTL-SDR-Stick** zum Empfangen/Prüfen (dringend empfohlen)

## Installation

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

## Bedienung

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

## Fehlersuche

| Symptom | Ursache / Lösung |
|---|---|
| `hackrf_transfer nicht gefunden` | PothosSDR-`bin` in den PATH oder `HACKRF_BIN` im Skript setzen |
| `hackrf_transfer` Exit 1 / „resource busy" | HackRF ab- und wieder anstecken; andere SDR-Programme schließen |
| `rtl_433 -r` dekodiert nichts | Samplerate fehlt – `-s 2000000` angeben |
| Auto reagiert nicht | Flags prüfen (Hex!), Antenne/Nähe/Leistung, Signal per Loopback gegenchecken |

## Ausblick

Für eine autarke Dauerlösung bietet sich ein **CC1101-Funkmodul** an einem
sparsamen 3,3-V-Board (**Arduino Pro Mini 3,3 V** oder **ESP32**) an – klein
genug für den Radkasten, kein Laptop und kein HackRF nötig.

## Haftungsausschluss

Dieses Projekt dient dem Lernen über Funkprotokolle und dem Betrieb am eigenen
Fahrzeug. Der Autor übernimmt keine Haftung. Reifendruck-Überwachung ist ein
Sicherheitssystem – manipuliere es nicht in einer Weise, die dich oder andere
im Straßenverkehr gefährdet.

## Lizenz

MIT – siehe [LICENSE](LICENSE).
