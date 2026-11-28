#pragma once

#include "rgb_led.h"

#ifdef __cplusplus
extern "C" {
#endif

// Driver instance for PWM common-anode RGB LED
// Defined in rgb_led_pwm_common_anode.c
extern const rgb_led_driver_t rgb_led_driver_pwm_common_anode;

#ifdef __cplusplus
}
#endif