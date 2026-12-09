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

#include <string.h>

#include "config.h"
#include "nvs.h"
#include "esp_log.h"

static const char *TAG = "inputs";

// ---------------------------------------------------------------------------
// CONFIGURACAO
// ---------------------------------------------------------------------------

// Analogicos (ANALOG_AXIS(gpio, invertido)).
// VRX e VRY do joystick usam pinos ADC1 (34 e 35).
// Eixo X do computador (r->x) le o pino fisico VRY (GPIO34) depois da troca.
// Eixo Y do computador (r->y) le o pino fisico VRX (GPIO35) depois da troca.
// Ambos estao invertidos; mude apenas s_axis_y.invert para false se quiser X normal,
static analog_axis_t s_axis_x = ANALOG_AXIS(35, true);  // VRX -> r->y  (invertido)
static analog_axis_t s_axis_y = ANALOG_AXIS(34, false); // VRY -> r->x  (invertido)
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

// Tabela mutavel: o numero de saida pode ser trocado em tempo de execucao pela
// GUI do PC (output report do HID) e gravado no NVS.
static button_cfg_t s_buttons[] = {
    // Botoes A/B/X/Y: entrada com pull-up interno, pressionado = nivel baixo.
    {.gpio = GPIO_NUM_14, .button = 1, .active_low = true, .pull = BTN_PULL_UP}, // A
    {.gpio = GPIO_NUM_25, .button = 5, .active_low = true, .pull = BTN_PULL_UP}, // Y
    {.gpio = GPIO_NUM_27, .button = 2, .active_low = true, .pull = BTN_PULL_UP}, // B
    {.gpio = GPIO_NUM_26, .button = 4, .active_low = true, .pull = BTN_PULL_UP}, // X
};
#define N_BUTTONS (sizeof(s_buttons) / sizeof(s_buttons[0]))

// Saidas e pulls padrao na mesma ordem de s_buttons (usadas pelo RESET).
static const uint8_t s_default_outputs[N_BUTTONS] = {1, 2, 3, 4};
static const uint8_t s_default_pulls[N_BUTTONS] = {BTN_PULL_UP, BTN_PULL_UP,
                                                   BTN_PULL_UP, BTN_PULL_UP};

// ---------------------------------------------------------------------------
// Calibracao analogica
// ---------------------------------------------------------------------------
// Modo calibracao: enquanto ativo, inputs_read() captura min/max brutos de cada
// eixo e escreve o valor bruto (0..4095) nos campos X/Y do relatorio, para que
// o PC possa acompanhar ao vivo.
// Eixos: 0 = X (r->x, le VRY/GPIO34), 1 = Y (r->y, le VRX/GPIO35)
static bool s_cal_active[2] = {false, false};
static int s_cal_min[2] = {ANALOG_ADC_MAX, ANALOG_ADC_MAX};
static int s_cal_max[2] = {0, 0};

void inputs_cal_start(int axis)
{
    if (axis < 0 || axis > 1) {
        return;
    }
    s_cal_active[axis] = true;
    s_cal_min[axis] = ANALOG_ADC_MAX;
    s_cal_max[axis] = 0;
    ESP_LOGI(TAG, "Calibracao iniciada: eixo %d", axis);
}

void inputs_cal_stop(int axis)
{
    if (axis < 0 || axis > 1) {
        return;
    }
    if (!s_cal_active[axis]) {
        return;
    }
    s_cal_active[axis] = false;

    int center = (s_cal_min[axis] + s_cal_max[axis]) / 2;
    int deadzone = (s_cal_max[axis] - s_cal_min[axis]) / 20; // ~5% do range
    if (deadzone < 20) {
        deadzone = 20;
    }
    if (deadzone > 400) {
        deadzone = 400;
    }

    analog_axis_t *ax = (axis == 0) ? &s_axis_y : &s_axis_x; // r->x le s_axis_y
    analog_axis_calibrate_center(ax, 1);
    ax->center = center;
    analog_axis_set_deadzone(ax, deadzone);
    ax->filtered = (float)ax->center;

    ESP_LOGI(TAG, "Calibracao eixo %d: min=%d max=%d centro=%d deadzone=%d",
             axis, s_cal_min[axis], s_cal_max[axis], center, deadzone);
}

