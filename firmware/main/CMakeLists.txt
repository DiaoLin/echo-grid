idf_component_register(
  SRCS
    "main.cpp"
    "app_config.cpp"
    "config_store.cpp"
    "app_state.cpp"
    "wifi.cpp"
    "sensors.cpp"
    "display.cpp"
    "ui_font.cpp"
    "alert_sound.cpp"
    "audio.cpp"
    "api.cpp"
    "ota.cpp"
    "provision.cpp"
  INCLUDE_DIRS "."
  REQUIRES
    nvs_flash
    esp_wifi
    esp_netif
    esp_event
    esp_http_client
    esp_https_ota
    esp_timer
    cjson
    bt
    driver
    esp_driver_i2s
    esp_driver_i2c
    esp_driver_gpio
    bootloader_support
    mbedtls
    lwip
)


target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
