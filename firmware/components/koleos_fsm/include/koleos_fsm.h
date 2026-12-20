#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_CAN_TIMEOUT_MS     10000u
#define KOLEOS_SUMMARY_MS          2500u
#define KOLEOS_FADE_MS             1000u

typedef enum {
    KOLEOS_FSM_BOOT = 0,
    KOLEOS_FSM_RUNNING,
    KOLEOS_FSM_SUMMARY,
    KOLEOS_FSM_FADE,
    KOLEOS_FSM_SLEEP
} koleos_fsm_state_t;

typedef struct {
    koleos_fsm_state_t state;
    uint32_t can_timeout_ms;
    uint32_t summary_ms;
    uint32_t fade_ms;
    uint32_t last_can_ms;
    uint32_t state_enter_ms;
    bool saw_can;
    bool demo_hold;
    bool sleep_hold;
    bool request_twai_stop;
    bool request_deep_sleep;
    bool show_summary;
    bool fade_active;
    uint8_t fade_pct; /* 100 = fully visible, 0 = black */
} koleos_fsm_t;

void koleos_fsm_init(koleos_fsm_t *fsm);
void koleos_fsm_init_ex(koleos_fsm_t *fsm, uint32_t can_timeout_ms,
                        uint32_t summary_ms, uint32_t fade_ms);
void koleos_fsm_set_demo_hold(koleos_fsm_t *fsm, bool hold);
void koleos_fsm_set_sleep_hold(koleos_fsm_t *fsm, bool hold);
void koleos_fsm_on_can(koleos_fsm_t *fsm, uint32_t now_ms);
void koleos_fsm_tick(koleos_fsm_t *fsm, uint32_t now_ms);
const char *koleos_fsm_state_name(koleos_fsm_state_t state);

#ifdef __cplusplus
}
#endif
