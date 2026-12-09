#include "analog.h"

#include <stdlib.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "analog";

#define ADC_MAX        4095
#define READ_SAMPLES   8
#define CAL_SAMPLES    64

static adc_oneshot_unit_handle_t s_adc[2] = {NULL};  // um handle por unidade SAR

static int read_avg(const analog_axis_t *ax, int n)
{
    int sum = 0, ok = 0, v = 0;
    adc_oneshot_unit_handle_t unit = s_adc[ax->unit];
    for (int i = 0; i < n; i++) {
        if (adc_oneshot_read(unit, ax->channel, &v) == ESP_OK) {
            sum += v;
            ok++;
        }
    }
    return ok ? sum / ok : ADC_MAX / 2;
}

void analog_axis_init(analog_axis_t *ax)
{
    ax->valid = false;

    adc_unit_t unit;
    adc_channel_t channel;
    if (adc_oneshot_io_to_channel(ax->gpio, &unit, &channel) != ESP_OK ||
        (unit != ADC_UNIT_1 && unit != ADC_UNIT_2)) {
        ESP_LOGE(TAG, "GPIO%d nao e um pino ADC valido", ax->gpio);
        return;
    }
    ax->unit = unit;
    ax->channel = channel;

    if (s_adc[unit] == NULL) {
        adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = unit };
        ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &s_adc[unit]));
        vTaskDelay(pdMS_TO_TICKS(100));     // deixa a tensao estabilizar
    }

    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc[unit], ax->channel, &ch_cfg));

    // No ESP32 o ADC2 fica indisponivel se o Wi-Fi estiver ativo.
    if (unit == ADC_UNIT_2) {
        ESP_LOGW(TAG, "GPIO%d usa ADC2 (mantenha o Wi-Fi desligado)", ax->gpio);
    }

    ax->center   = read_avg(ax, CAL_SAMPLES);
    ax->filtered = (float)ax->center;
    ax->valid    = true;
    ESP_LOGI(TAG, "GPIO%d calibrado: centro=%d", ax->gpio, ax->center);
}

int16_t analog_axis_read(analog_axis_t *ax)
{
    if (!ax->valid) {
        return 0;
    }

    int raw = read_avg(ax, READ_SAMPLES);
    ax->filtered += ax->filter * ((float)raw - ax->filtered);

    int d = (int)ax->filtered - ax->center;
    if (abs(d) <= ax->deadzone) {
        return 0;
    }

    float v;
    if (d > 0) {
        int span = ADC_MAX - ax->center - ax->deadzone;
        v = (float)(d - ax->deadzone) / (float)(span > 1 ? span : 1);
    } else {
        int span = ax->center - ax->deadzone;
        v = (float)(d + ax->deadzone) / (float)(span > 1 ? span : 1);
    }

    if (v >  1.0f) v =  1.0f;
    if (v < -1.0f) v = -1.0f;
    if (ax->invert) v = -v;
    return (int16_t)(v * 32767.0f);
}

// Leitura bruta do ADC (0..4095), sem filtro nem ajuste de centro.
int analog_axis_read_raw(analog_axis_t *ax)
{
    if (!ax->valid) {
        return -1;
    }
    return read_avg(ax, READ_SAMPLES);
}

// Amostra N leituras brutas e define o centro (eixo em repouso).
void analog_axis_calibrate_center(analog_axis_t *ax, int samples)
{
    if (!ax->valid || samples < 1) {
        return;
    }
    ax->center = read_avg(ax, samples);
    ax->filtered = (float)ax->center;
    ESP_LOGI(TAG, "GPIO%d centro calibrado: %d (%d amostras)", ax->gpio, ax->center, samples);
}

// Ajusta a zona morta em contagens do ADC (120 ~ 3%).
void analog_axis_set_deadzone(analog_axis_t *ax, int deadzone)
{
    if (!ax->valid || deadzone < 0 || deadzone > ADC_MAX / 2) {
        return;
    }
    ax->deadzone = deadzone;
    ESP_LOGI(TAG, "GPIO%d deadzone: %d", ax->gpio, ax->deadzone);
}
