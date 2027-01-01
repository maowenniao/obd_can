idf_component_register(
    SRCS "koleos_lte.c" "koleos_lte_logic.c"
    INCLUDE_DIRS "include"
    REQUIRES koleos_can koleos_fuel koleos_protocol
    PRIV_REQUIRES esp_driver_gpio esp_driver_uart esp_timer koleos_board
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
