// TypeScript mirror of koleos_stats.c — Daily Driving Duration & Mileage Tracker

export const KOLEOS_STATS_DAYS = 7;
export const KOLEOS_STATS_STORAGE_KEY = 'koleos_daily_stats_v1';

export interface DayStat {
  ymd: number; // YYYYMMDD
  distanceM: number;
  driveSec: number;
  maxSpeedX10: number;
  trips: number;
}

export interface DrivingStatsState {
  days: DayStat[]; // Chronological oldest..newest, up to 7 days
  lastTickMs: number;
  haveTick: boolean;
  fracM: number;
  fracMs: number;
  tripActive: boolean;
  offIdleMs: number;
  tripDistanceM: number;
  tripSec: number;
}

export function localYmd(d = new Date()): number {
  return d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate();
}

export function offsetYmd(daysAgo: number, base = new Date()): number {
  const d = new Date(base.getFullYear(), base.getMonth(), base.getDate() - daysAgo);
  return localYmd(d);
}

export function formatYmdShort(ymd: number): string {
  if (!ymd) return '--/--';
  const m = Math.floor((ymd % 10000) / 100);
  const day = ymd % 100;
  return `${String(m).padStart(2, '0')}/${String(day).padStart(2, '0')}`;
}

export function formatDurationCompact(sec: number): string {
  const s = Math.max(0, Math.floor(sec));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  if (h > 0) return `${h}h ${String(m).padStart(2, '0')}m`;
  return `${m}m`;
}

export function formatDurationClock(sec: number): string {
  const s = Math.max(0, Math.floor(sec));
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const rem = s % 60;
  if (h > 0) return `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}`;
  return `${String(m).padStart(2, '0')}:${String(rem).padStart(2, '0')}`;
}

export function createDrivingStats(seedDemoHistory = true): DrivingStatsState {
  const today = localYmd();
  if (typeof window !== 'undefined') {
    try {
      const raw = window.localStorage.getItem(KOLEOS_STATS_STORAGE_KEY);
      if (raw) {
        const parsed = JSON.parse(raw) as { days?: DayStat[] };
        if (Array.isArray(parsed.days) && parsed.days.length > 0) {
          const validDays = parsed.days
            .slice(-KOLEOS_STATS_DAYS)
            .map((d) => ({
              ymd: Number(d.ymd) || 0,
              distanceM: Math.max(0, Number(d.distanceM) || 0),
              driveSec: Math.max(0, Number(d.driveSec) || 0),
              maxSpeedX10: Math.max(0, Number(d.maxSpeedX10) || 0),
              trips: Math.max(0, Number(d.trips) || 0),
            }));
          const s: DrivingStatsState = {
            days: validDays,
            lastTickMs: 0,
            haveTick: false,
            fracM: 0,
            fracMs: 0,
            tripActive: false,
            offIdleMs: 0,
            tripDistanceM: 0,
            tripSec: 0,
          };
          ensureDay(s, today);
          return s;
        }
      }
    } catch {
      // Ignore corrupt localStorage and rebuild
    }
  }

  if (!seedDemoHistory) {
    return {
      days: [{ ymd: today, distanceM: 0, driveSec: 0, maxSpeedX10: 0, trips: 0 }],
      lastTickMs: 0,
      haveTick: false,
      fracM: 0,
      fracMs: 0,
      tripActive: false,
      offIdleMs: 0,
      tripDistanceM: 0,
      tripSec: 0,
    };
  }

  return createSampleWeekStats();
}

export function createSampleWeekStats(): DrivingStatsState {
  const samples = [
    { ago: 6, distanceM: 28400, driveSec: 2580, maxSpeedX10: 940, trips: 2 },
    { ago: 5, distanceM: 19200, driveSec: 1920, maxSpeedX10: 820, trips: 2 },
    { ago: 4, distanceM: 46700, driveSec: 3660, maxSpeedX10: 1120, trips: 3 },
    { ago: 3, distanceM: 14800, driveSec: 1620, maxSpeedX10: 740, trips: 2 },
    { ago: 2, distanceM: 61500, driveSec: 4380, maxSpeedX10: 1180, trips: 2 },
    { ago: 1, distanceM: 32900, driveSec: 2880, maxSpeedX10: 980, trips: 2 },
    { ago: 0, distanceM: 12400, driveSec: 1140, maxSpeedX10: 860, trips: 1 },
  ];
  return {
    days: samples.map((x) => ({
      ymd: offsetYmd(x.ago),
      distanceM: x.distanceM,
      driveSec: x.driveSec,
      maxSpeedX10: x.maxSpeedX10,
      trips: x.trips,
    })),
    lastTickMs: 0,
    haveTick: false,
    fracM: 0,
    fracMs: 0,
    tripActive: true,
    offIdleMs: 0,
    tripDistanceM: 12400,
    tripSec: 1140,
  };
}

