// TypeScript mirror of koleos_traffic_logic.c — BLE traffic-light preemption state machine.

export const KOLEOS_TL_PREEMPT_THRESHOLD_MS = 5000;
export const KOLEOS_TL_GREEN_HOLD_MS = 1000;
export const KOLEOS_TL_ZERO_GRACE_MS = 2000;
export const KOLEOS_TL_STALE_TIMEOUT_MS = 8000;
export const KOLEOS_TL_FLASH_HALF_MS = 200;
export const KOLEOS_TL_MAX_COUNTDOWN_S = 300;

export const KOLEOS_BLE_DEVICE_NAME = 'Koleos-HUD';
export const KOLEOS_BLE_SERVICE_UUID = '7a8c0001-4b3e-4d1a-9f5c-0b1d2e3f4a5b';
export const KOLEOS_BLE_RX_CHAR_UUID = '7a8c0002-4b3e-4d1a-9f5c-0b1d2e3f4a5b';
export const KOLEOS_BLE_TX_CHAR_UUID = '7a8c0003-4b3e-4d1a-9f5c-0b1d2e3f4a5b';

export enum TrafficLightColor {
  NONE = 0,
  RED = 1,
  YELLOW = 2,
  GREEN = 3,
}

export enum TrafficLightPhase {
  NONE = 0,
  WAIT = 1,
  PREEMPT_RED = 2,
  PREEMPT_GREEN = 3,
}

export interface TrafficLightPacket {
  light: TrafficLightColor;
  countdownS: number;
  hasCountdown: boolean;
}

export interface TrafficLightState {
  phase: TrafficLightPhase;
  lastRxMs: number;
  countdownEndMs: number;
  greenStartMs: number;
  preemptStartMs: number;
  rxSeen: boolean;
}

export interface TrafficLightView {
  phase: TrafficLightPhase;
  preempt: boolean;
  flashOn: boolean;
  suppressed: boolean;
  bleConnected: boolean;
  remainingSec: number;
  remainingMs: number;
  greenHoldLeftMs: number;
}

export function createTrafficLightState(): TrafficLightState {
  return {
    phase: TrafficLightPhase.NONE,
    lastRxMs: 0,
    countdownEndMs: 0,
    greenStartMs: 0,
    preemptStartMs: 0,
    rxSeen: false,
  };
}

export function clearTrafficLightState(st: TrafficLightState): void {
  st.phase = TrafficLightPhase.NONE;
  st.lastRxMs = 0;
  st.countdownEndMs = 0;
  st.greenStartMs = 0;
  st.preemptStartMs = 0;
  st.rxSeen = false;
}

function parseLightToken(raw: string): TrafficLightColor | null {
  const t = raw.trim().toLowerCase();
  if (t === 'r' || t === 'red') return TrafficLightColor.RED;
  if (t === 'g' || t === 'green' || t === 'go') return TrafficLightColor.GREEN;
  if (t === 'y' || t === 'yellow' || t === 'amber') return TrafficLightColor.YELLOW;
  if (t === 'c' || t === 'clear' || t === 'none' || t === 'off' || t === '0' || t === 'n') {
    return TrafficLightColor.NONE;
  }
  return null;
}

