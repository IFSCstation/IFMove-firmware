#include "analog.h"

#include <stdlib.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "analog";

#define ADC_MAX        4095
#define READ_SAMPLES   8
#define CAL_SAMPLES    64

static adc_oneshot_unit_handle_t s_adc1 = NULL;

static int read_avg(const analog_axis_t *ax, int n)
{
    int sum = 0, ok = 0, v = 0;
    for (int i = 0; i < n; i++) {
        if (adc_oneshot_read(s_adc1, ax->channel, &v) == ESP_OK) {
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
    if (adc_oneshot_io_to_channel(ax->gpio, &unit, &channel) != ESP_OK || unit != ADC_UNIT_1) {
        ESP_LOGE(TAG, "GPIO%d nao e um pino ADC1 valido (use 32-39)", ax->gpio);
        return;
    }
    ax->channel = channel;

    if (s_adc1 == NULL) {
        adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = ADC_UNIT_1 };
        ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_cfg, &s_adc1));
        vTaskDelay(pdMS_TO_TICKS(100));     // deixa a tensao estabilizar
    }

    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten    = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc1, ax->channel, &ch_cfg));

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
