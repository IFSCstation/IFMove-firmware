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
// Configuracao dos botoes pelo HID (reutiliza o output report do LED)
// ---------------------------------------------------------------------------
// Com o LED desligado, o output report 2 (antes R/G/B) vira um canal de
// configuracao do mapa GPIO -> botao. O PC envia via hidraw:
//
//   [report_id=2, comando, arg1, arg2]
//
// A GUI em tools/ifmove_map_gui.py usa esses comandos. Se um dia o LED for
// reativado, mude HID_BUTTON_CONFIG_REPORT_ID para outro report ID.
#define ENABLE_HID_BUTTON_CONFIG   1
#define HID_BUTTON_CONFIG_REPORT_ID 2

#define BTN_CFG_CMD_SET_GPIO   0x01  // arg1 = GPIO, arg2 = botao (1..15)
#define BTN_CFG_CMD_SAVE       0x02  // grava o mapa (botoes + pulls) no NVS
#define BTN_CFG_CMD_RESET      0x03  // volta ao mapa padrao do firmware
#define BTN_CFG_CMD_SET_INDEX  0x04  // arg1 = indice da tabela, arg2 = botao
#define BTN_CFG_CMD_SET_PULL   0x05  // arg1 = GPIO, arg2 = 0 up / 1 down / 2 flutua

// Calibracao analogica (modo "empurre o joystick em todas as direcoes").
// arg1 = eixo: 0 = X, 1 = Y, 2 = ambos.
#define BTN_CFG_CMD_CAL_START  0x10  // inicia captura de min/max brutos
#define BTN_CFG_CMD_CAL_STOP   0x11  // para captura, calcula centro e grava NVS
#define BTN_CFG_CMD_CAL_RESET  0x12  // reseta min/max capturados

// ---------------------------------------------------------------------------
// LED durante atualizacao de firmware (OTA)
// ---------------------------------------------------------------------------
// Animacao de arco-iris enquanto o firmware e recebido: o matiz (0-255) avanca
// OTA_LED_RAINBOW_STEP a cada OTA_LED_RAINBOW_MS milissegundos.
// Ao terminar: verde = sucesso, vermelho = falha.
#define OTA_LED_RAINBOW_STEP 3
#define OTA_LED_RAINBOW_MS 30
#define OTA_LED_RAINBOW_VALUE 200