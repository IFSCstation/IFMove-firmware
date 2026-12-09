#include "rgb_led.h"

#include "esp_log.h"

static const char *TAG = "rgb_led";

static const rgb_led_driver_t *s_driver = NULL;
static bool s_initialized = false;

// -----------------------------------------------------------------------------
// Public API
// -----------------------------------------------------------------------------
void rgb_led_register_driver(const rgb_led_driver_t *driver)
{
    if (!driver || !driver->init || !driver->set) {
        ESP_LOGE(TAG, "Invalid driver: missing init or set function");
        return;
    }
    if (s_initialized) {
        ESP_LOGW(TAG, "Driver already initialized; ignoring new registration");
        return;
    }
    s_driver = driver;
    ESP_LOGI(TAG, "Registered RGB LED driver: %s", driver->name);
}

void rgb_led_init(void)
{
    if (!s_driver) {
        ESP_LOGE(TAG, "No driver registered! Call rgb_led_register_driver() first.");
        return;
    }
    if (s_initialized) {
        return;
    }
    s_driver->init();
    s_initialized = true;
}

void rgb_led_set(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_driver) {
        // Sem driver registrado (ex.: pinos do LED usados como botoes).
        // Avisa uma vez e ignora para nao inundar o log durante o OTA.
        static bool warned = false;
        if (!warned) {
            ESP_LOGW(TAG, "Nenhum driver RGB registrado; rgb_led_set ignorado");
            warned = true;
        }
        return;
    }
    if (!s_initialized) {
        rgb_led_init();
    }
    s_driver->set(r, g, b);
}

void rgb_led_deinit(void)
{
    if (s_driver && s_driver->deinit && s_initialized) {
        s_driver->deinit();
        s_initialized = false;
    }
}

void rgb_led_set_connected(bool connected)
{
    if (s_driver && s_driver->set_connected) {
        s_driver->set_connected(connected);
    }
}