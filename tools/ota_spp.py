#!/usr/bin/env python3
"""Envia um firmware para o IFMove via Bluetooth Classic (SPP).

Uso tipico (Linux):
    python3 tools/ota_spp.py
    python3 tools/ota_spp.py --mac AA:BB:CC:DD:EE:FF
    python3 tools/ota_spp.py --image .pio/build/esp32dev/firmware.bin

So usa a biblioteca padrao do Python (socket AF_BLUETOOTH). O aparelho precisa
estar pareado com o PC (bluetoothctl pair/trust); o mesmo vinculo usado pelo
HID serve para o SPP.

Protocolo (ver src/bt_ota.h):
    frame = "IFOA" + tipo(u8) + tam(u16 LE) + crc32(u32 LE) + payload
"""

import argparse
import hashlib
import re
import shutil
import socket
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

MAGIC = b"IFOA"
DEFAULT_SCN = 3  # igual a OTA_SPP_SCN em src/bt_ota.h

TYPE_BEGIN = 1
TYPE_DATA = 2
TYPE_END = 3
TYPE_ABORT = 4
TYPE_STATUS = 0x81

HEADER = struct.Struct("<4sBHI")  # magic, tipo, tamanho, crc32
MAX_CHUNK = 4096

STATUS_TEXT = {
    0: "OK",
    1: "frame invalido",
    2: "estado invalido",
    3: "sem particao OTA",
    4: "erro de flash",
    5: "erro de verificacao",
    6: "imagem grande demais",
    7: "abortado",
}


def send_frame(sock, frame_type, payload=b""):
    crc = zlib.crc32(payload) & 0xFFFFFFFF
    sock.sendall(HEADER.pack(MAGIC, frame_type, len(payload), crc) + payload)


def recv_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise ConnectionError("conexao encerrada pelo dispositivo")
        data.extend(chunk)
    return bytes(data)


def recv_status(sock, timeout):
    sock.settimeout(timeout)
    header = recv_exact(sock, HEADER.size)
    magic, frame_type, length, crc = HEADER.unpack(header)
    if magic != MAGIC:
        raise ValueError("resposta com magic invalido")
    payload = recv_exact(sock, length)
    if zlib.crc32(payload) & 0xFFFFFFFF != crc:
        raise ValueError("resposta com CRC invalido")
    if frame_type != TYPE_STATUS or length < 1:
        raise ValueError(f"frame inesperado do dispositivo: {frame_type}")
    code = payload[0]
    message = payload[1:].decode("utf-8", errors="replace")
    return code, message


def discover_mac(name):
    """Descobre o MAC pelo nome usando bluetoothctl (opcional)."""
    exe = shutil.which("bluetoothctl")
    if not exe:
        return None
    try:
        out = subprocess.run(
            [exe, "devices"], capture_output=True, text=True, timeout=10
        ).stdout
    except (OSError, subprocess.SubprocessError):
        return None

    for line in out.splitlines():
        match = re.match(r"Device\s+([0-9A-Fa-f:]{17})\s+(.*)", line.strip())
        if match and match.group(2).strip().lower().startswith(name.lower()):
            return match.group(1)
    return None


def discover_channel(mac):
    """Le o canal RFCOMM do servico SPP via sdptool, se disponivel."""
    exe = shutil.which("sdptool")
    if not exe:
        return None
    try:
        out = subprocess.run(
            [exe, "browse", mac], capture_output=True, text=True, timeout=15
        ).stdout
    except (OSError, subprocess.SubprocessError):
        return None

    service = ""
    for line in out.splitlines():
        text = line.strip()
        if text.startswith("Service Name:"):
            service = text.split(":", 1)[1].strip()
        elif text.startswith("Channel:") and any(
            key in service for key in ("IFMove", "Serial", "SPP")
        ):
            try:
                return int(text.split(":", 1)[1].strip())
            except ValueError:
                pass
    return None


def connect(mac, channel):
    sock = socket.socket(socket.AF_BLUETOOTH, socket.SOCK_STREAM, socket.BTPROTO_RFCOMM)
    sock.settimeout(30)
    sock.connect((mac, channel))
    return sock


