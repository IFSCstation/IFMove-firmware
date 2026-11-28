// IFMove - Gamepad Bluetooth Classic (BR/EDR) HID para ESP32 original.
//
// Estrutura:
//   config.h          nome do dispositivo e taxa de envio
//   gamepad.h         formato do relatorio e helpers (botoes, hat)
//   hid_descriptor.*  descritor HID (deve bater com gamepad.h)
//   bt_hid.*          Bluetooth Classic + HID Device
//   inputs.*          <<< onde voce configura os inputs fisicos
//   analog.*          leitura de eixos analogicos (ADC1)
//   buttons.*         leitura de botoes por GPIO
//   rgb_led.*         RGB LED driver (modular: PWM common-anode, WS2812, etc.)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "config.h"
#include "bt_hid.h"
#include "inputs.h"
#include "rgb_led.h"
#include "rgb_led_pwm_common_anode.h"

static const char *TAG = "IFMove";

static void report_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(REPORT_INTERVAL_MS));

        if (!bt_hid_is_connected()) {
            continue;
        }

        gamepad_report_t report;
        inputs_read(&report);
        bt_hid_send_report(&report);
    }
}

void app_main(void)
{
    // Register RGB LED driver (must be before bt_hid_init which may receive SET_REPORT)
    rgb_led_register_driver(&rgb_led_driver_pwm_common_anode);
    rgb_led_init();     // Run startup test pattern

    inputs_init();      // antes do BT: calibra os analogicos em repouso
    bt_hid_init();

    xTaskCreate(report_task, "report_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "Pronto. Procure por \"%s\" no Bluetooth.", DEVICE_NAME);
}