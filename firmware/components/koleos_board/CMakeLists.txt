idf_component_register(
    SRCS "koleos_board.c" "axp2101.c" "axp2101_decode.c"
    INCLUDE_DIRS "include"
    REQUIRES lvgl esp_timer driver koleos_imu koleos_stats waveshare__esp32_s3_touch_amoled_1_75 waveshare__pcf85063a esp_codec_dev
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