export function parseTrafficLightPacket(raw: string): TrafficLightPacket | null {
  const s = raw.trim();
  if (!s) return null;

  if (s.startsWith('{')) {
    try {
      const obj = JSON.parse(s) as Record<string, unknown>;
      const rawState = obj.state ?? obj.s ?? obj.light;
      if (typeof rawState !== 'string') return null;
      const light = parseLightToken(rawState);
      if (light === null) return null;
      const rawCd = obj.countdown ?? obj.t ?? obj.sec;
      let countdownS = 0;
      let hasCountdown = false;
      if (typeof rawCd === 'number' && Number.isFinite(rawCd) && rawCd >= 0) {
        countdownS = Math.min(KOLEOS_TL_MAX_COUNTDOWN_S, Math.floor(rawCd));
        hasCountdown = true;
      } else if (typeof rawCd === 'string' && /^\d+$/.test(rawCd.trim())) {
        countdownS = Math.min(KOLEOS_TL_MAX_COUNTDOWN_S, parseInt(rawCd.trim(), 10));
        hasCountdown = true;
      }
      return { light, countdownS, hasCountdown };
    } catch {
      return null;
    }
  }

  if (s === '0') {
    return { light: TrafficLightColor.NONE, countdownS: 0, hasCountdown: false };
  }

  const m = /^([a-zA-Z]+)(?:[\s:,=]*(\d+))?$/.exec(s);
  if (!m) return null;
  const light = parseLightToken(m[1]);
  if (light === null) return null;
  if (m[2] !== undefined) {
    return {
      light,
      countdownS: Math.min(KOLEOS_TL_MAX_COUNTDOWN_S, parseInt(m[2], 10)),
      hasCountdown: true,
    };
  }
  return { light, countdownS: 0, hasCountdown: false };
}

export function applyTrafficLightPacket(
  st: TrafficLightState,
  pkt: TrafficLightPacket,
  nowMs: number,
): void {
  switch (pkt.light) {
    case TrafficLightColor.RED: {
      const cdMs = pkt.hasCountdown ? pkt.countdownS * 1000 : 0;
      st.rxSeen = true;
      st.lastRxMs = nowMs;
      st.countdownEndMs = nowMs + cdMs;
      if (cdMs <= KOLEOS_TL_PREEMPT_THRESHOLD_MS) {
        if (st.phase !== TrafficLightPhase.PREEMPT_RED) {
          st.preemptStartMs = nowMs;
        }
        st.phase = TrafficLightPhase.PREEMPT_RED;
      } else {
        st.phase = TrafficLightPhase.WAIT;
      }
      break;
    }
    case TrafficLightColor.GREEN:
      if (st.phase === TrafficLightPhase.WAIT || st.phase === TrafficLightPhase.PREEMPT_RED) {
        st.phase = TrafficLightPhase.PREEMPT_GREEN;
        st.greenStartMs = nowMs;
        st.lastRxMs = nowMs;
        st.rxSeen = true;
      }
      break;
    case TrafficLightColor.YELLOW:
    case TrafficLightColor.NONE:
    default:
      clearTrafficLightState(st);
      break;
  }
}

export function onTrafficLightDisconnect(st: TrafficLightState): void {
  if (st.phase !== TrafficLightPhase.PREEMPT_GREEN) {
    clearTrafficLightState(st);
  }
}

export function tickTrafficLight(
  st: TrafficLightState,
  nowMs: number,
  suppress: boolean,
  bleConnected: boolean,
): TrafficLightView {
  let remainingMs = 0;
  let remainingSec = 0;
  let greenHoldLeftMs = 0;

  if (st.phase === TrafficLightPhase.WAIT || st.phase === TrafficLightPhase.PREEMPT_RED) {
    if (st.rxSeen && nowMs - st.lastRxMs >= KOLEOS_TL_STALE_TIMEOUT_MS) {
      clearTrafficLightState(st);
    } else {
      const diff = st.countdownEndMs - nowMs;
      if (diff > 0) {
        remainingMs = diff;
        remainingSec = Math.ceil(diff / 1000);
        if (diff <= KOLEOS_TL_PREEMPT_THRESHOLD_MS) {
          if (st.phase !== TrafficLightPhase.PREEMPT_RED) {
            st.phase = TrafficLightPhase.PREEMPT_RED;
            st.preemptStartMs = nowMs;
          }
        } else {
          st.phase = TrafficLightPhase.WAIT;
        }
      } else {
        const over = -diff;
        if (over >= KOLEOS_TL_ZERO_GRACE_MS) {
          clearTrafficLightState(st);
        } else {
          if (st.phase !== TrafficLightPhase.PREEMPT_RED) {
            st.phase = TrafficLightPhase.PREEMPT_RED;
            st.preemptStartMs = nowMs;
          }
        }
      }
    }
  } else if (st.phase === TrafficLightPhase.PREEMPT_GREEN) {
    const elapsed = nowMs - st.greenStartMs;
    if (elapsed >= KOLEOS_TL_GREEN_HOLD_MS) {
      clearTrafficLightState(st);
    } else {
      greenHoldLeftMs = KOLEOS_TL_GREEN_HOLD_MS - elapsed;
    }
  }

  const preempt =
    !suppress &&
    (st.phase === TrafficLightPhase.PREEMPT_RED || st.phase === TrafficLightPhase.PREEMPT_GREEN);
  let flashOn = false;
  if (preempt && st.phase === TrafficLightPhase.PREEMPT_RED) {
    flashOn = Math.floor((nowMs - st.preemptStartMs) / KOLEOS_TL_FLASH_HALF_MS) % 2 === 0;
  } else if (preempt && st.phase === TrafficLightPhase.PREEMPT_GREEN) {
    flashOn = true;
  }

  return {
    phase: st.phase,
    preempt,
    flashOn,
    suppressed: suppress,
    bleConnected,
    remainingSec,
    remainingMs,
    greenHoldLeftMs,
  };
}

