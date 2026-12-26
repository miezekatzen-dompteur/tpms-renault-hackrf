# Trägerboard ESP32 + CC1101 – PCB mit EasyEDA bauen

Diese Anleitung führt von null bis zur bestellten Platine bei JLCPCB. Das
Board ist ein **Trägerboard**: ESP32-DevKit und CC1101-Modul werden auf
Buchsenleisten gesteckt, dazwischen laufen die paar Signale als Leiterbahnen.
Kein SMD-Löten nötig.

---

## 1. Bauteilliste (BOM)

| Ref | Bauteil | Wert / Typ | Footprint (EasyEDA-Suche) |
|-----|---------|------------|---------------------------|
| U1 | ESP32-DevKit | 30- **oder** 38-polig (dein Board!) | „ESP32-DevKitC" bzw. „ESP32 38PIN" |
| U2 | CC1101-Funkmodul | 433 MHz, 8-polig | „CC1101" |
| D1 | LED | 3 mm, beliebige Farbe | LED-3MM oder LED0805 |
| R1 | Widerstand | 330 Ω | R_AXIAL oder R0805 |
| C1 | Kondensator | 100 nF | C_THT oder C0805 |
| J1 | SMA-Buchse *(optional)* | Antenne | „SMA" |
| J2 | JST-PH 2-polig *(optional)* | Stromversorgung | „JST PH 2" |

Buchsenleisten (female header) für U1 und U2 kommen aus den jeweiligen
Modul-Footprints – du bestückst die Platine später mit Buchsenleisten, in
die du die Module steckst.

> **Antenne:** Die meisten CC1101-Module haben bereits einen eigenen
> Antennenanschluss (u.FL oder Lötpad). Dann brauchst du J1 **nicht** – die
> Antenne kommt direkt ans Modul. J1 nur einplanen, wenn dein Modul keine
> eigene Antenne hat.
>
> **Strom:** Am einfachsten versorgst du den ESP32 über sein eigenes
> USB. J2 nur, wenn du eine Batterie/externe 5 V anschließen willst (dann an
> den 5V-/VIN-Pin des ESP32).

---

## 2. Netzliste (so wird verdrahtet)

| Signal | ESP32 | CC1101 | weitere |
|--------|-------|--------|---------|
| SCK | GPIO18 | SCK | |
| MISO | GPIO19 | SO (MISO) | |
| MOSI | GPIO23 | SI (MOSI) | |
| CSN | GPIO5 | CSN | |
| GDO0 | GPIO4 | GDO0 | |
| LED | GPIO2 | – | → R1 → D1-Anode |
| 3V3 | 3V3 | VCC | → C1 |
| GND | GND | GND | → C1, D1-Kathode, (J1 GND, J2 GND) |
| 5V (opt.) | 5V/VIN | – | ← J2 + |

- **GDO2** am CC1101 bleibt **frei** (nicht verbinden).
- **C1** (100 nF) so nah wie möglich zwischen CC1101-VCC und GND.
- **LED:** GPIO2 → R1 (330 Ω) → LED-Anode; LED-Kathode → GND.

---

## 3. EasyEDA – Schritt für Schritt

### 3.1 Projekt anlegen
1. Auf **easyeda.com** anmelden → **Std Edition** öffnen.
2. **File → New → Project**, Name z. B. `TPMS-Traegerboard`.
3. Es öffnet sich ein leeres Schaltplan-Blatt.

### 3.2 Bauteile platzieren
Für jedes Bauteil: oben in der **Library-Suche** (Lupe) den Suchbegriff aus
der BOM eingeben, Teil auswählen, aufs Blatt klicken.

- **Wichtig bei U1:** Zähle die Pins deines ESP32-Boards (meist **30** oder
  **38**). Nimm den passenden Footprint, sonst passen die Buchsenleisten nicht.
- Bei U2 ein CC1101-Modul mit 8 Pins wählen; prüfe, dass die Pin-Namen
  (VCC, GND, SCK, MISO/SO, MOSI/SI, CSN, GDO0, GDO2) zum Aufdruck deines
  Moduls passen.

### 3.3 Verdrahten
Mit dem **Wire-Werkzeug** (W) die Netze aus der Netzliste oben ziehen:
Pin anklicken, zum Zielpin ziehen, klicken. Tipp: Statt viele Drähte zu
kreuzen, kannst du **Net-Labels** (Taste `N`) vergeben – zwei Pins mit dem
gleichen Label (z. B. `GND`, `SCK`) sind automatisch verbunden. Das hält den
Plan übersichtlich.

Netz für Netz abhaken:
- GPIO18↔SCK, GPIO19↔SO, GPIO23↔SI, GPIO5↔CSN, GPIO4↔GDO0
- GPIO2 → R1 → D1(Anode); D1(Kathode) → GND
- 3V3 → VCC und → C1; GND an alle GND-Pins und C1
- (optional) J1 Signal → CC1101-ANT, J1 GND → GND
- (optional) J2 + → 5V/VIN, J2 − → GND

### 3.4 In PCB umwandeln
1. Oben **Design → Convert Schematic to PCB** (oder das PCB-Symbol).
2. Es erscheint ein Board mit den Bauteilen und dünnen „Ratsnest"-Linien
   (den noch offenen Verbindungen).

### 3.5 Platzieren & Umriss
1. Die zwei Modul-Footprints parallel anordnen (ESP32 und CC1101
   nebeneinander), LED/R/C dazwischen.
2. Board-Umriss (gelbe **BoardOutline**-Ebene) als Rechteck knapp um die
   Bauteile ziehen – z. B. **40 × 60 mm** reichen locker.

### 3.6 Routen
- Für dieses einfache Board: **Route → Auto Router → Run**. Die paar Netze
  verlegt der Autorouter in Sekunden.
- Oder von Hand mit dem **Track-Werkzeug** (Leiterbahnbreite 0,3–0,5 mm, für
  3,3 V/GND ruhig 0,5 mm).

### 3.7 Prüfen
**Design → Design Rule Check (DRC)** laufen lassen – es dürfen am Ende
keine offenen Netze oder Kurzschlüsse gemeldet werden.

---

## 4. Bestellen bei JLCPCB

1. Oben **Fabrication → PCB Fabrication File (Gerber)** → EasyEDA erzeugt die
   Gerber-Dateien und bietet direkt **Order at JLCPCB** an.
2. Auf JLCPCB: Lagenzahl **2**, Maße werden übernommen, Rest auf Standard
   lassen. 5 Platinen kosten meist nur wenige Euro plus Versand.
3. Bestellen – fertig.

Die Platine kommt unbestückt. Du lötest dann die **Buchsenleisten** (und
LED, R, C, ggf. SMA/JST) ein und steckst ESP32 und CC1101 auf.

---

## 5. Danach

Firmware wie gehabt aufspielen (`esp32_cc1101_tpms_web`), per RTL-SDR
gegenchecken (`model: Renault … flags: 30`), dann ab ins Auto. Die
Onboard-LED (GPIO2) blinkt bei jedem gesendeten Paket.
