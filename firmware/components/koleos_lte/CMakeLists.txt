idf_component_register(
    SRCS "koleos_lte.c" "koleos_lte_logic.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_driver_gpio esp_timer koleos_protocol koleos_fuel koleos_board koleos_can
)
