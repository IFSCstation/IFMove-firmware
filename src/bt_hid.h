#pragma once

#include <stdbool.h>
#include "gamepad.h"

// Inicializa NVS, controlador BT Classic, GAP e HID Device.
void bt_hid_init(void);

// true enquanto houver um host conectado.
bool bt_hid_is_connected(void);

// Envia um relatorio de entrada ao host (ignora se desconectado).
void bt_hid_send_report(const gamepad_report_t *r);
