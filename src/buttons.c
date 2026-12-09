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

        // O campo .pull da tabela tem prioridade (permite pull-down/flutuante).
        gpio_pull_mode_t pull = cfg[i].active_low ? GPIO_PULLUP_ONLY
                                                  : GPIO_PULLDOWN_ONLY;
        switch (cfg[i].pull) {
        case BTN_PULL_UP:       pull = GPIO_PULLUP_ONLY;   break;
        case BTN_PULL_DOWN:     pull = GPIO_PULLDOWN_ONLY; break;
        case BTN_PULL_FLOATING: pull = GPIO_FLOATING;      break;
        default: break;
        }
        ESP_ERROR_CHECK(gpio_set_pull_mode(cfg[i].gpio, pull));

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

int buttons_find_index(const button_cfg_t *cfg, size_t count, int gpio)
{
    for (size_t i = 0; i < count; i++) {
        if ((int)cfg[i].gpio == gpio) {
            return (int)i;
        }
    }
    return -1;
}

bool buttons_set_output(button_cfg_t *cfg, size_t count, int gpio, int output)
{
    if (output < 1 || output > GP_BUTTON_COUNT) {
        return false;
    }
    const int idx = buttons_find_index(cfg, count, gpio);
    if (idx < 0) {
        return false;
    }
    cfg[idx].button = (uint8_t)output;
    return true;
}

bool buttons_set_pull(button_cfg_t *cfg, size_t count, int gpio, int mode)
{
    const int idx = buttons_find_index(cfg, count, gpio);
    if (idx < 0) {
        return false;
    }

    gpio_pull_mode_t pull;
    switch (mode) {
    case BTN_PULL_UP:
        pull = GPIO_PULLUP_ONLY;
        cfg[idx].active_low = true;
        break;
    case BTN_PULL_DOWN:
        pull = GPIO_PULLDOWN_ONLY;
        cfg[idx].active_low = false;
        break;
    case BTN_PULL_FLOATING:
        pull = GPIO_FLOATING;
        break;
    default:
        return false;
    }

    if (gpio_set_pull_mode(cfg[idx].gpio, pull) != ESP_OK) {
        return false;
    }
    cfg[idx].pull = (uint8_t)mode;

    if (cfg[idx].gpio >= 34 && cfg[idx].gpio <= 39) {
        ESP_LOGW(TAG, "GPIO%d nao tem pull interno: use resistor externo", cfg[idx].gpio);
    }
    return true;
}
