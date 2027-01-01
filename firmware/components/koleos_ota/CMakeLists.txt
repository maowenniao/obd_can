idf_component_register(
    SRCS "koleos_ota.c" "koleos_ota_logic.c"
    INCLUDE_DIRS "include"
    REQUIRES nvs_flash esp_wifi esp_netif esp_event esp_http_server esp_https_ota
             app_update mbedtls esp_http_client esp_timer koleos_board
    PRIV_REQUIRES koleos_ble
)
