// ===========================================================================
// ESTE E O ARQUIVO QUE VOCE EDITA PARA ADICIONAR/CONFIGURAR INPUTS.
//
//   1) Declare o input na secao "CONFIGURACAO"
//   2) Inicialize em inputs_init()
//   3) Leia em inputs_read() e escreva no campo correspondente do relatorio
//
// Campos do relatorio (gamepad.h):
//   r->x, r->y        analogico esquerdo
//   r->z, r->rz       analogico direito
//   r->gx, gy, gz     movimento (giroscopio)
//   r->hat            direcional (gp_hat_from_dpad)
//   gp_set_button()   botoes 1..14
// Todos os valores de eixo vao de GP_AXIS_MIN a GP_AXIS_MAX (-32767..32767).
// ===========================================================================

#include "inputs.h"
#include "analog.h"
#include "buttons.h"
#include "mpu6050.h"

#include "esp_log.h"

static const char *TAG = "inputs";

// ---------------------------------------------------------------------------
// CONFIGURACAO
// ---------------------------------------------------------------------------

// Analogicos (ANALOG_AXIS(gpio, invertido)).
// VRX e VRY do joystick usam pinos ADC1 (34 e 35).
static analog_axis_t s_axis_x = ANALOG_AXIS(35, true); // VRX (invertido)
static analog_axis_t s_axis_y = ANALOG_AXIS(34, true); // VRY (invertido)
// static analog_axis_t s_axis_z  = ANALOG_AXIS(33, false);
// static analog_axis_t s_axis_rz = ANALOG_AXIS(34, false);

// Botoes: { gpio, numero do botao (1..14), ativo em nivel baixo }
// Ative uma entrada trocando GPIO_NUM_NC pelo numero do pino.

// 1 - Cross        ; 2 - Circle
// 3 - Touchpad     ; 4 - Triangle
// 5 - Square       ; 6 - ? (B18)
// 7 - L1           ; 8 - R1
// 9 - L2           ; 10 - R2
// 11 - Share       ; 12 - Options
// 13 - PS          ; 14 - L3
// 15 - R3

static const button_cfg_t s_buttons[] = {
    {.gpio = GPIO_NUM_16, .button = 14, .active_low = true}, // exemplo
    // Botoes A/B/X/Y: entrada com pull-up interno, pressionado = nivel baixo.
    {.gpio = GPIO_NUM_14, .button = 1, .active_low = true}, // A
    {.gpio = GPIO_NUM_25, .button = 2, .active_low = true}, // B
    {.gpio = GPIO_NUM_27, .button = 3, .active_low = true}, // X
    {.gpio = GPIO_NUM_26, .button = 4, .active_low = true}, // Y
    // { .gpio = GPIO_NUM_13, .button = 2, .active_low = true },
};
#define N_BUTTONS (sizeof(s_buttons) / sizeof(s_buttons[0]))

// IMU (giroscopio) no barramento I2C.
static bool s_mpu_ok = false;

// ---------------------------------------------------------------------------
// INICIALIZACAO (mantenha os analogicos em repouso ao ligar: calibram o centro)
// ---------------------------------------------------------------------------
void inputs_init(void)
{
    analog_axis_init(&s_axis_x);
    analog_axis_init(&s_axis_y);
    // analog_axis_init(&s_axis_z);
    // analog_axis_init(&s_axis_rz);

    buttons_init(s_buttons, N_BUTTONS);

    // IMU MPU6050 (acelerometro + giroscopio) no I2C.
    s_mpu_ok = mpu6050_init();
    if (!s_mpu_ok)
    {
        ESP_LOGW(TAG, "MPU6050 ausente; eixos de movimento ficarao em zero");
    }

    // STUB: inicialize outros sensores aqui (I2C, SPI, IMU...)
}

// ---------------------------------------------------------------------------
// LEITURA (chamada a cada REPORT_INTERVAL_MS)
// ---------------------------------------------------------------------------
void inputs_read(gamepad_report_t *r)
{
    gp_report_init(r); // tudo neutro; so preencha o que existir

    // Analogico esquerdo
    r->x = analog_axis_read(&s_axis_x);
    r->y = analog_axis_read(&s_axis_y);

    // STUB: analogico direito
    // r->z  = analog_axis_read(&s_axis_z);
    // r->rz = analog_axis_read(&s_axis_rz);

    // Botoes da tabela s_buttons
    buttons_poll(s_buttons, N_BUTTONS, r);

    // Movimento (giroscopio do MPU6050): Rx, Ry, Slider.
    if (s_mpu_ok)
    {
        int16_t gx, gy, gz;
        if (mpu6050_read_gyro(&gx, &gy, &gz))
        {
            r->gx = gx;
            r->gy = gy;
            r->gz = gz;
        }
    }

    // STUB: botao lido de outra fonte
    // gp_set_button(r, 3, meu_botao_pressionado());

    // STUB: direcional
    // r->hat = gp_hat_from_dpad(up, right, down, left);

    // STUB: movimento (giroscopio), valores -32767..32767
    // r->gx = ...; r->gy = ...; r->gz = ...;
}
