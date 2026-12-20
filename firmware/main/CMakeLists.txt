idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash lvgl koleos_board koleos_can koleos_ui koleos_fsm koleos_imu driver
)
