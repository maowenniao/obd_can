CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O0 -g
ROOT := ..
INCLUDES := -I$(ROOT)/components/koleos_protocol/include \
            -I$(ROOT)/components/koleos_fuel/include \
            -I$(ROOT)/components/koleos_fsm/include \
            -I$(ROOT)/components/koleos_demo/include \
            -I$(ROOT)/components/koleos_imu/include \
            -I$(ROOT)/components/koleos_ota/include \
            -I$(ROOT)/components/koleos_board/include \
            -I$(ROOT)/components/koleos_stats/include \
            -I$(ROOT)/components/koleos_ble/include \
            -I$(ROOT)/components/koleos_lte/include
SRCS := test_main.c \
        $(ROOT)/components/koleos_protocol/koleos_protocol.c \
        $(ROOT)/components/koleos_fuel/koleos_fuel.c \
        $(ROOT)/components/koleos_fsm/koleos_fsm.c \
        $(ROOT)/components/koleos_demo/koleos_demo.c \
        $(ROOT)/components/koleos_imu/koleos_imu_math.c \
        $(ROOT)/components/koleos_imu/koleos_companion.c \
        $(ROOT)/components/koleos_ota/koleos_ota_logic.c \
        $(ROOT)/components/koleos_board/axp2101_decode.c \
        $(ROOT)/components/koleos_stats/koleos_stats.c \
        $(ROOT)/components/koleos_ble/koleos_traffic_logic.c \
        $(ROOT)/components/koleos_ble/koleos_remote_logic.c \
        $(ROOT)/components/koleos_lte/koleos_lte_logic.c

.PHONY: test clean

test: koleos_host_tests
	./koleos_host_tests

koleos_host_tests: $(SRCS)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(SRCS) -lm

clean:
	rm -f koleos_host_tests
