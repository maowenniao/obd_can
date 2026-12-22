// Faithful TypeScript port of firmware/components/koleos_fuel/koleos_fuel.c

export const KOLEOS_TANK_CAPACITY_L = 58.0;
export const KOLEOS_FUEL_MA_WINDOW_MS = 3000;
export const KOLEOS_FUEL_STALE_MS = 1000;
export const KOLEOS_FUEL_LOW_PCT = 15.0;
export const KOLEOS_FUEL_CRIT_PCT = 8.0;
export const KOLEOS_FUEL_MAX_SAMPLES = 32;

export enum FuelLevel {
  MISSING = 'MISSING',
  OK = 'OK',
  LOW = 'LOW',
  CRITICAL = 'CRITICAL',
}

interface FuelSample {
  liters: number;
  tMs: number;
}

export interface FuelFilter {
  tankCapacityL: number;
  windowMs: number;
  staleMs: number;
  lowPct: number;
  critPct: number;
  samples: FuelSample[];
  displayValid: boolean;
  displayL: number;
  displayPct: number;
  level: FuelLevel;
  numericLocked: boolean;
  lockedL: number;
  lockedPct: number;
  lastValidMs: number;
  haveSample: boolean;
}

export interface FuelView {
  showNumeric: boolean;
  showDashes: boolean;
  liters: number;
  percent: number;
  level: FuelLevel;
  amber: boolean;
  red: boolean;
  numericLocked: boolean;
}

export function createFuelFilter(
  tankL = KOLEOS_TANK_CAPACITY_L,
  windowMs = KOLEOS_FUEL_MA_WINDOW_MS,
  staleMs = KOLEOS_FUEL_STALE_MS,
  lowPct = KOLEOS_FUEL_LOW_PCT,
  critPct = KOLEOS_FUEL_CRIT_PCT,
): FuelFilter {
  return {
    tankCapacityL: tankL > 1.0 ? tankL : KOLEOS_TANK_CAPACITY_L,
    windowMs: windowMs >= 2000 && windowMs <= 5000 ? windowMs : KOLEOS_FUEL_MA_WINDOW_MS,
    staleMs: staleMs || KOLEOS_FUEL_STALE_MS,
    lowPct,
    critPct,
    samples: [],
    displayValid: false,
    displayL: 0,
    displayPct: 0,
    level: FuelLevel.MISSING,
    numericLocked: false,
    lockedL: 0,
    lockedPct: 0,
    lastValidMs: 0,
    haveSample: false,
  };
}

export function fuelPercent(liters: number, tankL: number): number {
  if (tankL <= 0) return 0;
  return Math.max(0, Math.min(100, (liters / tankL) * 100));
}

function dropOld(f: FuelFilter, nowMs: number): void {
  while (f.samples.length > 0 && nowMs - f.samples[0].tMs > f.windowMs) {
    f.samples.shift();
  }
}

function average(f: FuelFilter): number {
  if (f.samples.length === 0) return 0;
  let sum = 0;
  for (const s of f.samples) sum += s.liters;
  return sum / f.samples.length;
}

function classify(f: FuelFilter): void {
  if (!f.displayValid) {
    f.level = FuelLevel.MISSING;
    f.numericLocked = false;
    return;
  }
  f.displayPct = fuelPercent(f.displayL, f.tankCapacityL);
  if (f.displayPct < f.critPct) {
    f.level = FuelLevel.CRITICAL;
    if (!f.numericLocked) {
      f.numericLocked = true;
      f.lockedL = f.displayL;
      f.lockedPct = f.displayPct;
    }
  } else if (f.displayPct < f.lowPct) {
    f.level = FuelLevel.LOW;
    f.numericLocked = false;
  } else {
    f.level = FuelLevel.OK;
    f.numericLocked = false;
  }
}

export function fuelTick(f: FuelFilter, nowMs: number): void {
  dropOld(f, nowMs);
  if (!f.haveSample || nowMs - f.lastValidMs > f.staleMs) {
    f.displayValid = false;
    f.level = FuelLevel.MISSING;
    f.numericLocked = false;
    return;
  }
  if (f.samples.length > 0) {
    f.displayL = average(f);
    f.displayValid = true;
    classify(f);
  }
}

export function fuelPush(f: FuelFilter, nowMs: number, rawValid: boolean, liters: number): void {
  if (!rawValid || liters < 0 || !Number.isFinite(liters)) {
    fuelTick(f, nowMs);
    return;
  }
  if (f.samples.length >= KOLEOS_FUEL_MAX_SAMPLES) {
    f.samples.shift();
  }
  f.samples.push({ liters, tMs: nowMs });
  f.haveSample = true;
  f.lastValidMs = nowMs;
  dropOld(f, nowMs);
  f.displayL = average(f);
  f.displayValid = true;
  classify(f);
}

export function fuelView(f: FuelFilter): FuelView {
  if (!f.displayValid || f.level === FuelLevel.MISSING) {
    return {
      showNumeric: false,
      showDashes: true,
      liters: 0,
      percent: 0,
      level: f.level,
      amber: false,
      red: false,
      numericLocked: false,
    };
  }
  const locked = f.numericLocked;
  return {
    showNumeric: true,
    showDashes: false,
    liters: locked ? f.lockedL : f.displayL,
    percent: locked ? f.lockedPct : f.displayPct,
    level: f.level,
    amber: f.level === FuelLevel.LOW,
    red: f.level === FuelLevel.CRITICAL,
    numericLocked: locked,
  };
}
