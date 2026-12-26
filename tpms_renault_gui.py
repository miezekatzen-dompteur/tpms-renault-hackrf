#!/usr/bin/env python3
"""
Renault / Dacia TPMS-Emulator  -  GUI (Tkinter)
===============================================
Erzeugt Renault-TPMS-Telegramme (rtl_433 'tpms_renault'), baut das
FSK/Manchester-IQ-Signal und sendet es per hackrf_transfer.

NUR fuer das EIGENE Fahrzeug bzw. im geschirmten Aufbau verwenden.
433-MHz-Dauersenden ist nicht zugelassen; HackRF ist kein geprueftes Funkgeraet.

Start:  python3 tpms_renault_gui.py
Abhaengigkeiten: numpy, tkinter (bei Python meist dabei), hackrf-tools zum Senden.
"""

import os

# ---- PothosSDR-Pfad: hier bei Bedarf anpassen ------------------------------
# Ordner, in dem hackrf_transfer.exe liegt. Wird zum PATH hinzugefuegt,
# damit das Skript das Tool auch aus PyCharm heraus findet.
HACKRF_BIN = r"C:\Program Files\PothosSDR\bin"
if os.path.isdir(HACKRF_BIN) and HACKRF_BIN not in os.environ.get("PATH", ""):
    os.environ["PATH"] = HACKRF_BIN + os.pathsep + os.environ.get("PATH", "")

import queue
import shutil
import subprocess
import threading
import numpy as np
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

# ---- feste Grundparameter --------------------------------------------------
FS      = 2_000_000        # HackRF-Samplerate [Hz]
CHIP_US = 52               # Chip-/Halbbit-Laenge [us]


# ---- Signal-/Protokoll-Logik ----------------------------------------------
def crc8(data, poly=0x07, init=0x00):
    crc = init
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ poly) & 0xff if (crc & 0x80) else (crc << 1) & 0xff
    return crc


def build_packet(sensor_id, pressure_kpa, temp_c, flags=0x0c):
    p_raw = int(round(pressure_kpa / 0.75)) & 0x3ff      # 10 bit, 0.75 kPa/LSB
    b0 = ((flags & 0x3f) << 2) | ((p_raw >> 8) & 0x03)
    b1 = p_raw & 0xff
    b2 = (temp_c + 30) & 0xff
    b3 =  sensor_id        & 0xff
    b4 = (sensor_id >> 8)  & 0xff
    b5 = (sensor_id >> 16) & 0xff
    data = [b0, b1, b2, b3, b4, b5, 0xff, 0xff]
    data.append(crc8(data))
    return data


def bytes_to_bits(data):
    return [(byte >> i) & 1 for byte in data for i in range(7, -1, -1)]


def manchester(bits, invert=False):
    out = []
    for bit in bits:
        out += [1, 0] if (bit ^ invert) else [0, 1]
    return out


def build_chips(packet, invert=False):
    pre = bytes_to_bits([0x55, 0x55, 0x55, 0x56])        # Preambel roh
    return pre + manchester(bytes_to_bits(packet), invert)


def fsk_iq(chips, dev_hz):
    spc   = int(round(CHIP_US * 1e-6 * FS))
    freqs = np.where(np.repeat(chips, spc) == 1, dev_hz, -dev_hz).astype(np.float64)
    phase = 2 * np.pi * np.cumsum(freqs) / FS
    return np.exp(1j * phase)


def to_cs8(iq):
    out = np.empty(iq.size * 2, dtype=np.int8)
    out[0::2] = np.clip(np.round(iq.real * 100), -127, 127).astype(np.int8)
    out[1::2] = np.clip(np.round(iq.imag * 100), -127, 127).astype(np.int8)
    return out.tobytes()


def make_signal(packet, dev_hz, invert, repeat, gap_ms):
    burst = fsk_iq(build_chips(packet, invert), dev_hz)
    gap   = np.zeros(int(gap_ms * 1e-3 * FS), dtype=complex)
    return np.concatenate([np.concatenate([burst, gap]) for _ in range(repeat)])


