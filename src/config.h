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

// ---------------------------------------------------------------------------
// LED RGB
// ---------------------------------------------------------------------------
// O driver do LED usa os pinos 27 (R), 26 (G) e 25 (B). Como esses pinos agora
// sao botoes (A/B/X), o LED fica desligado para nao brigar com as entradas.
// Coloque 1 se voltar a usar o LED RGB (e libere os pinos 25/26/27).
#define ENABLE_RGB_LED 0

// ---------------------------------------------------------------------------
// LED durante atualizacao de firmware (OTA)
// ---------------------------------------------------------------------------
// Animacao de arco-iris enquanto o firmware e recebido: o matiz (0-255) avanca
// OTA_LED_RAINBOW_STEP a cada OTA_LED_RAINBOW_MS milissegundos.
// Ao terminar: verde = sucesso, vermelho = falha.
#define OTA_LED_RAINBOW_STEP 3
#define OTA_LED_RAINBOW_MS 30
#define OTA_LED_RAINBOW_VALUE 200