idf_component_register(
    SRCS "koleos_imu.c" "koleos_imu_math.c" "koleos_companion.c"
    INCLUDE_DIRS "include"
    REQUIRES driver nvs_flash koleos_protocol waveshare__esp32_s3_touch_amoled_1_75 waveshare__qmi8658
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
