#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_adc/adc_oneshot.h"

// Eixo analogico (potenciometro) lido pelo ADC.
// Valor maximo do ADC (12 bits).
#define ANALOG_ADC_MAX 4095

// Pinos validos no ESP32:
//   ADC1: 32, 33, 34, 35, 36, 39
//   ADC2: 0, 2, 4, 12, 13, 14, 15, 25, 26, 27
// Atencao: no ESP32 o ADC2 nao funciona enquanto o Wi-Fi estiver ativo.
// GPIO2 e GPIO15 sao pinos de strapping: o nivel no boot pode influenciar o
// modo de inicializacao, entao verifique a fiacao do joystick.
typedef struct {
    // --- configuracao ---
    int     gpio;
    bool    invert;
    int     deadzone;       // em contagens do ADC (120 ~ 3%)
    float   filter;         // 0..1: menor = mais suave e mais lento

    // --- estado interno (nao mexer) ---
    adc_unit_t unit;
    adc_channel_t channel;
    int     center;
    float   filtered;
    bool    valid;
} analog_axis_t;

// Exemplo: static analog_axis_t ax = ANALOG_AXIS(35, false);
#define ANALOG_AXIS(gpio_num, invert_axis) \
    { .gpio = (gpio_num), .invert = (invert_axis), .deadzone = 120, .filter = 0.35f }

// Configura o canal e calibra o centro (mantenha o analogico em repouso).
void analog_axis_init(analog_axis_t *ax);

// Retorna -32767..32767 com zona morta, escala por lado e filtro.
int16_t analog_axis_read(analog_axis_t *ax);

// Leitura bruta do ADC (0..4095), sem filtro nem ajuste de centro.
// Usado pelo modo de calibracao.
int analog_axis_read_raw(analog_axis_t *ax);

// Amostra N leituras brutas e define o centro (eixo em repouso).
void analog_axis_calibrate_center(analog_axis_t *ax, int samples);

// Ajusta a zona morta em contagens do ADC (120 ~ 3%).
void analog_axis_set_deadzone(analog_axis_t *ax, int deadzone);
