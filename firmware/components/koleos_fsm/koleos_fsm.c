#include "koleos_fsm.h"

#include <string.h>

void koleos_fsm_init_ex(koleos_fsm_t *fsm, uint32_t can_timeout_ms,
                        uint32_t summary_ms, uint32_t fade_ms)
{
    memset(fsm, 0, sizeof(*fsm));
    fsm->state = KOLEOS_FSM_BOOT;
    fsm->can_timeout_ms = can_timeout_ms ? can_timeout_ms : KOLEOS_CAN_TIMEOUT_MS;
    fsm->summary_ms = summary_ms ? summary_ms : KOLEOS_SUMMARY_MS;
    fsm->fade_ms = fade_ms ? fade_ms : KOLEOS_FADE_MS;
    fsm->fade_pct = 100;
}

void koleos_fsm_init(koleos_fsm_t *fsm)
{
    koleos_fsm_init_ex(fsm, KOLEOS_CAN_TIMEOUT_MS, KOLEOS_SUMMARY_MS, KOLEOS_FADE_MS);
}

void koleos_fsm_set_demo_hold(koleos_fsm_t *fsm, bool hold)
{
    if (fsm == NULL) {
        return;
    }
    fsm->demo_hold = hold;
}

void koleos_fsm_set_sleep_hold(koleos_fsm_t *fsm, bool hold)
{
    if (fsm == NULL) {
        return;
    }
    fsm->sleep_hold = hold;
}

static void enter(koleos_fsm_t *fsm, koleos_fsm_state_t state, uint32_t now_ms)
{
    fsm->state = state;
    fsm->state_enter_ms = now_ms;
    fsm->show_summary = (state == KOLEOS_FSM_SUMMARY);
    fsm->fade_active = (state == KOLEOS_FSM_FADE);
    fsm->request_twai_stop = (state == KOLEOS_FSM_SLEEP);
    fsm->request_deep_sleep = (state == KOLEOS_FSM_SLEEP);
    if (state != KOLEOS_FSM_FADE && state != KOLEOS_FSM_SLEEP) {
        fsm->fade_pct = 100;
    }
    if (state == KOLEOS_FSM_SLEEP) {
        fsm->fade_pct = 0;
    }
}

void koleos_fsm_on_can(koleos_fsm_t *fsm, uint32_t now_ms)
{
    fsm->saw_can = true;
    fsm->last_can_ms = now_ms;
    if (fsm->state == KOLEOS_FSM_BOOT ||
        fsm->state == KOLEOS_FSM_SUMMARY ||
        fsm->state == KOLEOS_FSM_FADE) {
        enter(fsm, KOLEOS_FSM_RUNNING, now_ms);
    } else if (fsm->state == KOLEOS_FSM_RUNNING) {
        fsm->last_can_ms = now_ms;
    }
}

void koleos_fsm_tick(koleos_fsm_t *fsm, uint32_t now_ms)
{
    if (fsm == NULL) {
        return;
    }
    if (fsm->demo_hold) {
        if (fsm->state == KOLEOS_FSM_BOOT) {
            enter(fsm, KOLEOS_FSM_RUNNING, now_ms);
        }
        fsm->request_twai_stop = false;
        fsm->request_deep_sleep = false;
        return;
    }
    if (fsm->sleep_hold) {
        if (fsm->state != KOLEOS_FSM_RUNNING) {
            enter(fsm, KOLEOS_FSM_RUNNING, now_ms);
        }
        fsm->request_twai_stop = false;
        fsm->request_deep_sleep = false;
        fsm->show_summary = false;
        fsm->fade_active = false;
        fsm->fade_pct = 100;
        return;
    }

    switch (fsm->state) {
    case KOLEOS_FSM_BOOT:
        if (fsm->saw_can) {
            enter(fsm, KOLEOS_FSM_RUNNING, now_ms);
        } else if ((now_ms - fsm->state_enter_ms) >= fsm->can_timeout_ms) {
            enter(fsm, KOLEOS_FSM_SUMMARY, now_ms);
        }
        break;

    case KOLEOS_FSM_RUNNING:
        if (fsm->saw_can && (now_ms - fsm->last_can_ms) >= fsm->can_timeout_ms) {
            enter(fsm, KOLEOS_FSM_SUMMARY, now_ms);
        }
        break;

    case KOLEOS_FSM_SUMMARY:
        if ((now_ms - fsm->state_enter_ms) >= fsm->summary_ms) {
            enter(fsm, KOLEOS_FSM_FADE, now_ms);
        }
        break;

    case KOLEOS_FSM_FADE: {
        uint32_t elapsed = now_ms - fsm->state_enter_ms;
        if (elapsed >= fsm->fade_ms) {
            fsm->fade_pct = 0;
            enter(fsm, KOLEOS_FSM_SLEEP, now_ms);
        } else {
            uint32_t remain = fsm->fade_ms - elapsed;
            fsm->fade_pct = (uint8_t)((remain * 100u) / fsm->fade_ms);
            fsm->fade_active = true;
        }
        break;
    }

    case KOLEOS_FSM_SLEEP:
        fsm->request_twai_stop = true;
        fsm->request_deep_sleep = true;
        fsm->fade_pct = 0;
        break;
    }
}

const char *koleos_fsm_state_name(koleos_fsm_state_t state)
{
    switch (state) {
    case KOLEOS_FSM_BOOT: return "boot";
    case KOLEOS_FSM_RUNNING: return "running";
    case KOLEOS_FSM_SUMMARY: return "summary";
    case KOLEOS_FSM_FADE: return "fade";
    case KOLEOS_FSM_SLEEP: return "sleep";
    default: return "?";
    }
}