void inputs_cal_reset(int axis)
{
    if (axis < 0 || axis > 1) {
        return;
    }
    s_cal_min[axis] = ANALOG_ADC_MAX;
    s_cal_max[axis] = 0;
    ESP_LOGI(TAG, "Calibracao resetada: eixo %d", axis);
}

bool inputs_cal_is_active(int axis)
{
    return axis >= 0 && axis <= 1 && s_cal_active[axis];
}

void inputs_cal_get_minmax(int axis, int *min, int *max)
{
    if (axis < 0 || axis > 1) {
        return;
    }
    if (min) {
        *min = s_cal_min[axis];
    }
    if (max) {
        *max = s_cal_max[axis];
    }
}

// ---------------------------------------------------------------------------
// Mapa persistido no NVS
// ---------------------------------------------------------------------------
#define BTN_MAP_NAMESPACE "ifmove_btn"
#define BTN_MAP_KEY "map"
#define BTN_MAP_MAGIC 0xB8 // mudou junto com o formato (saidas + pulls)

void inputs_reset_mapping(void)
{
    for (size_t i = 0; i < N_BUTTONS; i++)
    {
        s_buttons[i].button = s_default_outputs[i];
        buttons_set_pull(s_buttons, N_BUTTONS, s_buttons[i].gpio,
                         s_default_pulls[i]);
    }
    ESP_LOGI(TAG, "Mapa de botoes restaurado ao padrao");
}

void inputs_save_mapping(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(BTN_MAP_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "nvs_open (save): %s", esp_err_to_name(err));
        return;
    }

    uint8_t blob[1 + 2 * N_BUTTONS];
    blob[0] = BTN_MAP_MAGIC;
    for (size_t i = 0; i < N_BUTTONS; i++)
    {
        blob[1 + i] = s_buttons[i].button;
        blob[1 + N_BUTTONS + i] = s_buttons[i].pull;
    }

    err = nvs_set_blob(handle, BTN_MAP_KEY, blob, sizeof(blob));
    if (err == ESP_OK)
    {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if (err == ESP_OK)
    {
        ESP_LOGI(TAG, "Mapa de botoes gravado no NVS");
    }
    else
    {
        ESP_LOGW(TAG, "Falha ao gravar mapa: %s", esp_err_to_name(err));
    }
}

void inputs_load_mapping(void)
{
    // Deve ser chamado depois de nvs_flash_init() (feito em bt_hid_init).
    nvs_handle_t handle;
    esp_err_t err = nvs_open(BTN_MAP_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK)
    {
        ESP_LOGI(TAG, "Sem mapa salvo; usando o padrao do firmware");
        return;
    }

    uint8_t blob[1 + 2 * N_BUTTONS];
    size_t len = sizeof(blob);
    err = nvs_get_blob(handle, BTN_MAP_KEY, blob, &len);
    nvs_close(handle);

    if (err != ESP_OK || len != sizeof(blob) || blob[0] != BTN_MAP_MAGIC)
    {
        ESP_LOGW(TAG, "Mapa salvo invalido; usando o padrao do firmware");
        return;
    }

    for (size_t i = 0; i < N_BUTTONS; i++)
    {
        uint8_t output = blob[1 + i];
        if (output >= 1 && output <= GP_BUTTON_COUNT)
        {
            s_buttons[i].button = output;
        }
        uint8_t pull = blob[1 + N_BUTTONS + i];
        if (pull <= BTN_PULL_FLOATING)
        {
            buttons_set_pull(s_buttons, N_BUTTONS, s_buttons[i].gpio, pull);
        }
    }
    ESP_LOGI(TAG, "Mapa de botoes carregado do NVS");
}

