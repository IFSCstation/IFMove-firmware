#pragma once

#include <stddef.h>
#include <stdbool.h>
#include "driver/gpio.h"
#include "gamepad.h"

// Mapeia um pino GPIO para um botao do gamepad (1..GP_BUTTON_COUNT).
// Modos de pull configuraveis em tempo de execucao (ver buttons_set_pull).
#define BTN_PULL_UP       0 // pull-up interno; botao para GND (ativo baixo)
#define BTN_PULL_DOWN     1 // pull-down interno; botao para 3V3 (ativo alto)
#define BTN_PULL_FLOATING 2 // sem pull interno; usa resistor externo

typedef struct {
    gpio_num_t gpio;        // GPIO_NUM_NC (-1) = entrada desativada
    uint8_t    button;      // 1..GP_BUTTON_COUNT
    bool       active_low;  // true: botao liga o pino ao GND (usa pull-up interno)
    uint8_t    pull;        // BTN_PULL_* em uso (para persistir/restaurar)
} button_cfg_t;

// Configura os pinos da tabela. GPIO 34-39 nao tem pull interno:
// nesses pinos use resistor externo.
void buttons_init(const button_cfg_t *cfg, size_t count);

// Marca no relatorio os botoes que estao pressionados.
void buttons_poll(const button_cfg_t *cfg, size_t count, gamepad_report_t *r);

// Retorna o indice da entrada com este GPIO, ou -1 se nao existir.
int buttons_find_index(const button_cfg_t *cfg, size_t count, int gpio);

// Ajusta o numero de saida (1..GP_BUTTON_COUNT) do botao ligado a este GPIO.
// Retorna false se o GPIO nao existe na tabela ou o numero e invalido.
bool buttons_set_output(button_cfg_t *cfg, size_t count, int gpio, int output);

// Troca o pull interno em tempo de execucao (BTN_PULL_*) e ajusta a polaridade:
// pull-up => active_low, pull-down => active_high. Pinos 34-39 nao tem pull.
bool buttons_set_pull(button_cfg_t *cfg, size_t count, int gpio, int mode);
