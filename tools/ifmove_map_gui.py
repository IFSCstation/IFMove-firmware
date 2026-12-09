#!/usr/bin/env python3
"""GUI para mapear pinos GPIO -> numero de botao do IFMove.

Reutiliza o output report 2 do HID (o mesmo que antes controlava o LED RGB, que
esta desligado). Cada report enviado tem 4 bytes no hidraw:

    [report_id=2, comando, arg1, arg2]

Comandos (ver src/config.h):
    0x01 SET_GPIO   arg1 = GPIO,          arg2 = botao (1..15)
    0x02 SAVE       grava o mapa no NVS
    0x03 RESET      volta ao mapa padrao
    0x04 SET_INDEX  arg1 = indice,        arg2 = botao (1..15)
    0x05 SET_PULL   arg1 = GPIO,          arg2 = 0 up / 1 down / 2 flutua

O PC precisa de permissao de leitura/escrita no /dev/hidrawX. Se aparecer
"Permission denied", instale a regra udev:

    sudo cp tools/99-ifmove-hidraw.rules /etc/udev/rules.d/
    sudo udevadm control --reload-rules
    sudo udevadm trigger
    # reconecte o IFMove

Uso:
    python3 tools/ifmove_map_gui.py
    python3 tools/ifmove_map_gui.py --path /dev/hidraw1
    python3 tools/ifmove_map_gui.py --pins 14,25,27,26
    python3 tools/ifmove_map_gui.py --list
    python3 tools/ifmove_map_gui.py --set 14=1,25=2,27=3,26=4 --save
"""

import argparse
import errno
import fcntl
import glob
import json
import os
import select
import sys
import time
import tkinter as tk
from tkinter import messagebox, ttk

# ---------------------------------------------------------------------------
# Protocolo (espelha src/config.h)
# ---------------------------------------------------------------------------
REPORT_ID = 2
CMD_SET_GPIO = 0x01
CMD_SAVE = 0x02
CMD_RESET = 0x03
CMD_SET_INDEX = 0x04
CMD_SET_PULL = 0x05
CMD_CAL_START = 0x10
CMD_CAL_STOP = 0x11
CMD_CAL_RESET = 0x12

MAX_BUTTON = 15

PULL_UP, PULL_DOWN, PULL_FLOATING = 0, 1, 2
PULL_VALUES = [
    "Pull-up (ativo baixo)",
    "Pull-down (ativo alto)",
    "Flutuante (resistor externo)",
]

BUTTON_NAMES = {
    1: "1  Cross",
    2: "2  Circle",
    3: "3  Touchpad",
    4: "4  Triangle",
    5: "5  Square",
    6: "6  (B18)",
    7: "7  L1",
    8: "8  R1",
    9: "9  L2",
    10: "10 R2",
    11: "11 Share",
    12: "12 Options",
    13: "13 PS",
    14: "14 L3",
    15: "15 R3",
}
COMBO_VALUES = [BUTTON_NAMES[n] for n in range(1, MAX_BUTTON + 1)]

STATE_FILE = os.path.expanduser("~/.config/ifmove_button_map.json")


def _hidocsoutput_request(size):
    # _IOC(_IOC_WRITE | _IOC_READ, 'H', 0x0B, size)
    return (3 << 30) | (ord("H") << 8) | 0x0B | (size << 16)


def parse_report(report):
    """Extrai botoes, hat e eixos de um input report do hidraw.

    Retorna (buttons, hat, x, y) ou None se o report for invalido.
    x, y sao int16 com sinal (valor processado ou bruto durante calibracao).
    """
    if not report or len(report) < 7:
        return None
    if report[0] == 1:
        offset = 1  # report ID no byte 0
    else:
        offset = 0  # stack nao inclui o report ID
    if len(report) < offset + 7:
        return None
    buttons = report[offset] | (report[offset + 1] << 8)
    hat = report[offset + 2]
    x = report[offset + 3] | (report[offset + 4] << 8)
    y = report[offset + 5] | (report[offset + 6] << 8)
    # Converte para int16 com sinal
    if x & 0x8000:
        x -= 0x10000
    if y & 0x8000:
        y -= 0x10000
    return buttons, hat, x, y


def parse_buttons(report):
    """Compatibilidade: retorna so a mascara de botoes."""
    parsed = parse_report(report)
    return parsed[0] if parsed else None


