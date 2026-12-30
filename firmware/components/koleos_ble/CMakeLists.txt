idf_component_register(
    SRCS "koleos_ble.c" "koleos_traffic_logic.c" "koleos_remote_logic.c"
    INCLUDE_DIRS "include"
    REQUIRES bt nvs_flash esp_timer
)

