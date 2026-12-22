// Faithful TypeScript port of firmware/components/koleos_imu/koleos_imu_math.c

export const KOLEOS_IMU_RANGE_G = 4.0;
export const KOLEOS_IMU_LSB_PER_G_4G = 8192.0;
export const KOLEOS_IMU_EMA_ALPHA = 0.22;
export const KOLEOS_IMU_DIAL_MAX_G = 1.5;

export interface ImuFilter {
  biasLat: number;
  biasLon: number;
  latG: number;
  lonG: number;
  totalG: number;
  peakLatG: number;
  peakLonG: number;
  peakTotalG: number;
  emaPrimed: boolean;
  tared: boolean;
  valid: boolean;
}

export function createImuFilter(): ImuFilter {
  return {
    biasLat: 0,
    biasLon: 0,
    latG: 0,
    lonG: 0,
    totalG: 0,
    peakLatG: 0,
    peakLonG: 0,
    peakTotalG: 0,
    emaPrimed: false,
    tared: false,
    valid: false,
  };
}

export function imuEma(prev: number, sample: number, alpha = KOLEOS_IMU_EMA_ALPHA): number {
  const a = Math.max(0, Math.min(1, alpha));
  return prev + a * (sample - prev);
}

export function imuTotalG(latG: number, lonG: number): number {
  return Math.sqrt(latG * latG + lonG * lonG);
}

export function imuClampG(latG: number, lonG: number, maxG = KOLEOS_IMU_DIAL_MAX_G): [number, number] {
  let lat = Number.isFinite(latG) ? latG : 0;
  let lon = Number.isFinite(lonG) ? lonG : 0;
  const max = Number.isFinite(maxG) && maxG > 0 ? maxG : 0;
  const mag = imuTotalG(lat, lon);
  if (mag > max && mag > 0) {
    const s = max / mag;
    lat *= s;
    lon *= s;
  }
  return [lat, lon];
}

export function imuFilterPushVehicle(f: ImuFilter, rawLatG: number, rawLonG: number): void {
  const lat = rawLatG - f.biasLat;
  const lon = rawLonG - f.biasLon;
  if (!f.emaPrimed) {
    f.latG = lat;
    f.lonG = lon;
    f.emaPrimed = true;
  } else {
    f.latG = imuEma(f.latG, lat, KOLEOS_IMU_EMA_ALPHA);
    f.lonG = imuEma(f.lonG, lon, KOLEOS_IMU_EMA_ALPHA);
  }
  f.totalG = imuTotalG(f.latG, f.lonG);
  f.valid = true;
  f.tared = true;
  const alat = Math.abs(f.latG);
  const alon = Math.abs(f.lonG);
  if (alat > f.peakLatG) f.peakLatG = alat;
  if (alon > f.peakLonG) f.peakLonG = alon;
  if (f.totalG > f.peakTotalG) f.peakTotalG = f.totalG;
}

export function imuFilterTare(f: ImuFilter): void {
  f.biasLat += f.latG;
  f.biasLon += f.lonG;
  f.latG = 0;
  f.lonG = 0;
  f.totalG = 0;
  f.emaPrimed = false;
  f.tared = true;
}

export function imuFilterResetPeaks(f: ImuFilter): void {
  f.peakLatG = 0;
  f.peakLonG = 0;
  f.peakTotalG = 0;
}

export function imuDemoG(nowMs: number): [number, number] {
  const t = nowMs / 1000.0;
  let lon = 0.38 * Math.sin(t * 0.55) + 0.16 * Math.sin(t * 1.27 + 0.4);
  let lat = 0.58 * Math.sin(t * 0.37 + 0.9) + 0.22 * Math.sin(t * 0.19);
  const burst = 0.55 * Math.sin(t * 0.21);
  if (burst > 0) {
    lat += burst * 0.7;
    lon -= burst * 0.35;
  } else {
    lon += -burst * 0.45;
  }
  return [lat, lon];
}
