export const KOLEOS_BOOT_DURATION_MS = 3000;

export type FunMode = 'buddy' | 'hydro';

export type CompanionMood = 'calm' | 'cruise' | 'sport' | 'brake' | 'sleepy' | 'happy';

export interface BootAnimState {
  active: boolean;
  progress: number; // 0..1
  ringPct: number; // 0..100
  scalePct: number; // 68..100
  glintPos: number; // -1..1
  textOpa: number; // 0..1
  overlayOpa: number; // 0..1
}

export interface ShutdownAnimState {
  active: boolean;
  bgOpa: number; // 0..1
  logoOpa: number; // 0..1
  scalePct: number; // 86..104
}

export interface CompanionState {
  x: number;
  y: number;
  vx: number;
  vy: number;
  tiltDeg: number;
  sloshDeg: number;
  sloshVel: number;
  wavePhase: number;
  idleSec: number;
  blinkSec: number;
  petSec: number;
  hopY: number;
  hopVel: number;
  lookX: number;
  lookY: number;
  petCount: number;
  blinking: boolean;
  mood: CompanionMood;
}

function clamp(v: number, lo: number, hi: number): number {
  if (!Number.isFinite(v)) return 0;
  return v < lo ? lo : v > hi ? hi : v;
}

export function evalBootAnim(elapsedMs: number): BootAnimState {
  if (elapsedMs >= KOLEOS_BOOT_DURATION_MS) {
    return {
      active: false,
      progress: 1,
      ringPct: 100,
      scalePct: 100,
      glintPos: 1,
      textOpa: 1,
      overlayOpa: 0,
    };
  }
  const e = Math.max(0, elapsedMs);
  const rp = clamp(e / 750, 0, 1);
  const re = 1 - (1 - rp) * (1 - rp) * (1 - rp);

  const sp = clamp(e / 800, 0, 1);
  const se = 1 - (1 - sp) * (1 - sp);

  const gp = clamp((e - 750) / 1200, 0, 1);
  const tp = clamp((e - 700) / 550, 0, 1);

  let overlayOpa = 1;
  if (e > 2350) {
    const fp = clamp((e - 2350) / 650, 0, 1);
    overlayOpa = 1 - fp * fp;
  }

  return {
    active: true,
    progress: e / KOLEOS_BOOT_DURATION_MS,
    ringPct: Math.round(re * 100),
    scalePct: Math.round(68 + se * 32),
    glintPos: -1 + gp * 2,
    textOpa: tp,
    overlayOpa,
  };
}

export function evalShutdownAnim(fadePct: number, sleepState: boolean): ShutdownAnimState {
  if (sleepState) {
    return { active: true, bgOpa: 1, logoOpa: 0, scalePct: 86 };
  }
  const p = clamp((100 - fadePct) / 100, 0, 1);
  const bp = clamp(p / 0.22, 0, 1);
  let logoOpa = 1;
  let scalePct = 100;
  if (p <= 0.22) {
    const le = 1 - (1 - bp) * (1 - bp);
    logoOpa = le;
    scalePct = Math.round(104 - 4 * bp);
  } else if (p <= 0.42) {
    logoOpa = 1;
    scalePct = 100;
  } else {
    const fp = clamp((p - 0.42) / 0.58, 0, 1);
    const fe = fp * fp;
    logoOpa = 1 - fe;
    scalePct = Math.round(100 - 14 * fe);
  }
  return { active: true, bgOpa: bp, logoOpa, scalePct };
}

export function createCompanion(): CompanionState {
  return {
    x: 0,
    y: 0,
    vx: 0,
    vy: 0,
    tiltDeg: 0,
    sloshDeg: 0,
    sloshVel: 0,
    wavePhase: 0,
    idleSec: 0,
    blinkSec: 0,
    petSec: 0,
    hopY: 0,
    hopVel: 0,
    lookX: 0,
    lookY: 0,
    petCount: 0,
    blinking: false,
    mood: 'calm',
  };
}

export function petCompanion(c: CompanionState): void {
  c.petSec = 1.55;
  c.idleSec = 0;
  c.hopVel = -5.6;
  c.petCount += 1;
  c.mood = 'happy';
}