bool inputs_handle_config_report(const uint8_t *data, uint16_t len)
{
#if ENABLE_HID_BUTTON_CONFIG
    if (data == NULL || len < 3)
    {
        ESP_LOGW(TAG, "Config HID: report curto (%u bytes)", (unsigned)len);
        return false;
    }

    const uint8_t cmd = data[0];
    const uint8_t arg1 = data[1];
    const uint8_t arg2 = data[2];

    switch (cmd)
    {
    case BTN_CFG_CMD_SET_GPIO:
        if (!buttons_set_output(s_buttons, N_BUTTONS, arg1, arg2))
        {
            ESP_LOGW(TAG, "Config HID: GPIO%u -> botao %u invalido", arg1, arg2);
            return false;
        }
        ESP_LOGI(TAG, "Config HID: GPIO%u -> botao %u", arg1, arg2);
        return true;

    case BTN_CFG_CMD_SET_INDEX:
        if (arg1 >= N_BUTTONS || arg2 < 1 || arg2 > GP_BUTTON_COUNT)
        {
            ESP_LOGW(TAG, "Config HID: indice %u -> botao %u invalido", arg1, arg2);
            return false;
        }
        s_buttons[arg1].button = arg2;
        ESP_LOGI(TAG, "Config HID: indice %u (GPIO%d) -> botao %u",
                 arg1, s_buttons[arg1].gpio, arg2);
        return true;

    case BTN_CFG_CMD_SET_PULL:
        if (!buttons_set_pull(s_buttons, N_BUTTONS, arg1, arg2))
        {
            ESP_LOGW(TAG, "Config HID: pull GPIO%u modo %u invalido", arg1, arg2);
            return false;
        }
        ESP_LOGI(TAG, "Config HID: GPIO%u pull=%u (%s)", arg1, arg2,
                 arg2 == BTN_PULL_UP     ? "up/ativo baixo"
                 : arg2 == BTN_PULL_DOWN ? "down/ativo alto"
                                         : "flutuante");
        return true;

    case BTN_CFG_CMD_CAL_START:
        inputs_cal_start(arg1);
        return true;

    case BTN_CFG_CMD_CAL_STOP:
        inputs_cal_stop(arg1);
        return true;

    case BTN_CFG_CMD_CAL_RESET:
        inputs_cal_reset(arg1);
        return true;

    case BTN_CFG_CMD_SAVE:
        inputs_save_mapping();
        return true;

    case BTN_CFG_CMD_RESET:
        inputs_reset_mapping();
        return true;

    default:
        ESP_LOGW(TAG, "Config HID: comando desconhecido 0x%02x", cmd);
        return false;
    }
#else
    (void)data;
    (void)len;
    return false;
#endif
}

size_t inputs_button_count(void)
{
    return N_BUTTONS;
}

int inputs_button_gpio_at(size_t index)
{
    return index < N_BUTTONS ? (int)s_buttons[index].gpio : -1;
}

int inputs_button_output_at(size_t index)
{
    return index < N_BUTTONS ? (int)s_buttons[index].button : -1;
}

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

    // Analogico esquerdo (X/Y trocados: VRX/GPIO35 vira Y, VRY/GPIO34 vira X)
    // Durante calibracao, escreve o valor bruto (0..4095) no relatorio.
    if (s_cal_active[0]) {
        int raw = analog_axis_read_raw(&s_axis_y);
        if (raw < s_cal_min[0]) {
            s_cal_min[0] = raw;
        }
        if (raw > s_cal_max[0]) {
            s_cal_max[0] = raw;
        }
        r->x = (int16_t)raw;
    } else {
        r->x = analog_axis_read(&s_axis_y);
    }

    if (s_cal_active[1]) {
        int raw = analog_axis_read_raw(&s_axis_x);
        if (raw < s_cal_min[1]) {
            s_cal_min[1] = raw;
        }
        if (raw > s_cal_max[1]) {
            s_cal_max[1] = raw;
        }
        r->y = (int16_t)raw;
    } else {
        r->y = analog_axis_read(&s_axis_x);
    }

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
