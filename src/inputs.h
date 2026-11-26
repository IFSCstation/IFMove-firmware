#pragma once

#include "gamepad.h"

// Configura todos os inputs fisicos (ADC, GPIOs, sensores...).
void inputs_init(void);

// Preenche o relatorio com o estado atual dos inputs.
void inputs_read(gamepad_report_t *r);