export function splashCompanion(c: CompanionState): void {
  const dir = c.sloshVel >= 0 ? -1 : 1;
  c.sloshVel = clamp(c.sloshVel + dir * 165, -260, 260);
  c.idleSec = 0;
}

export function stepCompanion(
  c: CompanionState,
  dtS: number,
  latG: number,
  lonG: number,
  speedKmh: number,
  valid: boolean,
): void {
  const dt = clamp(dtS, 0.005, 0.12);
  const lg = valid ? clamp(latG, -1.6, 1.6) : 0;
  const ng = valid ? clamp(lonG, -1.6, 1.6) : 0;
  const spd = Number.isFinite(speedKmh) && speedKmh > 0 ? speedKmh : 0;
  const totalG = Math.hypot(lg, ng);

  const tx = clamp(-lg * 0.72, -0.82, 0.82);
  const ty = clamp(-ng * 0.65, -0.78, 0.78);
  const k = 34;
  const damp = 7.4;

  c.vx += ((tx - c.x) * k - c.vx * damp) * dt;
  c.vy += ((ty - c.y) * k - c.vy * damp) * dt;
  c.x += c.vx * dt;
  c.y += c.vy * dt;

  const r = Math.hypot(c.x, c.y);
  if (r > 0.86) {
    const inv = 0.86 / r;
    c.x *= inv;
    c.y *= inv;
    c.vx *= 0.4;
    c.vy *= 0.4;
  }

  const targetTilt = clamp(-lg * 24, -26, 26);
  c.tiltDeg += (targetTilt - c.tiltDeg) * clamp(dt * 9, 0, 1);

  c.hopVel += (-c.hopY * 92 - c.hopVel * 9) * dt;
  c.hopY = clamp(c.hopY + c.hopVel * dt, -1, 1);

  const tgtLx = totalG >= 0.08 ? clamp(-lg * 1.15, -1, 1) : Math.sin(c.wavePhase * 0.45) * 0.45;
  const tgtLy = totalG >= 0.08 ? clamp(-ng * 1.05, -1, 1) : Math.cos(c.wavePhase * 0.35) * 0.22;
  const gazeAlpha = clamp(dt * 11, 0, 1);
  c.lookX += (tgtLx - c.lookX) * gazeAlpha;
  c.lookY += (tgtLy - c.lookY) * gazeAlpha;

  const sloshTgt = clamp(-lg * 30 - ng * 6, -36, 36);
  c.sloshVel += ((sloshTgt - c.sloshDeg) * 28 - c.sloshVel * 2.8) * dt;
  c.sloshDeg = clamp(c.sloshDeg + c.sloshVel * dt, -38, 38);

  c.wavePhase += (2.6 + totalG * 5.0 + (c.petSec > 0 ? 4.2 : 0)) * dt;
  if (c.wavePhase >= Math.PI * 2) c.wavePhase -= Math.PI * 2;

  if (c.petSec > 0) {
    c.petSec = clamp(c.petSec - dt, 0, 2.0);
  }

  if (spd < 1.5 && totalG < 0.12 && c.petSec <= 0) {
    c.idleSec = clamp(c.idleSec + dt, 0, 30);
  } else {
    c.idleSec = 0;
  }

  c.blinkSec += dt;
  if (c.blinkSec >= 3.8) c.blinkSec -= 3.8;
  c.blinking = c.blinkSec >= 3.60;

  if (ng <= -0.38) {
    c.mood = 'brake';
  } else if (c.petSec > 0) {
    c.mood = 'happy';
  } else if (totalG >= 0.55) {
    c.mood = 'sport';
  } else if (c.idleSec >= 3.0) {
    c.mood = 'sleepy';
  } else if (spd >= 15) {
    c.mood = 'cruise';
  } else {
    c.mood = 'calm';
  }
}

export function moodLabel(mood: CompanionMood): string {
  switch (mood) {
    case 'cruise':
      return 'CRUISE';
    case 'sport':
      return 'SPORT!';
    case 'brake':
      return 'BRAKE!';
    case 'sleepy':
      return 'SLEEPY';
    case 'happy':
      return 'HAPPY ♥';
    case 'calm':
    default:
      return 'CALM';
  }
}
