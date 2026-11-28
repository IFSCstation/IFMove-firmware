#!/usr/bin/env python3
"""
Tkinter RGB LED tester for IFMove (Bluetooth Classic HID Output Report ID 2).
Finds the hidraw device automatically via udev/sysfs.

Usage: sudo python3 test_rgb_gui.py
"""

import tkinter as tk
from tkinter import ttk, messagebox
import os
import glob
import struct
import sys

def find_ifmove_hidraw():
    """Return /dev/hidrawX path for IFMove, or None."""
    for hidraw in glob.glob("/dev/hidraw*"):
        try:
            sys_path = f"/sys/class/hidraw/{os.path.basename(hidraw)}/device/uevent"
            if os.path.exists(sys_path):
                with open(sys_path) as f:
                    data = f.read()
                    if "IFMove" in data or "AuraFarmers" in data:
                        return hidraw
        except Exception:
            pass
    return None


class HidRawDevice:
    def __init__(self, path):
        # Open in blocking mode for write()
        self.fd = os.open(path, os.O_RDWR)
        if self.fd < 0:
            raise OSError(f"Cannot open {path}")
        self.path = path

    def close(self):
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def send_output_report(self, report_id: int, data: bytes):
        """Send Output Report via write() to hidraw.
        
        hidraw expects: [report_id][data...]
        """
        buf = bytes([report_id]) + data
        written = os.write(self.fd, buf)
        if written != len(buf):
            raise IOError(f"Short write: {written}/{len(buf)} bytes")

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


