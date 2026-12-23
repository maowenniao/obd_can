idf_component_register(
    SRCS "koleos_demo.c"
    INCLUDE_DIRS "include"
    REQUIRES koleos_protocol koleos_imu
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