export function trafficLightPhaseLabel(phase: TrafficLightPhase): string {
  switch (phase) {
    case TrafficLightPhase.WAIT:
      return 'WAIT';
    case TrafficLightPhase.PREEMPT_RED:
      return 'PREEMPT_RED';
    case TrafficLightPhase.PREEMPT_GREEN:
      return 'PREEMPT_GREEN';
    case TrafficLightPhase.NONE:
    default:
      return 'NONE';
  }
}

export enum BleRemoteState {
  UNPAIRED = 0,
  PAIRING = 1,
  SEARCHING = 2,
  CONNECTING = 3,
  READY = 4,
}

export enum BleRemoteActionType {
  NONE = 0,
  NEXT_PAGE = 1,
  PREV_PAGE = 2,
  HOME_P1 = 3,
  GOTO_PAGE = 4,
}

export interface BleRemoteAction {
  type: BleRemoteActionType;
  pageIdx: number;
}

function parsePageToken(raw: string): BleRemoteAction | null {
  const t = raw.trim().toLowerCase();
  if (!t) return null;
  if (t === 'next' || t === 'nxt' || t === 'pg+' || t === 'page+' || t === 'right') {
    return { type: BleRemoteActionType.NEXT_PAGE, pageIdx: 0 };
  }
  if (t === 'prev' || t === 'prv' || t === 'p' || t === 'pg-' || t === 'page-' || t === 'left') {
    return { type: BleRemoteActionType.PREV_PAGE, pageIdx: 0 };
  }
  if (t === 'home' || t === 'h') {
    return { type: BleRemoteActionType.HOME_P1, pageIdx: 0 };
  }
  if (/^p[1-8]$/.test(t)) {
    return { type: BleRemoteActionType.GOTO_PAGE, pageIdx: Number(t[1]) - 1 };
  }
  if (/^[1-8]$/.test(t)) {
    return { type: BleRemoteActionType.GOTO_PAGE, pageIdx: Number(t) - 1 };
  }
  return null;
}

export function parseBleRemoteCmd(raw: string): BleRemoteAction | null {
  const s = raw.trim();
  if (!s) return null;

  if (s.startsWith('{')) {
    try {
      const obj = JSON.parse(s) as Record<string, unknown>;
      const v = obj.page ?? obj.cmd ?? obj.action;
      if (typeof v === 'string') return parsePageToken(v);
      if (typeof v === 'number' && Number.isInteger(v) && v >= 1 && v <= 8) {
        return { type: BleRemoteActionType.GOTO_PAGE, pageIdx: v - 1 };
      }
      return null;
    } catch {
      return null;
    }
  }

  const m = /^(?:page|cmd)\s*[:=\s]\s*(.+)$/i.exec(s);
  if (m) {
    return parsePageToken(m[1]);
  }
  return parsePageToken(s);
}

