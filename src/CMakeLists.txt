# Ao criar um .c novo, adicione-o aqui.
idf_component_register(
    SRCS
        "main.c"
        "bt_hid.c"
        "hid_descriptor.c"
        "inputs.c"
        "analog.c"
        "buttons.c"
    INCLUDE_DIRS "."
    REQUIRES bt nvs_flash esp_adc esp_driver_gpio
)
