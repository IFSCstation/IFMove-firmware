#pragma once

#include <stddef.h>
#include <stdbool.h>
#include "driver/gpio.h"
#include "gamepad.h"

// Mapeia um pino GPIO para um botao do gamepad (1..GP_BUTTON_COUNT).
typedef struct {
    gpio_num_t gpio;        // GPIO_NUM_NC (-1) = entrada desativada
    uint8_t    button;      // 1..GP_BUTTON_COUNT
    bool       active_low;  // true: botao liga o pino ao GND (usa pull-up interno)
} button_cfg_t;

// Configura os pinos da tabela. GPIO 34-39 nao tem pull interno:
// nesses pinos use resistor externo.
void buttons_init(const button_cfg_t *cfg, size_t count);

// Marca no relatorio os botoes que estao pressionados.
void buttons_poll(const button_cfg_t *cfg, size_t count, gamepad_report_t *r);
