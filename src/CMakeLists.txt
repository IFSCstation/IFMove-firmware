# Ao criar um .c novo, adicione-o aqui.
idf_component_register(
    SRCS
        "main.c"
        "bt_hid.c"
        "hid_descriptor.c"
        "inputs.c"
        "analog.c"
        "buttons.c"
        "rgb_led.c"
        "rgb_led_pwm_common_anode.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash esp_adc esp_driver_gpio driver
)