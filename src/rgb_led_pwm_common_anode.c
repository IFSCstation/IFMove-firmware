#include "rgb_led.h"

#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "rgb_led_pwm_ca";

// -----------------------------------------------------------------------------
// Configuration (adjust via menuconfig or edit these defaults)
// -----------------------------------------------------------------------------
#ifndef CONFIG_RGB_LED_PIN_R
#define CONFIG_RGB_LED_PIN_R 27
#endif
#ifndef CONFIG_RGB_LED_PIN_G
#define CONFIG_RGB_LED_PIN_G 26
#endif
#ifndef CONFIG_RGB_LED_PIN_B
#define CONFIG_RGB_LED_PIN_B 25
#endif

#ifndef CONFIG_RGB_LED_PWM_FREQ_HZ
#define CONFIG_RGB_LED_PWM_FREQ_HZ 5000
#endif

#ifndef CONFIG_RGB_LED_PWM_RESOLUTION
#define CONFIG_RGB_LED_PWM_RESOLUTION LEDC_TIMER_8_BIT
#endif

// -----------------------------------------------------------------------------
// Internal state
// -----------------------------------------------------------------------------
static bool s_initialized = false;
static bool s_connected = false;
static bool s_host_override = false;  // Host has explicitly set a color
static ledc_mode_t s_mode = LEDC_LOW_SPEED_MODE;
static ledc_timer_t s_timer = LEDC_TIMER_0;

static ledc_channel_t s_ch_r = LEDC_CHANNEL_0;
static ledc_channel_t s_ch_g = LEDC_CHANNEL_1;
static ledc_channel_t s_ch_b = LEDC_CHANNEL_2;

static int s_pin_r = CONFIG_RGB_LED_PIN_R;
static int s_pin_g = CONFIG_RGB_LED_PIN_G;
static int s_pin_b = CONFIG_RGB_LED_PIN_B;

// Task handle for connection animation
static TaskHandle_t s_anim_task = NULL;

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------
static void configure_channel(int gpio, ledc_channel_t channel)
{
    // LED desativado: a configuracao dos pinos como saida LEDC esta comentada.
    // ledc_channel_config_t ch_conf = {
    //     .gpio_num   = gpio,
    //     .speed_mode = s_mode,
    //     .channel    = channel,
    //     .intr_type  = LEDC_INTR_DISABLE,
    //     .timer_sel  = s_timer,
    //     .duty       = 0,
    //     .hpoint     = 0,
    // };
    // ESP_ERROR_CHECK(ledc_channel_config(&ch_conf));
    (void)gpio;
    (void)channel;
}

// static inline uint32_t duty_from_8bit(uint8_t value)
// {
//     // Common-anode: 0 = ON (max duty), 255 = OFF (min duty)
//     return 255 - value;
// }

static void set_pwm_direct(uint8_t r, uint8_t g, uint8_t b)
{
    // LED desativado: as escritas nos canais PWM estao comentadas.
    // ledc_set_duty(s_mode, s_ch_r, duty_from_8bit(r));
    // ledc_set_duty(s_mode, s_ch_g, duty_from_8bit(g));
    // ledc_set_duty(s_mode, s_ch_b, duty_from_8bit(b));
    // ledc_update_duty(s_mode, s_ch_r);
    // ledc_update_duty(s_mode, s_ch_g);
    // ledc_update_duty(s_mode, s_ch_b);
    (void)r;
    (void)g;
    (void)b;
}

