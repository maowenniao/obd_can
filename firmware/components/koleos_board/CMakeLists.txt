idf_component_register(
    SRCS "koleos_board.c" "axp2101.c"
    INCLUDE_DIRS "include"
    REQUIRES lvgl esp_timer driver waveshare__esp32_s3_touch_amoled_1_75 waveshare__qmi8658 waveshare__pcf85063a esp_codec_dev
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
