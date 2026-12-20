idf_component_register(
    SRCS "koleos_can.c"
    INCLUDE_DIRS "include"
    REQUIRES driver koleos_protocol koleos_fuel koleos_demo koleos_board esp_timer
)
