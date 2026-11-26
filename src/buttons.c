#include "buttons.h"
#include "esp_log.h"

static const char *TAG = "buttons";

void buttons_init(const button_cfg_t *cfg, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (cfg[i].gpio < 0) {
            continue;
        }

        gpio_config_t io = {
            .pin_bit_mask = 1ULL << cfg[i].gpio,
            .mode         = GPIO_MODE_INPUT,
            .pull_up_en   = cfg[i].active_low ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
            .pull_down_en = cfg[i].active_low ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&io));

        if (cfg[i].gpio >= 34 && cfg[i].gpio <= 39) {
            ESP_LOGW(TAG, "GPIO%d nao tem pull interno: use resistor externo", cfg[i].gpio);
        }
    }
}

void buttons_poll(const button_cfg_t *cfg, size_t count, gamepad_report_t *r)
{
    for (size_t i = 0; i < count; i++) {
        if (cfg[i].gpio < 0) {
            continue;
        }
        const int level = gpio_get_level(cfg[i].gpio);
        const bool pressed = cfg[i].active_low ? (level == 0) : (level == 1);
        if (pressed) {
            gp_set_button(r, cfg[i].button, true);
        }
    }
}
