cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(echogrid_idf)

# 将主组件直接写在根目录
idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES 
        nvs_flash esp_wifi esp_netif esp_event 
        driver i2c_master i2s_std gpio 
        bt NimBLE 
        esp_http_client esp_https_ota 
        json app_update
)
