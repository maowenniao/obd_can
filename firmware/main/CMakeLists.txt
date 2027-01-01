idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash app_update lvgl koleos_board koleos_can koleos_ui koleos_fsm koleos_imu koleos_ota koleos_stats koleos_ble koleos_lte driver esp_driver_gpio
)