def find_ifmove():
    """Retorna [(/dev/hidrawN, MAC)] para os dispositivos chamados IFMove."""
    found = []
    for uevent in sorted(glob.glob("/sys/class/hidraw/hidraw*/device/uevent")):
        info = {}
        try:
            with open(uevent, "r", encoding="utf-8") as handle:
                for line in handle:
                    key, _, value = line.strip().partition("=")
                    info[key] = value
        except OSError:
            continue
        if info.get("HID_NAME") != "IFMove":
            continue
        node = "/dev/" + uevent.split("/")[-3]
        found.append((node, info.get("HID_UNIQ", "")))
    return found


class HidDevice:
    def __init__(self, path):
        self.path = path
        # Modo bloqueante para write() (igual aos scripts test_rgb_*.py); as
        # leituras usam select() com timeout zero.
        self.fd = os.open(path, os.O_RDWR)

    def close(self):
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def send(self, cmd, arg1=0, arg2=0):
        buf = bytes([REPORT_ID, cmd & 0xFF, arg1 & 0xFF, arg2 & 0xFF])
        try:
            written = os.write(self.fd, buf)
            if written == len(buf):
                return
            raise OSError(errno.EIO, f"escrita curta ({written}/{len(buf)})")
        except OSError as exc:
            # Alguns drivers Bluetooth nao implementam hid_hw_output_report()
            # via write(); tenta o ioctl HIDIOCSOUTPUT.
            if exc.errno not in (errno.EOPNOTSUPP, errno.EINVAL, errno.ENOSYS):
                raise
            fcntl.ioctl(self.fd, _hidocsoutput_request(len(buf)), buf)

    def set_output(self, gpio, output):
        self.send(CMD_SET_GPIO, gpio, output)

    def set_pull(self, gpio, mode):
        self.send(CMD_SET_PULL, gpio, mode)

    def cal_start(self, axis):
        self.send(CMD_CAL_START, axis, 0)

    def cal_stop(self, axis):
        self.send(CMD_CAL_STOP, axis, 0)

    def cal_reset(self, axis):
        self.send(CMD_CAL_RESET, axis, 0)

    def save(self):
        self.send(CMD_SAVE)

    def reset(self):
        self.send(CMD_RESET)

    def read_latest_report(self):
        """Drena todos os reports pendentes e devolve o mais recente.

        O gamepad envia ~100 reports/s. Ler apenas um por tick acumula atraso
        (a GUI fica cada vez mais longe do estado real); por isso esvaziamos a
        fila do hidraw a cada leitura e usamos so o ultimo estado.
        """
        last = None
        # Limite de seguranca: nunca prende o loop do Tk numa flood.
        for _ in range(256):
            if not select.select([self.fd], [], [], 0.0)[0]:
                break
            try:
                data = os.read(self.fd, 64)
            except (BlockingIOError, InterruptedError):
                break
            if not data:
                break
            last = data
        return last


# ---------------------------------------------------------------------------
# Persistencia local do estado da GUI
# ---------------------------------------------------------------------------
def load_state():
    """Retorna ({gpio: saida}, {gpio: pull}) do arquivo local.

    Aceita o formato antigo {gpio: saida} e o novo
    {"pins": {gpio: {"output": n, "pull": m}}}.
    """
    try:
        with open(STATE_FILE, "r", encoding="utf-8") as handle:
            data = json.load(handle)
    except (OSError, ValueError, TypeError):
        return {}, {}

    outputs, pulls = {}, {}
    try:
        if isinstance(data, dict) and "pins" in data:
            for key, value in data["pins"].items():
                pin = int(key)
                outputs[pin] = int(value.get("output", 1))
                pulls[pin] = int(value.get("pull", PULL_UP))
        elif isinstance(data, dict):  # formato antigo: {gpio: saida}
            for key, value in data.items():
                outputs[int(key)] = int(value)
    except (ValueError, TypeError, AttributeError):
        return {}, {}
    return outputs, pulls


def save_state(mapping, pulls):
    try:
        os.makedirs(os.path.dirname(STATE_FILE), exist_ok=True)
        data = {
            "pins": {
                str(pin): {
                    "output": int(mapping[pin]),
                    "pull": int(pulls.get(pin, PULL_UP)),
                }
                for pin in mapping
            }
        }
        with open(STATE_FILE, "w", encoding="utf-8") as handle:
            json.dump(data, handle, indent=2)
    except OSError:
        pass


def combo_value(output):
    return BUTTON_NAMES.get(output, BUTTON_NAMES[1])


def combo_to_output(value):
    try:
        return int(value.split()[0])
    except (ValueError, IndexError):
        return 1


