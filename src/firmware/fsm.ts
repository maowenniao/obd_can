// Faithful TypeScript port of firmware/components/koleos_fsm/koleos_fsm.c

export const KOLEOS_CAN_TIMEOUT_MS = 10000;
export const KOLEOS_SUMMARY_MS = 2500;
export const KOLEOS_FADE_MS = 1500;

export enum FsmState {
  BOOT = 'boot',
  RUNNING = 'running',
  SUMMARY = 'summary',
  FADE = 'fade',
  SLEEP = 'sleep',
}

export interface KoleosFsm {
  state: FsmState;
  canTimeoutMs: number;
  summaryMs: number;
  fadeMs: number;
  lastCanMs: number;
  stateEnterMs: number;
  sawCan: boolean;
  demoHold: boolean;
  sleepHold: boolean;
  requestTwaiStop: boolean;
  requestDeepSleep: boolean;
  showSummary: boolean;
  fadeActive: boolean;
  fadePct: number; // 100 = visible, 0 = black
}

export function createFsm(
  canTimeoutMs = KOLEOS_CAN_TIMEOUT_MS,
  summaryMs = KOLEOS_SUMMARY_MS,
  fadeMs = KOLEOS_FADE_MS,
): KoleosFsm {
  return {
    state: FsmState.BOOT,
    canTimeoutMs: canTimeoutMs || KOLEOS_CAN_TIMEOUT_MS,
    summaryMs: summaryMs || KOLEOS_SUMMARY_MS,
    fadeMs: fadeMs || KOLEOS_FADE_MS,
    lastCanMs: 0,
    stateEnterMs: 0,
    sawCan: false,
    demoHold: false,
    sleepHold: false,
    requestTwaiStop: false,
    requestDeepSleep: false,
    showSummary: false,
    fadeActive: false,
    fadePct: 100,
  };
}

function enter(fsm: KoleosFsm, state: FsmState, nowMs: number): void {
  fsm.state = state;
  fsm.stateEnterMs = nowMs;
  fsm.showSummary = state === FsmState.SUMMARY;
  fsm.fadeActive = state === FsmState.FADE;
  fsm.requestTwaiStop = state === FsmState.SLEEP;
  fsm.requestDeepSleep = state === FsmState.SLEEP;
  if (state !== FsmState.FADE && state !== FsmState.SLEEP) {
    fsm.fadePct = 100;
  }
  if (state === FsmState.SLEEP) {
    fsm.fadePct = 0;
  }
}

export function fsmOnCan(fsm: KoleosFsm, nowMs: number): void {
  fsm.sawCan = true;
  fsm.lastCanMs = nowMs;
  if (
    fsm.state === FsmState.BOOT ||
    fsm.state === FsmState.SUMMARY ||
    fsm.state === FsmState.FADE ||
    fsm.state === FsmState.SLEEP
  ) {
    enter(fsm, FsmState.RUNNING, nowMs);
  }
}

export function fsmTick(fsm: KoleosFsm, nowMs: number): void {
  if (fsm.demoHold) {
    if (fsm.state === FsmState.BOOT) {
      enter(fsm, FsmState.RUNNING, nowMs);
    }
    fsm.requestTwaiStop = false;
    fsm.requestDeepSleep = false;
    fsm.showSummary = false;
    fsm.fadeActive = false;
    fsm.fadePct = 100;
    return;
  }

  if (fsm.sleepHold) {
    if (fsm.state !== FsmState.RUNNING) {
      enter(fsm, FsmState.RUNNING, nowMs);
    }
    fsm.requestTwaiStop = false;
    fsm.requestDeepSleep = false;
    fsm.showSummary = false;
    fsm.fadeActive = false;
    fsm.fadePct = 100;
    return;
  }

  switch (fsm.state) {
    case FsmState.BOOT:
      if (fsm.sawCan) {
        enter(fsm, FsmState.RUNNING, nowMs);
      } else if (nowMs - fsm.stateEnterMs >= fsm.canTimeoutMs) {
        enter(fsm, FsmState.SUMMARY, nowMs);
      }
      break;
    case FsmState.RUNNING:
      if (fsm.sawCan && nowMs - fsm.lastCanMs >= fsm.canTimeoutMs) {
        enter(fsm, FsmState.SUMMARY, nowMs);
      }
      break;
    case FsmState.SUMMARY:
      if (nowMs - fsm.stateEnterMs >= fsm.summaryMs) {
        enter(fsm, FsmState.FADE, nowMs);
      }
      break;
    case FsmState.FADE: {
      const elapsed = nowMs - fsm.stateEnterMs;
      if (elapsed >= fsm.fadeMs) {
        fsm.fadePct = 0;
        enter(fsm, FsmState.SLEEP, nowMs);
      } else {
        const remain = fsm.fadeMs - elapsed;
        fsm.fadePct = Math.round((remain * 100) / fsm.fadeMs);
        fsm.fadeActive = true;
      }
      break;
    }
    case FsmState.SLEEP:
      fsm.requestTwaiStop = true;
      fsm.requestDeepSleep = true;
      fsm.fadePct = 0;
      break;
  }
}