// Connection waiting animation: slow pink pulse
// When connected: solid blue (unless host overrides via rgb_led_set)
static void connection_anim_task(void *arg)
{
    const uint8_t pink_r = 255;
    const uint8_t pink_g = 20;
    const uint8_t pink_b = 147;
    
    const uint8_t connected_r = 0;
    const uint8_t connected_g = 0;
    const uint8_t connected_b = 255;  // Solid blue when connected

    bool was_connected = false;

    while (1) {
        if (s_connected) {
            if (!was_connected) {
                // Just connected: show solid blue (unless host already set a color)
                if (!s_host_override) {
                    set_pwm_direct(connected_r, connected_g, connected_b);
                }
                was_connected = true;
            }
            // If host overrode, don't touch the LED - just wait
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (was_connected) {
            // Just disconnected: will start animation
            was_connected = false;
        }

        // Fade in (pink)
        for (int i = 0; i <= 255; i += 5) {
            if (s_connected || s_host_override) break;
            uint8_t r = (pink_r * i) / 255;
            uint8_t g = (pink_g * i) / 255;
            uint8_t b = (pink_b * i) / 255;
            set_pwm_direct(r, g, b);
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        // Fade out (pink)
        for (int i = 255; i >= 0; i -= 5) {
            if (s_connected || s_host_override) break;
            uint8_t r = (pink_r * i) / 255;
            uint8_t g = (pink_g * i) / 255;
            uint8_t b = (pink_b * i) / 255;
            set_pwm_direct(r, g, b);
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

// -----------------------------------------------------------------------------
// Driver implementation
// -----------------------------------------------------------------------------
static void pwm_ca_init(void)
{
    if (s_initialized) {
        return;
    }

    ESP_LOGI(TAG, "Initializing PWM on pins R=%d G=%d B=%d (common-anode)", s_pin_r, s_pin_g, s_pin_b);

    ledc_timer_config_t timer_conf = {
        .speed_mode       = s_mode,
        .duty_resolution  = CONFIG_RGB_LED_PWM_RESOLUTION,
        .timer_num        = s_timer,
        .freq_hz          = CONFIG_RGB_LED_PWM_FREQ_HZ,
        .clk_cfg          = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer_conf));

    configure_channel(s_pin_r, s_ch_r);
    configure_channel(s_pin_g, s_ch_g);
    configure_channel(s_pin_b, s_ch_b);

    // Start with LED off
    set_pwm_direct(0, 0, 0);

    s_initialized = true;
    ESP_LOGI(TAG, "PWM initialized: freq=%d Hz, resolution=%d-bit",
             CONFIG_RGB_LED_PWM_FREQ_HZ,
             CONFIG_RGB_LED_PWM_RESOLUTION == LEDC_TIMER_8_BIT ? 8 :
             CONFIG_RGB_LED_PWM_RESOLUTION == LEDC_TIMER_10_BIT ? 10 :
             CONFIG_RGB_LED_PWM_RESOLUTION == LEDC_TIMER_12_BIT ? 12 :
             CONFIG_RGB_LED_PWM_RESOLUTION == LEDC_TIMER_14_BIT ? 14 : 16);

    // Start connection animation task
    xTaskCreate(connection_anim_task, "rgb_anim", 2048, NULL, 3, &s_anim_task);
}

static void pwm_ca_set(uint8_t r, uint8_t g, uint8_t b)
{
    if (!s_initialized) {
        pwm_ca_init();
    }
    // Host explicitly set a color - override animation
    s_host_override = true;
    set_pwm_direct(r, g, b);
}

static void pwm_ca_set_connected(bool connected)
{
    if (connected) {
        s_connected = true;
        s_host_override = false;  // Clear override on connect (will show blue)
        ESP_LOGI(TAG, "Connected - solid blue");
    } else {
        s_connected = false;
        s_host_override = false;  // Clear override on disconnect (will animate)
        ESP_LOGI(TAG, "Disconnected - starting animation");
    }
}

static void pwm_ca_deinit(void)
{
    if (!s_initialized) return;
    if (s_anim_task) {
        vTaskDelete(s_anim_task);
        s_anim_task = NULL;
    }
    set_pwm_direct(0, 0, 0);
    s_initialized = false;
}

// -----------------------------------------------------------------------------
// Driver descriptor
// -----------------------------------------------------------------------------
const rgb_led_driver_t rgb_led_driver_pwm_common_anode = {
    .init            = pwm_ca_init,
    .set             = pwm_ca_set,
    .set_connected   = pwm_ca_set_connected,
    .deinit          = pwm_ca_deinit,
    .name            = "pwm_common_anode",
};