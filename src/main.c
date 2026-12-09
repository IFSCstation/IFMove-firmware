// IFMove - Gamepad Bluetooth Classic (BR/EDR) HID para ESP32 original.
//
// Estrutura:
//   config.h          nome do dispositivo e taxa de envio
//   gamepad.h         formato do relatorio e helpers (botoes, hat)
//   hid_descriptor.*  descritor HID (deve bater com gamepad.h)
//   bt_hid.*          Bluetooth Classic + HID Device
//   bt_ota.*          OTA por Bluetooth Classic (SPP)
//   inputs.*          <<< onde voce configura os inputs fisicos
//   analog.*          leitura de eixos analogicos (ADC1)
//   buttons.*         leitura de botoes por GPIO
//   rgb_led.*         RGB LED driver (modular: PWM common-anode, WS2812, etc.)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "config.h"
#include "bt_hid.h"
#include "bt_ota.h"
#include "inputs.h"
#include "rgb_led.h"
#include "rgb_led_pwm_common_anode.h"

#include "driver/gpio.h"
#include "esp_ota_ops.h"

static const char *TAG = "IFMove";

static void report_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(REPORT_INTERVAL_MS));

        if (!bt_hid_is_connected() || bt_ota_is_active()) {
            continue;
        }

        gamepad_report_t report;
        inputs_read(&report);
        bt_hid_send_report(&report);
    }
}

void app_main(void)
{
    // Pino 18 como saida em nivel alto (ex.: habilitacao de um periferico).
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << GPIO_NUM_18),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));
    ESP_ERROR_CHECK(gpio_set_level(GPIO_NUM_18, 1));

    // Register RGB LED driver (must be before bt_hid_init which may receive SET_REPORT)
#if ENABLE_RGB_LED
    rgb_led_register_driver(&rgb_led_driver_pwm_common_anode);
    rgb_led_init();     // Run startup test pattern
#endif

    inputs_init();      // antes do BT: calibra os analogicos em repouso
    bt_hid_init();      // inicializa o NVS e o Bluetooth
    inputs_load_mapping(); // aplica o mapa salvo (depois do nvs_flash_init)
    bt_ota_init();      // servidor SPP de atualizacao (Bluedroid ja iniciado)

#ifdef CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    // Confirma que a imagem atual inicializou bem. Se o firmware novo travar
    // antes daqui, o bootloader volta sozinho para a imagem anterior.
    esp_err_t ota_err = esp_ota_mark_app_valid_cancel_rollback();
    if (ota_err != ESP_OK) {
        ESP_LOGW(TAG, "Nao foi possivel confirmar a imagem: %s", esp_err_to_name(ota_err));
    }
#endif

    xTaskCreate(report_task, "report_task", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "Pronto. Procure por \"%s\" no Bluetooth.", DEVICE_NAME);
}