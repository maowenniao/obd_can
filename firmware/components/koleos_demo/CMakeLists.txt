idf_component_register(
    SRCS "koleos_demo.c"
    INCLUDE_DIRS "include" "../koleos_imu/include"
    REQUIRES koleos_protocol
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