function ensureDay(s: DrivingStatsState, ymd: number): void {
  if (s.days.length === 0) {
    s.days.push({ ymd, distanceM: 0, driveSec: 0, maxSpeedX10: 0, trips: 0 });
    return;
  }
  const cur = s.days[s.days.length - 1];
  if (ymd === 0 || cur.ymd === ymd) return;
  if (cur.ymd === 0) {
    cur.ymd = ymd;
    return;
  }
  if (s.days.length >= KOLEOS_STATS_DAYS) {
    s.days.shift();
  }
  s.days.push({ ymd, distanceM: 0, driveSec: 0, maxSpeedX10: 0, trips: 0 });
  s.fracM = 0;
  s.fracMs = 0;
  s.tripActive = false;
  s.tripDistanceM = 0;
  s.tripSec = 0;
}

export function stepDrivingStats(
  s: DrivingStatsState,
  nowMs: number,
  ymd: number,
  speedValid: boolean,
  speedKmh: number,
  rpmValid: boolean,
  rpm: number,
): boolean {
  ensureDay(s, ymd);
  if (!s.haveTick) {
    s.lastTickMs = nowMs;
    s.haveTick = true;
    return false;
  }
  let dtMs = nowMs >= s.lastTickMs ? nowMs - s.lastTickMs : 0;
  s.lastTickMs = nowMs;
  if (dtMs === 0) return false;
  if (dtMs > 2000) dtMs = 2000;

  const spd = speedValid && Number.isFinite(speedKmh) && speedKmh >= 0
    ? Math.min(260, speedKmh)
    : 0;
  const moving = speedValid && Number.isFinite(speedKmh) && spd >= 1.5;
  const engineOn = rpmValid && Number.isFinite(rpm) && rpm >= 300;
  const driving = moving || engineOn;
  const today = s.days[s.days.length - 1];
  let changed = false;

  if (driving) {
    s.offIdleMs = 0;
    s.fracMs += dtMs;
    while (s.fracMs >= 1000) {
      s.fracMs -= 1000;
      today.driveSec += 1;
      s.tripSec += 1;
      changed = true;
    }
  } else {
    s.offIdleMs += dtMs;
    if (s.offIdleMs >= 5000) {
      s.tripActive = false;
      s.tripDistanceM = 0;
      s.tripSec = 0;
    }
  }

  if (moving) {
    s.fracM += (spd / 3.6) * (dtMs * 0.001);
    if (s.fracM >= 1) {
      const whole = Math.floor(s.fracM);
      s.fracM -= whole;
      today.distanceM += whole;
      s.tripDistanceM += whole;
      changed = true;
    }
    const spdX10 = Math.round(spd * 10);
    if (spdX10 > today.maxSpeedX10) {
      today.maxSpeedX10 = spdX10;
      changed = true;
    }
    if (!s.tripActive && spd >= 3.0) {
      s.tripActive = true;
      today.trips += 1;
      changed = true;
    }
  }

  return changed;
}

export function saveDrivingStats(s: DrivingStatsState): void {
  if (typeof window === 'undefined') return;
  try {
    window.localStorage.setItem(
      KOLEOS_STATS_STORAGE_KEY,
      JSON.stringify({ days: s.days.slice(-KOLEOS_STATS_DAYS) }),
    );
  } catch {
    // Ignore storage quota errors
  }
}

export function resetTodayDrivingStats(s: DrivingStatsState, ymd = localYmd()): void {
  ensureDay(s, ymd);
  s.days[s.days.length - 1] = { ymd, distanceM: 0, driveSec: 0, maxSpeedX10: 0, trips: 0 };
  s.fracM = 0;
  s.fracMs = 0;
  s.tripActive = false;
  s.tripDistanceM = 0;
  s.tripSec = 0;
  saveDrivingStats(s);
}

export function statsWeekTotals(s: DrivingStatsState): {
  distanceM: number;
  driveSec: number;
  maxSpeedX10: number;
  trips: number;
} {
  let distanceM = 0;
  let driveSec = 0;
  let maxSpeedX10 = 0;
  let trips = 0;
  for (const d of s.days) {
    distanceM += d.distanceM;
    driveSec += d.driveSec;
    trips += d.trips;
    if (d.maxSpeedX10 > maxSpeedX10) maxSpeedX10 = d.maxSpeedX10;
  }
  return { distanceM, driveSec, maxSpeedX10, trips };
}

export function dayAvgKmh(d: DayStat): number {
  if (d.driveSec < 10 || d.distanceM === 0) return 0;
  return (d.distanceM / 1000) / (d.driveSec / 3600);
}
