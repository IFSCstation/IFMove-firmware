#pragma once

// ---------------------------------------------------------------------------
// Configuracao geral do dispositivo
// ---------------------------------------------------------------------------
#define DEVICE_NAME "IFMove"
#define DEVICE_DESCRIPTION "IFMove Gamepad"
#define DEVICE_PROVIDER "AuraFarmers"

// Intervalo entre relatorios HID. 10 ms = 100 Hz.
#define REPORT_INTERVAL_MS 10

// Potencia de transmissao do Bluetooth Classic.
// Opcoes: ESP_PWR_LVL_N0 (0 dBm), ESP_PWR_LVL_P3 (+3), ESP_PWR_LVL_P6 (+6),
//         ESP_PWR_LVL_P9 (+9 dBm, maximo do ESP32).
// Mais potencia = mais alcance, mas tambem mais corrente (exige boa alimentacao).
#define BT_TX_POWER_MIN ESP_PWR_LVL_P3
#define BT_TX_POWER_MAX ESP_PWR_LVL_P9