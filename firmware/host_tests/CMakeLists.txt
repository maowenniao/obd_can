cmake_minimum_required(VERSION 3.16)
project(koleos_host_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_executable(koleos_host_tests
    test_main.c
    ${ROOT}/components/koleos_protocol/koleos_protocol.c
    ${ROOT}/components/koleos_fuel/koleos_fuel.c
    ${ROOT}/components/koleos_fsm/koleos_fsm.c
    ${ROOT}/components/koleos_demo/koleos_demo.c
    ${ROOT}/components/koleos_imu/koleos_imu_math.c
    ${ROOT}/components/koleos_ota/koleos_ota_logic.c
    ${ROOT}/components/koleos_board/axp2101_decode.c
    ${ROOT}/components/koleos_lte/koleos_lte_logic.c
)

target_include_directories(koleos_host_tests PRIVATE
    ${ROOT}/components/koleos_protocol/include
    ${ROOT}/components/koleos_fuel/include
    ${ROOT}/components/koleos_fsm/include
    ${ROOT}/components/koleos_demo/include
    ${ROOT}/components/koleos_imu/include
    ${ROOT}/components/koleos_ota/include
    ${ROOT}/components/koleos_board/include
    ${ROOT}/components/koleos_lte/include
)

target_compile_options(koleos_host_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(koleos_host_tests PRIVATE m)

enable_testing()
add_test(NAME koleos_host_tests COMMAND koleos_host_tests)
