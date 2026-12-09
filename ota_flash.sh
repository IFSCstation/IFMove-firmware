#!/usr/bin/env bash
# Compila o firmware e envia por OTA via Bluetooth (SPP).
#
# Uso:
#   ./ota_flash.sh                          # descobre o IFMove e o canal via SDP
#   ./ota_flash.sh A8:42:E3:49:BA:92        # MAC especifico
#   ./ota_flash.sh --mac AA:BB:CC:DD:EE:FF --chunk 1024
#   SKIP_BUILD=1 ./ota_flash.sh             # nao recompila, so envia a imagem atual
#
# Variaveis de ambiente opcionais:
#   PIO_ENV=esp32dev   ambiente do PlatformIO
#   PYTHON=python3     interpretador usado para tools/ota_spp.py
#   SKIP_BUILD=1       pula a compilacao
#
# Todos os argumentos sao repassados para tools/ota_spp.py.

set -euo pipefail

# Trabalha sempre a partir da raiz do projeto, independente de onde foi chamado.
cd "$(dirname "$(readlink -f "$0")")"

ENV_NAME="${PIO_ENV:-esp32dev}"
IMAGE=".pio/build/${ENV_NAME}/firmware.bin"
PYTHON="${PYTHON:-python3}"
PIO_PY="$HOME/.platformio/penv/bin/python"

# --- Compilacao -------------------------------------------------------------
build() {
    echo ">> Compilando ($ENV_NAME)..."
    if [[ -x "$PIO_PY" ]]; then
        "$PIO_PY" -m platformio run -e "$ENV_NAME"
    elif command -v pio >/dev/null 2>&1; then
        pio run -e "$ENV_NAME"
    elif command -v platformio >/dev/null 2>&1; then
        platformio run -e "$ENV_NAME"
    else
        echo "erro: PlatformIO nao encontrado (pio ou ~/.platformio/penv/bin/python)." >&2
        exit 1
    fi
}

if [[ "${SKIP_BUILD:-0}" == "1" ]]; then
    echo ">> SKIP_BUILD=1: usando a imagem existente."
else
    build
fi

if [[ ! -f "$IMAGE" ]]; then
    echo "erro: imagem nao encontrada: $IMAGE" >&2
    exit 1
fi

# --- Argumentos -------------------------------------------------------------
args=("$@")

# Se o primeiro argumento for um MAC (e nao uma flag), trata como --mac.
if [[ ${#args[@]} -gt 0 && ${args[0]} != -* && ${args[0]} =~ ^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$ ]]; then
    args=(--mac "${args[0]}" "${args[@]:1}")
fi

# --- Envio OTA --------------------------------------------------------------
echo ">> Enviando $IMAGE por OTA..."
exec "$PYTHON" tools/ota_spp.py --image "$IMAGE" "${args[@]}"
