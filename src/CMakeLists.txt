# Ao criar um .c novo, adicione-o aqui.
idf_component_register(
    SRCS
        "main.c"
        "bt_hid.c"
        "bt_ota.c"
        "hid_descriptor.c"
        "inputs.c"
        "analog.c"
        "buttons.c"
        "mpu6050.c"
        "rgb_led.c"
        "rgb_led_pwm_common_anode.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash esp_adc esp_driver_gpio esp_driver_i2c driver app_update spi_flash mbedtls
)