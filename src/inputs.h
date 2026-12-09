#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gamepad.h"

// Configura todos os inputs fisicos (ADC, GPIOs, sensores...).
void inputs_init(void);

// Preenche o relatorio com o estado atual dos inputs.
void inputs_read(gamepad_report_t *r);

// ---------------------------------------------------------------------------
// Mapa GPIO -> botao em tempo de execucao (configurado pela GUI via HID).
// ---------------------------------------------------------------------------
// Carrega o mapa salvo no NVS. Chame depois de nvs_flash_init().
void inputs_load_mapping(void);

// Grava o mapa atual no NVS.
void inputs_save_mapping(void);

// Restaura o mapa padrao definido em inputs.c.
void inputs_reset_mapping(void);

// Processa um output report de configuracao:
//   [comando, arg1, arg2]  (ver BTN_CFG_CMD_* em config.h)
bool inputs_handle_config_report(const uint8_t *data, uint16_t len);

// Introspecao da tabela (usada em logs e ferramentas).
size_t inputs_button_count(void);
int inputs_button_gpio_at(size_t index);
int inputs_button_output_at(size_t index);

// ---------------------------------------------------------------------------
// Calibracao analogica
// ---------------------------------------------------------------------------
// Eixos: 0 = X, 1 = Y.
void inputs_cal_start(int axis);
void inputs_cal_stop(int axis);
void inputs_cal_reset(int axis);
bool inputs_cal_is_active(int axis);
void inputs_cal_get_minmax(int axis, int *min, int *max);