# ---- GUI -------------------------------------------------------------------
WHEELS = ["Vorne links", "Vorne rechts", "Hinten links", "Hinten rechts"]


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Renault / Dacia TPMS-Emulator (HackRF)")
        self.resizable(False, False)
        self.log_q = queue.Queue()
        self.busy = False
        self.stop_event = threading.Event()
        self._build()
        self.after(100, self._drain_log)

    # --- Aufbau ---
    def _build(self):
        pad = dict(padx=6, pady=3)

        # Radtabelle
        wf = ttk.LabelFrame(self, text="Raeder (ID 24-bit hex, Druck kPa, Temp C)")
        wf.grid(row=0, column=0, columnspan=4, sticky="we", padx=8, pady=6)
        ttk.Label(wf, text="Senden").grid(row=0, column=0, **pad)
        ttk.Label(wf, text="Position").grid(row=0, column=1, **pad)
        ttk.Label(wf, text="Sensor-ID").grid(row=0, column=2, **pad)
        ttk.Label(wf, text="Druck").grid(row=0, column=3, **pad)
        ttk.Label(wf, text="Temp").grid(row=0, column=4, **pad)

        self.rows = []
        defaults = ["0xb1c2e9", "0xb1c3b1", "0xb1c2c6", "0xb1c3b5"]
        for i, name in enumerate(WHEELS):
            on = tk.BooleanVar(value=True)
            idv = tk.StringVar(value=defaults[i])
            pv  = tk.StringVar(value="240")
            tv  = tk.StringVar(value="15")
            ttk.Checkbutton(wf, variable=on).grid(row=i + 1, column=0, **pad)
            ttk.Label(wf, text=name).grid(row=i + 1, column=1, sticky="w", **pad)
            ttk.Entry(wf, textvariable=idv, width=12).grid(row=i + 1, column=2, **pad)
            ttk.Entry(wf, textvariable=pv, width=7).grid(row=i + 1, column=3, **pad)
            ttk.Entry(wf, textvariable=tv, width=5).grid(row=i + 1, column=4, **pad)
            self.rows.append((on, idv, pv, tv))

        # Globale Einstellungen
        sf = ttk.LabelFrame(self, text="Einstellungen")
        sf.grid(row=1, column=0, columnspan=4, sticky="we", padx=8, pady=6)
        self.freq   = tk.StringVar(value="433920000")
        self.dev    = tk.StringVar(value="40000")
        self.gain   = tk.IntVar(value=20)
        self.repeat = tk.IntVar(value=6)
        self.gap    = tk.StringVar(value="40")
        self.flags  = tk.StringVar(value="0x30")
        self.invert = tk.BooleanVar(value=False)
        self.loop   = tk.BooleanVar(value=False)

        def field(col, label, var, w=10):
            c = col * 2
            ttk.Label(sf, text=label).grid(row=0 if col < 3 else 1,
                                           column=(c % 6), sticky="e", **pad)
            ttk.Entry(sf, textvariable=var, width=w).grid(
                row=0 if col < 3 else 1, column=(c % 6) + 1, **pad)

        field(0, "Frequenz [Hz]", self.freq)
        field(1, "FSK-Hub [Hz]", self.dev)
        field(2, "Flags", self.flags, 6)
        field(3, "TX-Gain 0..47", self.gain, 6)
        field(4, "Wiederh.", self.repeat, 6)
        field(5, "Pause [ms]", self.gap, 6)
        ttk.Checkbutton(sf, text="Manchester invertieren",
                        variable=self.invert).grid(row=2, column=0, columnspan=2,
                                                    sticky="w", **pad)
        ttk.Checkbutton(sf, text="Dauersenden (Schleife)",
                        variable=self.loop).grid(row=2, column=2, columnspan=3,
                                                 sticky="w", **pad)

        # Buttons
        bf = ttk.Frame(self)
        bf.grid(row=2, column=0, columnspan=4, sticky="we", padx=8, pady=4)
        ttk.Button(bf, text="Paket-Vorschau", command=self.preview).pack(side="left", padx=4)
        ttk.Button(bf, text="Nur Datei(en)", command=lambda: self.run(tx=False)).pack(side="left", padx=4)
        self.tx_btn = ttk.Button(bf, text="Senden", command=self.on_tx)
        self.tx_btn.pack(side="left", padx=4)
        ttk.Button(bf, text="Ausgabeordner", command=self.choose_dir).pack(side="left", padx=4)

        # Log
        self.outdir = os.getcwd()
        self.log = tk.Text(self, height=12, width=74, state="disabled", font=("TkFixedFont", 9))
        self.log.grid(row=3, column=0, columnspan=4, padx=8, pady=6)
        self._log(f"Ausgabeordner: {self.outdir}")
        if not shutil.which("hackrf_transfer"):
            self._log("Hinweis: 'hackrf_transfer' nicht gefunden - Senden deaktiviert, "
                      "Dateien gehen aber. (hackrf-tools installieren)")

    # --- Helfer ---
    def choose_dir(self):
        d = filedialog.askdirectory(initialdir=self.outdir)
        if d:
            self.outdir = d
            self._log(f"Ausgabeordner: {d}")

    def _log(self, msg):
        self.log_q.put(msg)

    def _drain_log(self):
        while not self.log_q.empty():
            self.log.configure(state="normal")
            self.log.insert("end", self.log_q.get() + "\n")
            self.log.see("end")
            self.log.configure(state="disabled")
        self.after(100, self._drain_log)

    def _collect(self):
        """Liest aktive Radzeilen aus; gibt Liste (name, packet) oder wirft ValueError."""
        items = []
        for name, (on, idv, pv, tv) in zip(WHEELS, self.rows):
            if not on.get():
                continue
            sid = int(idv.get(), 0)
            pkt = build_packet(sid, float(pv.get()), int(float(tv.get())),
                               int(self.flags.get(), 0))
            items.append((name, pkt))
        if not items:
            raise ValueError("Kein Rad ausgewaehlt.")
        return items

    def preview(self):
        try:
            for name, pkt in self._collect():
                self._log(f"{name:14s}: " + " ".join(f"{b:02x}" for b in pkt))
        except ValueError as e:
            messagebox.showerror("Fehler", str(e))

    def on_tx(self):
        # Waehrend Dauersenden laeuft, wird der Knopf zum Stopp-Knopf.
        if self.busy:
            self.stop_event.set()
            self._log("Stoppe nach aktuellem Durchlauf...")
            return
        self.run(tx=True)

    def run(self, tx):
        if self.busy:
            return
        if tx and not shutil.which("hackrf_transfer"):
            messagebox.showerror("Fehler", "hackrf_transfer nicht gefunden.")
            return
        try:
            items = self._collect()
            params = (int(self.dev.get()), self.invert.get(), int(self.repeat.get()),
                      float(self.gap.get()), self.freq.get(), self.gain.get())
        except ValueError as e:
            messagebox.showerror("Fehler", f"Ungueltige Eingabe: {e}")
            return
        loop = tx and self.loop.get()
        self.busy = True
        self.stop_event.clear()
        if loop:
            self.tx_btn.configure(text="Stopp")
        else:
            self.tx_btn.configure(state="disabled")
        threading.Thread(target=self._worker, args=(items, params, tx, loop),
                         daemon=True).start()

    def _worker(self, items, params, tx, loop):
        dev, invert, repeat, gap, freq, gain = params
        try:
            # Dateien einmal erzeugen
            files = []
            for name, pkt in items:
                sig = make_signal(pkt, dev, invert, repeat, gap)
                fn = os.path.join(self.outdir,
                                  f"tpms_{name.replace(' ', '_').lower()}.cs8")
                with open(fn, "wb") as f:
                    f.write(to_cs8(sig))
                self._log(f"{name}: {sig.size} Samples -> {os.path.basename(fn)}")
                files.append((name, fn))

            if not tx:
                self._log("Dateien geschrieben.")
                return

            runs = 0
            first = True
            while first or (loop and not self.stop_event.is_set()):
                first = False
                for name, fn in files:
                    if self.stop_event.is_set():
                        break
                    cmd = ["hackrf_transfer", "-t", fn, "-f", str(freq),
                           "-s", str(FS), "-x", str(gain), "-a", "1"]
                    if runs == 0:
                        self._log("TX: " + " ".join(cmd))
                    res = subprocess.run(cmd, capture_output=True, text=True)
                    if res.returncode != 0:
                        msg = (res.stderr or res.stdout or "").strip()
                        self._log("hackrf_transfer meldet: " + msg[-400:])
                        raise RuntimeError("hackrf_transfer Exit " + str(res.returncode))
                runs += 1
            self._log(f"Gestoppt nach {runs} Durchlauf/Durchlaeufen." if loop
                      else "Fertig.")
        except Exception as e:
            self._log(f"Fehler: {e}")
        finally:
            self.busy = False
            self.stop_event.clear()
            self.tx_btn.configure(state="normal", text="Senden")


if __name__ == "__main__":
    App().mainloop()
