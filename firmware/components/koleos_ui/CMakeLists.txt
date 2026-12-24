idf_component_register(
    SRCS "koleos_ui.c" "koleos_suv_img.c" "koleos_ponyo_img.c" "koleos_font_speed_128.c"
    INCLUDE_DIRS "include"
    REQUIRES lvgl koleos_board koleos_can koleos_fsm koleos_fuel koleos_protocol koleos_imu koleos_demo koleos_ota koleos_stats koleos_ble
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