# ──────────────────────────────────────────────
# Tkinter GUI
# ──────────────────────────────────────────────
class RGBApp:
    def __init__(self, root):
        self.root = root
        root.title("IFMove RGB LED Control")
        root.geometry("360x480")
        root.resizable(False, False)

        self.hidraw_path = find_ifmove_hidraw()
        self.dev = None

        # Status
        self.status_var = tk.StringVar(value="Disconnected")
        ttk.Label(root, textvariable=self.status_var, font=("Segoe UI", 10)).pack(pady=8)

        # Connect button
        self.btn_connect = ttk.Button(root, text="Connect", command=self.toggle_connect)
        self.btn_connect.pack(pady=4)

        # Color canvas (preview)
        self.canvas = tk.Canvas(root, width=200, height=120, bg="#000000", highlightthickness=1)
        self.canvas.pack(pady=12)

        # Sliders
        slider_frame = ttk.LabelFrame(root, text="RGB Values (0–255)")
        slider_frame.pack(fill="x", padx=16, pady=8)

        self.r_var = tk.IntVar(value=0)
        self.g_var = tk.IntVar(value=0)
        self.b_var = tk.IntVar(value=0)

        for name, var, color in [("Red", self.r_var, "#ff4444"),
                                 ("Green", self.g_var, "#44ff44"),
                                 ("Blue", self.b_var, "#4444ff")]:
            row = ttk.Frame(slider_frame)
            row.pack(fill="x", padx=8, pady=4)
            ttk.Label(row, text=name, width=6).pack(side="left")
            scale = ttk.Scale(row, from_=0, to=255, variable=var,
                              orient="horizontal", command=self.on_slider)
            scale.pack(side="left", fill="x", expand=True, padx=8)
            ttk.Label(row, textvariable=var, width=4).pack(side="left")

        # Preset buttons
        preset_frame = ttk.LabelFrame(root, text="Presets")
        preset_frame.pack(fill="x", padx=16, pady=8)

        presets = [
            ("Off", (0, 0, 0)),
            ("Red", (255, 0, 0)),
            ("Green", (0, 255, 0)),
            ("Blue", (0, 0, 255)),
            ("White", (255, 255, 255)),
            ("Purple", (128, 0, 128)),
            ("Cyan", (0, 255, 255)),
            ("Yellow", (255, 255, 0)),
            ("Orange", (255, 128, 0)),
            ("Pink", (255, 0, 128)),
        ]

        for i, (label, (r, g, b)) in enumerate(presets):
            row = i // 5
            col = i % 5
            b = ttk.Button(preset_frame, text=label, width=8,
                           command=lambda rgb=(r, g, b): self.set_rgb(*rgb))
            b.grid(row=row, column=col, padx=4, pady=4, sticky="ew")

        for c in range(5):
            preset_frame.columnconfigure(c, weight=1)

        # Hex input
        hex_frame = ttk.Frame(root)
        hex_frame.pack(fill="x", padx=16, pady=8)
        ttk.Label(hex_frame, text="Hex (#RRGGBB):").pack(side="left")
        self.hex_var = tk.StringVar(value="#000000")
        hex_entry = ttk.Entry(hex_frame, textvariable=self.hex_var, width=10)
        hex_entry.pack(side="left", padx=8)
        hex_entry.bind("<Return>", self.on_hex_enter)
        ttk.Button(hex_frame, text="Apply", command=self.apply_hex).pack(side="left")

        # Periodic preview update
        self.update_preview()

    def toggle_connect(self):
        if self.dev:
            self.dev.close()
            self.dev = None
            self.btn_connect.config(text="Connect")
            self.status_var.set("Disconnected")
        else:
            if not self.hidraw_path:
                messagebox.showerror("Error", "IFMove hidraw not found.\nPair/connect the device first.")
                return
            try:
                self.dev = HidRawDevice(self.hidraw_path)
                self.btn_connect.config(text="Disconnect")
                self.status_var.set(f"Connected: {self.hidraw_path}")
                # Test with a quick color flash
                self.dev.send_output_report(2, bytes([64, 0, 0]))  # Dim red
                self.dev.send_output_report(2, bytes([0, 0, 0]))   # Off
            except Exception as e:
                messagebox.showerror("Error", f"Failed to open hidraw:\n{e}")

    def on_slider(self, _=None):
        self.send_current_color()
        self.update_hex_from_sliders()

    def set_rgb(self, r, g, b):
        self.r_var.set(r)
        self.g_var.set(g)
        self.b_var.set(b)
        self.send_current_color()
        self.update_hex_from_sliders()

    def send_current_color(self):
        if not self.dev:
            return
        r = self.r_var.get()
        g = self.g_var.get()
        b = self.b_var.get()
        try:
            # Report ID = 2, payload = 3 bytes (R,G,B)
            self.dev.send_output_report(2, bytes([r, g, b]))
            self.status_var.set(f"Sent: R={r} G={g} B={b}")
        except Exception as e:
            self.status_var.set(f"Send failed: {e}")

    def update_preview(self):
        r = self.r_var.get()
        g = self.g_var.get()
        b = self.b_var.get()
        hex_color = f"#{r:02x}{g:02x}{b:02x}"
        self.canvas.config(bg=hex_color)
        self.root.after(50, self.update_preview)

    def update_hex_from_sliders(self):
        r = self.r_var.get()
        g = self.g_var.get()
        b = self.b_var.get()
        self.hex_var.set(f"#{r:02x}{g:02x}{b:02x}")

    def on_hex_enter(self, event):
        self.apply_hex()

    def apply_hex(self):
        val = self.hex_var.get().strip()
        if val.startswith("#"):
            val = val[1:]
        if len(val) == 6:
            try:
                r = int(val[0:2], 16)
                g = int(val[2:4], 16)
                b = int(val[4:6], 16)
                self.set_rgb(r, g, b)
            except ValueError:
                pass

    def on_close(self):
        if self.dev:
            self.dev.close()
        self.root.destroy()


if __name__ == "__main__":
    if os.geteuid() != 0:
        print("⚠️  Must run as root (sudo) for hidraw access.")
        print("   Or add udev rule: SUBSYSTEM==\"hidraw\", ATTRS{name}==\"IFMove\", MODE=\"0666\"")
        sys.exit(1)

    root = tk.Tk()
    app = RGBApp(root)
    root.protocol("WM_DELETE_WINDOW", app.on_close)
    root.mainloop()