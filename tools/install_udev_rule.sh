#!/usr/bin/env bash
# Instala a regra udev que libera o /dev/hidrawX do IFMove para o usuario.
# Necessario para a GUI enviar output reports (mapa de botoes).
set -euo pipefail

HERE="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
RULE="$HERE/99-ifmove-hidraw.rules"
DEST="/etc/udev/rules.d/99-ifmove-hidraw.rules"

if [[ ! -f "$RULE" ]]; then
    echo "erro: $RULE nao encontrado" >&2
    exit 1
fi

sudo cp "$RULE" "$DEST"
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=hidraw

echo "Regra instalada em $DEST"
echo "Reconecte o IFMove (ou desligue/ligue o Bluetooth) e rode:"
echo "  python3 tools/ifmove_map_gui.py"