def pull_value(mode):
    return PULL_VALUES[mode] if 0 <= mode < len(PULL_VALUES) else PULL_VALUES[0]


def combo_to_pull(value):
    try:
        return PULL_VALUES.index(value)
    except ValueError:
        return PULL_UP


# ---------------------------------------------------------------------------
# GUI
# ---------------------------------------------------------------------------
class MapperApp:
    def __init__(self, root, device, device_mac, pins):
        self.root = root
        self.device = device
        self.pins = pins
        self.rows = {}

        saved, saved_pulls = load_state()
        self.mapping = {
            pin: saved.get(pin, (i % MAX_BUTTON) + 1) for i, pin in enumerate(pins)
        }
        self.pulls = {pin: saved_pulls.get(pin, PULL_UP) for pin in pins}

        # Estado de calibracao analogica
        self.cal_active = {0: False, 1: False}  # 0=X, 1=Y
        self.cal_raw = {0: 0, 1: 0}  # valor bruto atual (0..4095)
        self.cal_min = {0: 4095, 1: 4095}
        self.cal_max = {0: 0, 1: 0}

        root.title("IFMove Button Mapper")
        root.resizable(True, True)
        root.geometry("720x640")
        root.minsize(700, 560)

        status = f"Conectado: {device.path}"
        if device_mac:
            status += f"  ({device_mac})"
        tk.Label(root, text=status, anchor="w", fg="#2e7d32").grid(
            row=0, column=0, columnspan=4, sticky="we", padx=10, pady=(10, 4)
        )

        header = tk.Frame(root)
        header.grid(row=1, column=0, columnspan=4, sticky="we", padx=10)
        tk.Label(header, text="Pino fisico", width=12, anchor="w").pack(side="left")
        tk.Label(header, text="Saida", width=16, anchor="w").pack(side="left")
        tk.Label(header, text="Pull / polaridade", width=26, anchor="w").pack(side="left")

        body = tk.Frame(root)
        body.grid(row=2, column=0, columnspan=4, sticky="we", padx=10, pady=(6, 10))

        for pin in pins:
            row = tk.Frame(body)
            row.pack(fill="x", pady=2)

            indicator = tk.Label(row, text="  ", width=3, bg="#dddddd")
            indicator.pack(side="left", padx=(0, 6))

            tk.Label(row, text=f"GPIO {pin}", width=10, anchor="w").pack(side="left")

            var = tk.StringVar(value=combo_value(self.mapping[pin]))
            combo = ttk.Combobox(
                row, textvariable=var, values=COMBO_VALUES, state="readonly", width=15
            )
            combo.pack(side="left")
            combo.bind(
                "<<ComboboxSelected>>", lambda _event, p=pin: self.on_change(p)
            )

            pull_var = tk.StringVar(value=pull_value(self.pulls[pin]))
            pull_combo = ttk.Combobox(
                row, textvariable=pull_var, values=PULL_VALUES,
                state="readonly", width=25,
            )
            pull_combo.pack(side="left", padx=(8, 0))
            pull_combo.bind(
                "<<ComboboxSelected>>", lambda _event, p=pin: self.on_pull_change(p)
            )

            self.rows[pin] = {
                "var": var,
                "pull_var": pull_var,
                "indicator": indicator,
                "default_bg": "#dddddd",
                "pressed": None,
            }

        # ------------------------------------------------------------------
        # Painel de calibracao analogica
        # ------------------------------------------------------------------
        cal_frame = tk.LabelFrame(root, text="Calibracao analogica (joystick)", padx=8, pady=6)
        cal_frame.grid(row=3, column=0, columnspan=4, sticky="we", padx=10, pady=(6, 10))

        tk.Label(cal_frame, text="Eixo", width=10, anchor="w").grid(row=0, column=0, padx=2)
        tk.Label(cal_frame, text="Valor bruto (0-4095)", width=22, anchor="w").grid(row=0, column=1, padx=2)
        tk.Label(cal_frame, text="Min", width=10, anchor="w").grid(row=0, column=2, padx=2)
        tk.Label(cal_frame, text="Max", width=10, anchor="w").grid(row=0, column=3, padx=2)
        tk.Label(cal_frame, text="Acao", width=20, anchor="w").grid(row=0, column=4, padx=2)

        self.cal_labels = {}
        for axis, name in ((0, "X"), (1, "Y")):
            row = axis + 1
            tk.Label(cal_frame, text=f"Eixo {name}", width=10, anchor="w").grid(row=row, column=0, padx=2, pady=2)

            val_lbl = tk.Label(cal_frame, text="--", width=22, anchor="w", bg="#eeeeee", relief="sunken")
            val_lbl.grid(row=row, column=1, padx=2, pady=2)
            min_lbl = tk.Label(cal_frame, text="--", width=10, anchor="w", bg="#eeeeee", relief="sunken")
            min_lbl.grid(row=row, column=2, padx=2, pady=2)
            max_lbl = tk.Label(cal_frame, text="--", width=10, anchor="w", bg="#eeeeee", relief="sunken")
            max_lbl.grid(row=row, column=3, padx=2, pady=2)

            btn_frame = tk.Frame(cal_frame)
            btn_frame.grid(row=row, column=4, padx=2, pady=2)
            tk.Button(btn_frame, text="Iniciar", width=6,
                      command=lambda a=axis: self.cal_start_axis(a)).pack(side="left", padx=1)
            tk.Button(btn_frame, text="Parar", width=6,
                      command=lambda a=axis: self.cal_stop_axis(a)).pack(side="left", padx=1)
            tk.Button(btn_frame, text="Reset", width=6,
                      command=lambda a=axis: self.cal_reset_axis(a)).pack(side="left", padx=1)

            self.cal_labels[axis] = {"val": val_lbl, "min": min_lbl, "max": max_lbl}
            self.update_cal_display(axis)

        self.cal_status = tk.Label(cal_frame, text="Empurre o joystick em todas as direcoes durante a calibracao.",
                                   anchor="w", fg="#666666")
        self.cal_status.grid(row=3, column=0, columnspan=5, sticky="we", padx=2, pady=(4, 0))

        tk.Button(cal_frame, text="Salvar calibracao (NVS)", command=self.save_cal,
                  bg="#2e7d32", fg="white").grid(row=4, column=0, columnspan=5, pady=(6, 2))

        self.last_mask = None

        actions = tk.Frame(root)
        actions.grid(row=4, column=0, columnspan=4, sticky="we", padx=10, pady=(6, 10))

        tk.Button(actions, text="Aplicar todos", command=self.apply_all).pack(side="left")
        tk.Button(actions, text="Salvar no dispositivo", command=self.save_device).pack(
            side="left", padx=6
        )
        tk.Button(actions, text="Restaurar padrao", command=self.reset_defaults).pack(
            side="left"
        )
        tk.Button(actions, text="Exportar C", command=self.export_c).pack(
            side="left", padx=6
        )

        self.log = tk.Text(root, height=12, width=70, state="disabled", bg="#f6f6f6")
        self.log.grid(row=5, column=0, columnspan=4, sticky="nsew", padx=10, pady=(6, 10))

        # Faz a linha do log ocupar espaco extra vertical quando a janela for
        # esticada.
        root.grid_rowconfigure(5, weight=1)
        root.grid_columnconfigure(0, weight=1)

        self.info("Pressione um botao para ver qual pino esta ativo.")
        self.info("Altere a saida e observe o controle no host.")

        self.poll_input()

    def info(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", time.strftime("%H:%M:%S ") + text + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def on_change(self, pin):
        output = combo_to_output(self.rows[pin]["var"].get())
        self.mapping[pin] = output
        self.last_mask = None  # forca recalculo do destaque ao vivo
        save_state(self.mapping, self.pulls)
        try:
            self.device.set_output(pin, output)
            self.info(f"GPIO {pin} -> botao {output}")
        except OSError as exc:
            self.info(f"Falha ao enviar GPIO {pin}: {exc}")

        duplicated = sorted(
            {
                value
                for value in self.mapping.values()
                if list(self.mapping.values()).count(value) > 1
            }
        )
        if duplicated:
            self.info(
                "Aviso: botao(oes) "
                + ", ".join(str(v) for v in duplicated)
                + " em mais de um pino (dificulta identificar o pino)"
            )

    def on_pull_change(self, pin):
        mode = combo_to_pull(self.rows[pin]["pull_var"].get())
        self.pulls[pin] = mode
        self.last_mask = None  # polaridade mudou: recalcula o destaque
        save_state(self.mapping, self.pulls)
        try:
            self.device.set_pull(pin, mode)
            self.info(f"GPIO {pin}: pull -> {PULL_VALUES[mode]}")
        except OSError as exc:
            self.info(f"Falha ao mudar pull do GPIO {pin}: {exc}")

    def apply_all(self):
        for pin in self.pins:
            self.on_change(pin)
            self.on_pull_change(pin)

    def save_device(self):
        try:
            self.device.save()
            self.info("Mapa gravado no NVS do dispositivo")
        except OSError as exc:
            self.info(f"Falha ao salvar no dispositivo: {exc}")

    def reset_defaults(self):
        self.mapping = {pin: (i % MAX_BUTTON) + 1 for i, pin in enumerate(self.pins)}
        self.pulls = {pin: PULL_UP for pin in self.pins}
        for pin, row in self.rows.items():
            row["var"].set(combo_value(self.mapping[pin]))
            row["pull_var"].set(pull_value(self.pulls[pin]))
        self.last_mask = None
        save_state(self.mapping, self.pulls)
        try:
            # Envia o mapa padrao e grava no NVS, para valer tambem apos reboot.
            for pin in self.pins:
                self.device.set_output(pin, self.mapping[pin])
                self.device.set_pull(pin, self.pulls[pin])
            self.device.save()
            self.info("Mapa padrao aplicado e gravado no dispositivo")
        except OSError as exc:
            self.info(f"Falha ao restaurar: {exc}")

    # ------------------------------------------------------------------
    # Calibracao analogica
    # ------------------------------------------------------------------
    def cal_start_axis(self, axis):
        try:
            self.device.cal_start(axis)
            self.cal_active[axis] = True
            self.cal_min[axis] = 4095
            self.cal_max[axis] = 0
            name = "X" if axis == 0 else "Y"
            self.info(f"Calibracao iniciada: eixo {name}. Mexa o joystick.")
            self.cal_status.configure(text=f"Eixo {name}: mexa o joystick em todas as direcoes.")
        except OSError as exc:
            self.info(f"Falha ao iniciar calibracao eixo {axis}: {exc}")

    def cal_stop_axis(self, axis):
        try:
            self.device.cal_stop(axis)
            self.cal_active[axis] = False
            name = "X" if axis == 0 else "Y"
            self.info(f"Calibracao parada: eixo {name} (min={self.cal_min[axis]}, max={self.cal_max[axis]})")
            self.cal_status.configure(text=f"Eixo {name} calibrado. Clique em Salvar para gravar no NVS.")
        except OSError as exc:
            self.info(f"Falha ao parar calibracao eixo {axis}: {exc}")

    def cal_reset_axis(self, axis):
        self.cal_min[axis] = 4095
        self.cal_max[axis] = 0
        self.cal_raw[axis] = 0
        name = "X" if axis == 0 else "Y"
        try:
            self.device.cal_reset(axis)
            self.info(f"Calibracao resetada: eixo {name}")
        except OSError as exc:
            self.info(f"Falha ao resetar calibracao eixo {axis}: {exc}")

    def save_cal(self):
        try:
            self.device.save()
            self.info("Calibracao gravada no NVS do dispositivo")
            self.cal_status.configure(text="Calibracao salva no NVS (valera apos reboot).")
        except OSError as exc:
            self.info(f"Falha ao salvar calibracao: {exc}")

    def export_c(self):
        pull_const = {
            PULL_UP: "BTN_PULL_UP",
            PULL_DOWN: "BTN_PULL_DOWN",
            PULL_FLOATING: "BTN_PULL_FLOATING",
        }
        lines = ["static button_cfg_t s_buttons[] = {"]
        for pin in self.pins:
            active_low = self.pulls[pin] != PULL_DOWN
            lines.append(
                "    {.gpio = GPIO_NUM_%d, .button = %d, .active_low = %s, .pull = %s},"
                % (
                    pin,
                    self.mapping[pin],
                    "true" if active_low else "false",
                    pull_const[self.pulls[pin]],
                )
            )
        lines.append("};")
        snippet = "\n".join(lines)

        window = tk.Toplevel(self.root)
        window.title("Mapa para o firmware")
        text = tk.Text(window, height=len(lines) + 2, width=60)
        text.insert("1.0", snippet)
        text.configure(state="disabled")
        text.pack(padx=10, pady=10)

        def copy():
            self.root.clipboard_clear()
            self.root.clipboard_append(snippet)
            self.info("Mapa copiado para a area de transferencia")

        tk.Button(window, text="Copiar", command=copy).pack(pady=(0, 10))

    def poll_input(self):
        try:
            data = self.device.read_latest_report()
        except OSError:
            data = None

        if data:
            parsed = parse_report(data)
            if parsed:
                buttons, hat, x, y = parsed

                # So mexe nos widgets de botoes quando o estado realmente muda.
                if buttons != self.last_mask:
                    self.last_mask = buttons
                    self.update_indicators(buttons)

                # Atualiza valores brutos durante calibracao
                for axis, val in ((0, x), (1, y)):
                    if self.cal_active[axis]:
                        self.cal_raw[axis] = val & 0xFFFF  # raw 0..4095
                        if val < self.cal_min[axis]:
                            self.cal_min[axis] = val
                        if val > self.cal_max[axis]:
                            self.cal_max[axis] = val
                        self.update_cal_display(axis)

        self.root.after(10, self.poll_input)

    def update_cal_display(self, axis):
        lbls = self.cal_labels[axis]
        raw = self.cal_raw[axis]
        lbls["val"].configure(text=str(raw))
        lbls["min"].configure(text=str(self.cal_min[axis]))
        lbls["max"].configure(text=str(self.cal_max[axis]))
        if self.cal_active[axis]:
            lbls["val"].configure(bg="#fff3cd")  # amarelo claro enquanto calibrando
        else:
            lbls["val"].configure(bg="#eeeeee")

    def update_indicators(self, mask):
        for pin, row in self.rows.items():
            output = combo_to_output(row["var"].get())
            pressed = bool(0 < output <= MAX_BUTTON and (mask & (1 << (output - 1))))
            if pressed == row["pressed"]:
                continue
            row["pressed"] = pressed
            row["indicator"].configure(
                bg="#2e7d32" if pressed else row["default_bg"],
                text="ON" if pressed else "  ",
                fg="white",
            )


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
def parse_pins(text):
    return [int(part) for part in text.split(",") if part.strip()]


def parse_set(text):
    mapping = {}
    for part in text.split(","):
        if not part.strip():
            continue
        gpio, _, output = part.partition("=")
        mapping[int(gpio)] = int(output)
    return mapping


def main():
    parser = argparse.ArgumentParser(description="Mapa GPIO->botao do IFMove (HID)")
    parser.add_argument("--path", help="hidraw explicito, ex: /dev/hidraw1")
    parser.add_argument("--pins", default="14,25,27,26", help="GPIOs da GUI")
    parser.add_argument("--list", action="store_true", help="lista dispositivos e sai")
    parser.add_argument("--set", help="envia mapa sem GUI: 14=1,25=2,...")
    parser.add_argument(
        "--pull",
        help="pulls sem GUI: 14=0,25=1,... (0 pull-up, 1 pull-down, 2 flutuante)",
    )
    parser.add_argument("--save", action="store_true", help="grava no NVS ao final")
    parser.add_argument("--reset", action="store_true", help="restaura o padrao")
    args = parser.parse_args()

    md = find_ifmove()
    if args.list:
        if not md:
            print("Nenhum IFMove encontrado em /sys/class/hidraw.")
        for node, mac in md:
            print(f"{node}  {mac}")
        return 0

    path = args.path
    mac = ""
    if path is None:
        if not md:
            print(
                "Nenhum IFMove encontrado. Verifique o pareamento/ conexao HID.",
                file=sys.stderr,
            )
            return 1
        path, mac = md[0]
    else:
        for node, node_mac in md:
            if node == path:
                mac = node_mac
                break

    try:
        device = HidDevice(path)
    except PermissionError:
        print(
            f"Sem permissao para {path}.\n"
            "Instale a regra udev e reconecte o dispositivo:\n"
            "  sudo cp tools/99-ifmove-hidraw.rules /etc/udev/rules.d/\n"
            "  sudo udevadm control --reload-rules\n"
            "  sudo udevadm trigger",
            file=sys.stderr,
        )
        return 1
    except OSError as exc:
        print(f"Falha ao abrir {path}: {exc}", file=sys.stderr)
        return 1

    if args.set or args.pull or args.reset:
        try:
            if args.reset:
                device.reset()
                print("Reset enviado")
            if args.set:
                for gpio, output in parse_set(args.set).items():
                    device.set_output(gpio, output)
                    print(f"GPIO {gpio} -> botao {output}")
            if args.pull:
                for gpio, mode in parse_set(args.pull).items():
                    device.set_pull(gpio, mode)
                    print(f"GPIO {gpio} pull -> {pull_value(mode)}")
            if args.save:
                device.save()
                print("Save enviado")
        finally:
            device.close()
        return 0

    pins = parse_pins(args.pins)
    root = tk.Tk()
    MapperApp(root, device, mac, pins)
    try:
        root.mainloop()
    finally:
        device.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