def main():
    parser = argparse.ArgumentParser(description="OTA do IFMove via Bluetooth SPP")
    parser.add_argument(
        "--image",
        default=".pio/build/esp32dev/firmware.bin",
        help="firmware.bin a enviar (padrao: %(default)s)",
    )
    parser.add_argument("--mac", help="MAC do IFMove (ex: AA:BB:CC:DD:EE:FF)")
    parser.add_argument(
        "--name", default="IFMove", help="nome para descobrir o MAC (padrao: %(default)s)"
    )
    parser.add_argument(
        "--channel",
        type=int,
        help=f"canal RFCOMM (padrao: descoberta SDP ou {DEFAULT_SCN})",
    )
    parser.add_argument(
        "--chunk", type=int, default=MAX_CHUNK, help="bytes por frame (max: 4096)"
    )
    args = parser.parse_args()

    image_path = Path(args.image)
    if not image_path.is_file():
        sys.exit(f"Imagem nao encontrada: {image_path}")
    image = image_path.read_bytes()
    if not image:
        sys.exit("Imagem vazia")
    if args.chunk < 1 or args.chunk > MAX_CHUNK:
        sys.exit(f"--chunk deve estar entre 1 e {MAX_CHUNK}")

    mac = args.mac or discover_mac(args.name)
    if not mac:
        sys.exit(
            f"Nao encontrei \"{args.name}\". Informe o MAC com --mac "
            "(veja com: bluetoothctl devices)."
        )

    channel = args.channel
    if channel is None:
        channel = discover_channel(mac) or DEFAULT_SCN

    digest = hashlib.sha256(image).hexdigest()
    print(f"Aparelho : {args.name} ({mac}), canal RFCOMM {channel}")
    print(f"Imagem   : {image_path} ({len(image)} bytes)")
    print(f"SHA-256  : {digest}")
    print("Conectando...")

    try:
        sock = connect(mac, channel)
    except OSError as exc:
        sys.exit(
            f"Falha ao conectar ({exc}).\n"
            f"Dicas:\n"
            f"  bluetoothctl pair {mac}\n"
            f"  bluetoothctl trust {mac}\n"
            "E verifique se o gamepad nao esta conectado como HID em outro host."
        )

    print("Conectado. Iniciando OTA...")
    started = False
    started_at = time.monotonic()
    try:
        full_sha = hashlib.sha256(image).digest()
        send_frame(sock, TYPE_BEGIN, struct.pack("<I", len(image)) + full_sha)
        code, message = recv_status(sock, 60)
        if code != 0:
            raise RuntimeError(f"BEGIN recusado: {STATUS_TEXT.get(code, code)} {message}")
        started = True
        print("Dispositivo pronto. Enviando dados...")

        offset = 0
        last_report = 0
        while offset < len(image):
            chunk = image[offset : offset + args.chunk]
            send_frame(sock, TYPE_DATA, chunk)
            code, message = recv_status(sock, 15)
            if code != 0:
                raise RuntimeError(
                    f"erro no offset {offset}: {STATUS_TEXT.get(code, code)} {message}"
                )
            offset += len(chunk)

            percent = offset * 100 // len(image)
            if percent >= last_report + 5 or offset == len(image):
                elapsed = max(time.monotonic() - started_at, 0.001)
                rate = offset / 1024 / elapsed
                print(f"\r  {percent:3d}%  {offset}/{len(image)} bytes  {rate:.1f} KB/s", end="")
                last_report = percent
        print()

        print("Dados enviados. Validando imagem e reiniciando o dispositivo...")
        send_frame(sock, TYPE_END)
        code, message = recv_status(sock, 30)
        if code != 0:
            raise RuntimeError(f"END recusado: {STATUS_TEXT.get(code, code)} {message}")
        print("OTA concluida com sucesso. O IFMove esta reiniciando.")
    except (OSError, ConnectionError, ValueError, RuntimeError) as exc:
        print(f"\nERRO: {exc}", file=sys.stderr)
        if started:
            try:
                send_frame(sock, TYPE_ABORT)
            except OSError:
                pass
        sys.exit(1)
    finally:
        try:
            sock.close()
        except OSError:
            pass


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\nCancelado.", file=sys.stderr)
        sys.exit(130)
