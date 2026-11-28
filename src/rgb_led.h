#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief RGB LED driver interface.
 *
 * Allows swapping backends (common-anode PWM, WS2812, etc.) without changing callers.
 * Implementations must provide init() and set() functions.
 */
typedef struct {
    /** Initialize the LED hardware. Called once at startup. */
    void (*init)(void);

    /** Set RGB color. Values are 0-255 per channel. */
    void (*set)(uint8_t r, uint8_t g, uint8_t b);

    /** Optional: notify of Bluetooth connection state. Can be NULL. */
    void (*set_connected)(bool connected);

    /** Optional: deinitialize / turn off. Can be NULL. */
    void (*deinit)(void);

    /** Human-readable name of this backend (e.g., "pwm_common_anode", "ws2812"). */
    const char *name;
} rgb_led_driver_t;

/**
 * @brief Register the active RGB LED driver.
 * Call this once before rgb_led_init(), typically in app_main or a board config file.
 */
void rgb_led_register_driver(const rgb_led_driver_t *driver);

/**
 * @brief Initialize the registered driver.
 */
void rgb_led_init(void);

/**
 * @brief Set RGB color (0-255 per channel).
 */
void rgb_led_set(uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief Turn off LED (convenience).
 */
static inline void rgb_led_off(void) {
    rgb_led_set(0, 0, 0);
}

/**
 * @brief Notify driver of Bluetooth connection state.
 * Used for connection-waiting animations.
 */
void rgb_led_set_connected(bool connected);

#ifdef __cplusplus
}
#endif