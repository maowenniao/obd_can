idf_component_register(
    SRCS "koleos_stats.c"
    INCLUDE_DIRS "include"
)
target_link_libraries(${COMPONENT_LIB} PRIVATE m)
