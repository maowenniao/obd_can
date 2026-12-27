// Faithful TypeScript port of firmware/components/koleos_protocol/koleos_protocol.c

export const KOLEOS_CAN_BITRATE_KBPS = 500;
export const KOLEOS_CAN_MAX_DLC = 8;

// Passive IDs from 15_40__CAN_V_M5H_v6.0 (xZJ)
export const KOLEOS_ID_ENGINE = 0x15c;
export const KOLEOS_ID_PT_SETPOINT = 0x15a;
export const KOLEOS_ID_STEERING = 0x0e1;
export const KOLEOS_ID_WHEEL_FRONT = 0x29a;
export const KOLEOS_ID_WHEEL_REAR = 0x1de;
export const KOLEOS_ID_GEAR_LEVER = 0x18d;
export const KOLEOS_ID_RANGE = 0x194;
export const KOLEOS_ID_GEAR_DISPLAY = 0x41f;
export const KOLEOS_ID_COOLANT = 0x411;
export const KOLEOS_ID_FUEL_INJ = 0x412;
export const KOLEOS_ID_ODOMETER = 0x36f;
export const KOLEOS_ID_FUEL = 0x44e;
export const KOLEOS_ID_TPMS = 0x549;
export const KOLEOS_ID_SOC = 0x224;
export const KOLEOS_ID_BATT_VOLT = 0x450;
export const KOLEOS_ID_CVT_OIL = 0x3a8;
export const KOLEOS_ID_CLUSTER_R4 = 0x2be;
export const KOLEOS_ID_LIGHT_STATUS = 0x453;
export const KOLEOS_ID_BRAKE_STATUS = 0x454;
export const KOLEOS_ID_TURN_FLASH = 0x458;
export const KOLEOS_ID_BCM_STATUS_R1 = 0x459;
export const KOLEOS_ID_USER_PREF_R2 = 0x503;
export const KOLEOS_ID_MM_MMI_R1 = 0x529;
export const KOLEOS_ID_DISTANCE_TOTAL = 0x573;
export const KOLEOS_ID_DRIVE_MODE = 0x45a;
export const KOLEOS_ID_START_STOP = 0x460;
export const KOLEOS_ID_SEATBELT = 0x583;
export const KOLEOS_ID_EPB = 0x5d9;

export const KOLEOS_UDS_ECM_REQ = 0x7e0;
export const KOLEOS_UDS_ECM_RSP = 0x7e8;
export const KOLEOS_UDS_TCM_REQ = 0x7e1;
export const KOLEOS_UDS_TCM_RSP = 0x7e9;
export const KOLEOS_UDS_BCM_REQ = 0x745;
export const KOLEOS_UDS_BCM_RSP = 0x765;
export const KOLEOS_UDS_USM_REQ = 0x74d;
export const KOLEOS_UDS_USM_RSP = 0x76d;
export const KOLEOS_UDS_CLUSTER_REQ = 0x743;
export const KOLEOS_UDS_CLUSTER_RSP = 0x763;

export const KOLEOS_UDS_SID_READ = 0x22;
export const KOLEOS_UDS_SID_POS = 0x62;
export const KOLEOS_UDS_SID_NEG = 0x7f;

export const KOLEOS_DID_TCM_CVT_OIL = 0x110c;
export const KOLEOS_DID_TCM_GEAR = 0x1119;
export const KOLEOS_DID_BCM_PRESS_0 = 0x800a;
export const KOLEOS_DID_BCM_PRESS_1 = 0x8012;
export const KOLEOS_DID_BCM_PRESS_2 = 0x8019;
export const KOLEOS_DID_BCM_PRESS_3 = 0x8020;
export const KOLEOS_DID_BCM_TEMP_0 = 0x800b;
export const KOLEOS_DID_BCM_TEMP_1 = 0x8013;
export const KOLEOS_DID_BCM_TEMP_2 = 0x801a;
export const KOLEOS_DID_BCM_TEMP_3 = 0x8021;
export const KOLEOS_DID_BCM_TPMS_STATE = 0x40ee;
export const KOLEOS_DID_BCM_TPMS_POS = 0x4102;
export const KOLEOS_DID_USM_SOC = 0x6037;
export const KOLEOS_DID_USM_VOLT = 0x6005;
export const KOLEOS_DID_ECM_RPM = 0x1201;
export const KOLEOS_DID_ECM_COOLANT = 0x1101;
export const KOLEOS_DID_ECM_VOLT = 0x1103;
export const KOLEOS_DID_ECM_PEDAL = 0x117c;
export const KOLEOS_DID_ECM_TORQUE = 0x2004;
export const KOLEOS_DID_ECM_SOC = 0x2958;
export const KOLEOS_DID_ECM_SPEED = 0x121a;
export const KOLEOS_DID_CLUSTER_ODO = 0x0207;

export const KOLEOS_TPMS_OFFLINE_RAW = 0xff;
export const KOLEOS_TPMS_UDS_PRESS_INVALID = 0x03ff;
export const KOLEOS_TPMS_UDS_TEMP_INVALID = 0x7f;
export const KOLEOS_STEER_INVALID_RAW = 0xffff;
export const KOLEOS_DISTANCE_TOTAL_INVALID = 0x0fffffff;
export const KOLEOS_TIRE_FL = 0;
export const KOLEOS_TIRE_FR = 1;
export const KOLEOS_TIRE_RR = 2;
export const KOLEOS_TIRE_RL = 3;
export const KOLEOS_TIRE_COUNT = 4;
export const KOLEOS_TPMS_SLOT_COUNT = 4;

// Passive sample stays preferred over UDS fallback for 1 s.
export const KOLEOS_PASSIVE_HOLD_US = 1_000_000;
export const KOLEOS_FUEL_INJ_WINDOW_US = 1_000_000;
export const KOLEOS_FUEL_INJ_GAP_US = 5_000_000;
export const KOLEOS_FUEL_INJ_LSB_TO_LPH = 0.288;

export enum KoleosGear {
  P = 0,
  R = 1,
  N = 2,
  D = 3,
  M = 4,
  S = 5,
  L = 6,
  M1 = 16,
  M2 = 17,
  M3 = 18,
  M4 = 19,
  M5 = 20,
  M6 = 21,
  M7 = 22,
  M8 = 23,
  UNKNOWN = 0xff,
}

export enum KoleosClusterSkin {
  ECO = 0,
  COMFORT = 1,
  NORMAL = 2,
  DYNAMIC = 3,
}

export enum KoleosDriveMode {
  UNKNOWN = 0,
  ECO = 1,
  COMFORT = 2,
  NEUTRAL = 3,
  SPORT = 4,
  PERSO = 5,
}

export const KOLEOS_AMBI_COLOR_COUNT = 5;

export enum KoleosUdsStatus {
  OK = 'OK',
  NEGATIVE = 'NEGATIVE',
  MALFORMED = 'MALFORMED',
  DID_MISMATCH = 'DID_MISMATCH',
}

export interface SigFloat {
  valid: boolean;
  value: number;
}

export interface SigU32 {
  valid: boolean;
  value: number;
}

export interface KoleosTire {
  online: boolean;
  pressureValid: boolean;
  tempValid: boolean;
  pressureBar: number;
  tempC: number;
  pressureRaw: number;
  status: number;
}

export interface KoleosTpmsSlot {
  pressureValid: boolean;
  tempValid: boolean;
  pressureBar: number;
  tempC: number;
  pressureRaw: number;
  tempRaw: number;
}

export interface VehicleTelemetry {
  lastRxUs: number;
  frameCount: number;

  rpm: SigFloat;
  accelPct: SigFloat;
  torqueNm: SigFloat;
  ptSetpointPct: SigFloat;
  wheelFrRpm: SigFloat;
  wheelFlRpm: SigFloat;
  wheelRrRpm: SigFloat;
  wheelRlRpm: SigFloat;
  speedKmh: SigFloat;
  refSpeedKmh: SigFloat;
  steerDeg: SigFloat;
  steerRateDps: SigFloat;
  gearValid: boolean;
  gear: KoleosGear;
  coolantC: SigFloat;
  fuelInjMm3: SigFloat;
  fuelRateLph: SigFloat;
  odometerKm: SigU32;
  fuelRawL: SigFloat;

  clusterSkinValid: boolean;
  clusterSkin: KoleosClusterSkin;
  dimmerPct: SigFloat;
  ambiColorValid: boolean;
  ambiColor: number; // 1..15 from 0x529 AmbiLightColorStatus
  ambiIntensityPct: SigFloat;
  dayNightValid: boolean;
  isNight: boolean;

  brakeValid: boolean;
  brakePressed: boolean;
  seatbeltValid: boolean;
  seatbeltUnfastened: boolean;
  epbValid: boolean;
  epbApplied: boolean;
  turnLeftValid: boolean;
  turnLeftOn: boolean;
  turnRightValid: boolean;
  turnRightOn: boolean;
  hazardValid: boolean;
  hazardOn: boolean;
  lightsValid: boolean;
  lightPosOn: boolean;
  lightLowOn: boolean;
  lightHighOn: boolean;
  cruiseValid: boolean;
  cruiseMode: 0 | 1 | 2;
  startStopValid: boolean;
  startStopOff: boolean;
  driveModeValid: boolean;
  driveMode: 0 | 1 | 2 | 3 | 4 | 5;
  swcValid: boolean;
  swcPlus: boolean;
  swcMinus: boolean;
  swcSetValid: boolean;
  swcSetKmh: number;
  swcNextSeq: number;
  swcPrevSeq: number;
  ecoBtnFlagValid: boolean;
  ecoBtnFlagOn: boolean;
  ecoBtnPulseSeq: number;

  tire: [KoleosTire, KoleosTire, KoleosTire, KoleosTire];
  tpmsSlot: [KoleosTpmsSlot, KoleosTpmsSlot, KoleosTpmsSlot, KoleosTpmsSlot];
  tpmsStateValid: boolean;
  tpmsState: [number, number, number, number];
  tpmsPosValid: boolean;
  tpmsPos: [number, number, number, number];

  batterySocPct: SigFloat;
  cvtOilC: SigFloat;
  moduleVoltageV: SigFloat;

  latG: number;
  lonG: number;
  totalG: number;
  peakLatG: number;
  peakLonG: number;
  peakTotalG: number;
  imuValid: boolean;

  maxCoolantValid: boolean;
  maxCoolantC: number;
  maxCvtValid: boolean;
  maxCvtC: number;
  tripVoltageValid: boolean;
  tripVoltageV: number;

  passiveRpmUs: number;
  passiveAccelUs: number;
  passiveTorqueUs: number;
  passiveSpeedUs: number;
  passiveCoolantUs: number;
  passiveOdoUs: number;
  passiveSocUs: number;
  passiveVoltUs: number;
  passiveCvtUs: number;
  passiveGearUs: number;
  passiveTpmsUs: number;
  passiveSkinStatusUs: number;
  passiveDimmerStatusUs: number;
  passiveDaynightClusterUs: number;
  passiveBrakeUs: number;
  passiveEpbUs: number;
  fuelInjPrevValid: boolean;
  fuelInjPrevRaw: number;
  fuelInjAccRaw: number;
  fuelInjPrevUs: number;
  usmSocUs: number;
  usmVoltUs: number;
}

export interface UdsJob {
  reqId: number;
  rspId: number;
  did: number;
  minPayload: number;
  ecu: string;
  desc: string;
}

export const KOLEOS_UDS_JOBS: readonly UdsJob[] = [
  { reqId: KOLEOS_UDS_TCM_REQ, rspId: KOLEOS_UDS_TCM_RSP, did: KOLEOS_DID_TCM_CVT_OIL, minPayload: 1, ecu: 'TCM', desc: 'CVT oil temp' },
  { reqId: KOLEOS_UDS_TCM_REQ, rspId: KOLEOS_UDS_TCM_RSP, did: KOLEOS_DID_TCM_GEAR, minPayload: 1, ecu: 'TCM', desc: 'Gear display' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_PRESS_0, minPayload: 2, ecu: 'BCM', desc: 'TPMS press slot 0' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_PRESS_1, minPayload: 2, ecu: 'BCM', desc: 'TPMS press slot 1' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_PRESS_2, minPayload: 2, ecu: 'BCM', desc: 'TPMS press slot 2' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_PRESS_3, minPayload: 2, ecu: 'BCM', desc: 'TPMS press slot 3' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TEMP_0, minPayload: 1, ecu: 'BCM', desc: 'TPMS temp slot 0' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TEMP_1, minPayload: 1, ecu: 'BCM', desc: 'TPMS temp slot 1' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TEMP_2, minPayload: 1, ecu: 'BCM', desc: 'TPMS temp slot 2' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TEMP_3, minPayload: 1, ecu: 'BCM', desc: 'TPMS temp slot 3' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TPMS_STATE, minPayload: 4, ecu: 'BCM', desc: 'TPMS status (4B)' },
  { reqId: KOLEOS_UDS_BCM_REQ, rspId: KOLEOS_UDS_BCM_RSP, did: KOLEOS_DID_BCM_TPMS_POS, minPayload: 4, ecu: 'BCM', desc: 'TPMS slot pos (4B)' },
  { reqId: KOLEOS_UDS_USM_REQ, rspId: KOLEOS_UDS_USM_RSP, did: KOLEOS_DID_USM_SOC, minPayload: 2, ecu: 'USM', desc: 'Battery SOC' },
  { reqId: KOLEOS_UDS_USM_REQ, rspId: KOLEOS_UDS_USM_RSP, did: KOLEOS_DID_USM_VOLT, minPayload: 2, ecu: 'USM', desc: 'Battery voltage' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_RPM, minPayload: 2, ecu: 'ECM', desc: 'RPM fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_COOLANT, minPayload: 1, ecu: 'ECM', desc: 'Coolant fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_VOLT, minPayload: 1, ecu: 'ECM', desc: 'Voltage fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_PEDAL, minPayload: 1, ecu: 'ECM', desc: 'Pedal fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_TORQUE, minPayload: 2, ecu: 'ECM', desc: 'Torque fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_SOC, minPayload: 1, ecu: 'ECM', desc: 'SOC fallback' },
  { reqId: KOLEOS_UDS_ECM_REQ, rspId: KOLEOS_UDS_ECM_RSP, did: KOLEOS_DID_ECM_SPEED, minPayload: 2, ecu: 'ECM', desc: 'Speed fallback' },
  { reqId: KOLEOS_UDS_CLUSTER_REQ, rspId: KOLEOS_UDS_CLUSTER_RSP, did: KOLEOS_DID_CLUSTER_ODO, minPayload: 3, ecu: 'CLUSTER', desc: 'Odometer fallback' },
];

const emptySigF = (): SigFloat => ({ valid: false, value: 0 });
const emptyTire = (): KoleosTire => ({
  online: false,
  pressureValid: false,
  tempValid: false,
  pressureBar: 0,
  tempC: 0,
  pressureRaw: KOLEOS_TPMS_OFFLINE_RAW,
  status: 0,
});
const emptySlot = (): KoleosTpmsSlot => ({
  pressureValid: false,
  tempValid: false,
  pressureBar: 0,
  tempC: 0,
  pressureRaw: 0,
  tempRaw: 0,
});

export function createVehicleTelemetry(): VehicleTelemetry {
  return {
    lastRxUs: 0,
    frameCount: 0,
    rpm: emptySigF(),
    accelPct: emptySigF(),
    torqueNm: emptySigF(),
    ptSetpointPct: emptySigF(),
    wheelFrRpm: emptySigF(),
    wheelFlRpm: emptySigF(),
    wheelRrRpm: emptySigF(),
    wheelRlRpm: emptySigF(),
    speedKmh: emptySigF(),
    refSpeedKmh: emptySigF(),
    steerDeg: emptySigF(),
    steerRateDps: emptySigF(),
    gearValid: false,
    gear: KoleosGear.UNKNOWN,
    coolantC: emptySigF(),
    fuelInjMm3: emptySigF(),
    fuelRateLph: emptySigF(),
    odometerKm: { valid: false, value: 0 },
    fuelRawL: emptySigF(),
    clusterSkinValid: false,
    clusterSkin: KoleosClusterSkin.NORMAL,
    dimmerPct: emptySigF(),
    ambiColorValid: false,
    ambiColor: 0,
    ambiIntensityPct: emptySigF(),
    dayNightValid: false,
    isNight: false,
    brakeValid: false,
    brakePressed: false,
    seatbeltValid: false,
    seatbeltUnfastened: false,
    epbValid: false,
    epbApplied: false,
    turnLeftValid: false,
    turnLeftOn: false,
    turnRightValid: false,
    turnRightOn: false,
    hazardValid: false,
    hazardOn: false,
    lightsValid: false,
    lightPosOn: false,
    lightLowOn: false,
    lightHighOn: false,
    cruiseValid: false,
    cruiseMode: 0,
    startStopValid: false,
    startStopOff: false,
    driveModeValid: false,
    driveMode: 0,
    swcValid: false,
    swcPlus: false,
    swcMinus: false,
    swcSetValid: false,
    swcSetKmh: 0,
    swcNextSeq: 0,
    swcPrevSeq: 0,
    ecoBtnFlagValid: false,
    ecoBtnFlagOn: false,
    ecoBtnPulseSeq: 0,
    tire: [emptyTire(), emptyTire(), emptyTire(), emptyTire()],
    tpmsSlot: [emptySlot(), emptySlot(), emptySlot(), emptySlot()],
    tpmsStateValid: false,
    tpmsState: [0, 0, 0, 0],
    tpmsPosValid: false,
    tpmsPos: [0, 0, 0, 0],
    batterySocPct: emptySigF(),
    cvtOilC: emptySigF(),
    moduleVoltageV: emptySigF(),
    latG: 0,
    lonG: 0,
    totalG: 0,
    peakLatG: 0,
    peakLonG: 0,
    peakTotalG: 0,
    imuValid: false,
    maxCoolantValid: false,
    maxCoolantC: 0,
    maxCvtValid: false,
    maxCvtC: 0,
    tripVoltageValid: false,
    tripVoltageV: 0,
    passiveRpmUs: 0,
    passiveAccelUs: 0,
    passiveTorqueUs: 0,
    passiveSpeedUs: 0,
    passiveCoolantUs: 0,
    passiveOdoUs: 0,
    passiveSocUs: 0,
    passiveVoltUs: 0,
    passiveCvtUs: 0,
    passiveGearUs: 0,
    passiveTpmsUs: 0,
    passiveSkinStatusUs: 0,
    passiveDimmerStatusUs: 0,
    passiveDaynightClusterUs: 0,
    passiveBrakeUs: 0,
    passiveEpbUs: 0,
    fuelInjPrevValid: false,
    fuelInjPrevRaw: 0,
    fuelInjAccRaw: 0,
    fuelInjPrevUs: 0,
    usmSocUs: 0,
    usmVoltUs: 0,
  };
}

function be16(data: Uint8Array, off: number): number {
  return ((data[off] << 8) | data[off + 1]) & 0xffff;
}

function be16s(data: Uint8Array, off: number): number {
  const u = be16(data, off);
  return u >= 0x8000 ? u - 0x10000 : u;
}

function setF(s: SigFloat, v: number): void {
  s.valid = true;
  s.value = v;
}

function extractBits(
  data: Uint8Array,
  dlc: number,
  byteIdx: number,
  bitOffset: number,
  bitLen: number,
): number | null {
  if (bitLen <= 0 || bitLen > 32 || bitOffset < 0 || bitOffset > 7) {
    return null;
  }
  const start = byteIdx * 8 + bitOffset;
  const end = start + bitLen;
  if (dlc < Math.floor((end + 7) / 8)) {
    return null;
  }
  let v = 0;
  for (let k = 0; k < bitLen; k++) {
    const bit = start + k;
    const b = Math.floor(bit / 8);
    const shift = 7 - (bit % 8);
    v = (v * 2) + ((data[b] >> shift) & 1);
  }
  return v >>> 0;
}

function stampOf(t: VehicleTelemetry): number {
  return t.lastRxUs ? t.lastRxUs : 1;
}

function passiveFresh(t: VehicleTelemetry, stamp: number): boolean {
  if (stamp === 0) return false;
  const now = stampOf(t);
  if (now < stamp) return true;
  return now - stamp < KOLEOS_PASSIVE_HOLD_US;
}

function setGear(t: VehicleTelemetry, gear: KoleosGear, valid: boolean): void {
  t.gear = valid ? gear : KoleosGear.UNKNOWN;
  t.gearValid = valid;
}

export function clampCanDlc(dlc: number): number {
  return Math.max(0, Math.min(KOLEOS_CAN_MAX_DLC, dlc | 0));
}

export function noteTelemetryRx(t: VehicleTelemetry, nowUs: number): void {
  t.lastRxUs = nowUs;
  t.frameCount++;
}

export function updateTripMax(t: VehicleTelemetry): void {
  if (t.coolantC.valid) {
    if (!t.maxCoolantValid || t.coolantC.value > t.maxCoolantC) {
      t.maxCoolantC = t.coolantC.value;
      t.maxCoolantValid = true;
    }
  }
  if (t.cvtOilC.valid) {
    if (!t.maxCvtValid || t.cvtOilC.value > t.maxCvtC) {
      t.maxCvtC = t.cvtOilC.value;
      t.maxCvtValid = true;
    }
  }
  if (t.moduleVoltageV.valid) {
    t.tripVoltageV = t.moduleVoltageV.value;
    t.tripVoltageValid = true;
  }
}

function decodeGearDisplay(raw: number): KoleosGear | null {
  switch (raw) {
    case 1: return KoleosGear.P;
    case 2: return KoleosGear.R;
    case 3: return KoleosGear.N;
    case 4: return KoleosGear.D;
    case 5: return KoleosGear.S;
    case 6: return KoleosGear.L;
    default:
      if (raw >= 16 && raw <= 23) return raw as KoleosGear;
      return null;
  }
}

function applyTpmsWheel(tire: KoleosTire, status: number, raw: number): void {
  tire.status = status;
  if (status === 1 || raw === KOLEOS_TPMS_OFFLINE_RAW) {
    tire.online = false;
    tire.pressureValid = false;
    tire.pressureBar = 0;
    tire.pressureRaw = KOLEOS_TPMS_OFFLINE_RAW;
    return;
  }
  tire.online = true;
  tire.pressureValid = true;
  tire.pressureRaw = raw;
  tire.pressureBar = raw * 0.03; // raw * 30 mbar
}

function syncTpmsSlotToTire(t: VehicleTelemetry, slot: number): void {
  if (!t.tpmsPosValid || slot < 0 || slot >= KOLEOS_TPMS_SLOT_COUNT) return;
  const pos = t.tpmsPos[slot];
  if (pos >= KOLEOS_TIRE_COUNT) return;
  const s = t.tpmsSlot[slot];
  const tire = t.tire[pos];
  if (s.tempValid) {
    tire.tempValid = true;
    tire.tempC = s.tempC;
  }
  if (s.pressureValid && (!passiveFresh(t, t.passiveTpmsUs) || !tire.pressureValid)) {
    tire.online = true;
    tire.pressureValid = true;
    tire.pressureBar = s.pressureBar;
  }
}

export function decodePassive(
  t: VehicleTelemetry,
  canId: number,
  data: Uint8Array,
  dlcRaw: number,
): boolean {
  const dlc = clampCanDlc(dlcRaw);
  const now = stampOf(t);

  switch (canId) {
    case KOLEOS_ID_ENGINE: {
      const rpmRaw = extractBits(data, dlc, 0, 0, 16);
      const trqRaw = extractBits(data, dlc, 2, 0, 12);
      const accRaw = extractBits(data, dlc, 5, 0, 10);
      if (rpmRaw === null || trqRaw === null || accRaw === null) return false;
      setF(t.rpm, rpmRaw * 0.125);
      t.passiveRpmUs = now;
      setF(t.torqueNm, trqRaw * 0.5 - 400.0);
      t.passiveTorqueUs = now;
      setF(t.accelPct, accRaw * 0.125);
      t.passiveAccelUs = now;
      return true;
    }
    case KOLEOS_ID_PT_SETPOINT: {
      const raw = extractBits(data, dlc, 2, 0, 10);
      if (raw === null) return false;
      setF(t.ptSetpointPct, raw * 0.125);
      return true;
    }
    case KOLEOS_ID_STEERING: {
      if (dlc < 4) return false;
      const angleRaw = be16(data, 0);
      const rateRaw = be16(data, 2);
      if (angleRaw === KOLEOS_STEER_INVALID_RAW) {
        t.steerDeg.valid = false;
      } else {
        setF(t.steerDeg, angleRaw * 0.1 - 3276.7);
      }
      if (rateRaw === KOLEOS_STEER_INVALID_RAW) {
        t.steerRateDps.valid = false;
      } else {
        setF(t.steerRateDps, rateRaw * 0.1 - 3276.7);
      }
      return true;
    }
    case KOLEOS_ID_WHEEL_FRONT: {
      if (dlc < 6) return false;
      setF(t.wheelFrRpm, be16(data, 0) * 0.0417);
      setF(t.wheelFlRpm, be16(data, 2) * 0.0417);
      setF(t.speedKmh, be16(data, 4) * 0.01);
      t.passiveSpeedUs = now;
      return true;
    }
    case KOLEOS_ID_WHEEL_REAR: {
      if (dlc < 6) return false;
      setF(t.wheelRlRpm, be16(data, 0) * 0.0417);
      setF(t.wheelRrRpm, be16(data, 2) * 0.0417);
      setF(t.refSpeedKmh, be16(data, 4) * 0.01);
      if (!passiveFresh(t, t.passiveSpeedUs)) {
        setF(t.speedKmh, t.refSpeedKmh.value);
      }
      return true;
    }
    case KOLEOS_ID_GEAR_LEVER: {
      const raw = extractBits(data, dlc, 5, 4, 4);
      if (raw === null) return false;
      if (passiveFresh(t, t.passiveGearUs)) return true;
      if (raw <= 3) setGear(t, raw as KoleosGear, true);
      else if (raw === 11) setGear(t, KoleosGear.M, true);
      else setGear(t, KoleosGear.UNKNOWN, false);
      return true;
    }
    case KOLEOS_ID_RANGE: {
      const raw = extractBits(data, dlc, 4, 5, 3);
      if (raw === null) return false;
      if (dlc >= 6 && !passiveFresh(t, t.passiveBrakeUs)) {
        const brk = (data[5] >> 6) & 0x03;
        if (brk === 0x00) {
          t.brakeValid = true;
          t.brakePressed = true;
        } else if (brk === 0x03) {
          t.brakeValid = true;
          t.brakePressed = false;
        }
      }
      if (
        passiveFresh(t, t.passiveGearUs) &&
        (t.gear === KoleosGear.S ||
          t.gear === KoleosGear.L ||
          (t.gear >= KoleosGear.M1 && t.gear <= KoleosGear.M8))
      ) {
        return true;
      }
      if (raw <= 4) {
        setGear(t, raw as KoleosGear, true);
        t.passiveGearUs = now;
      } else if (!passiveFresh(t, t.passiveGearUs)) {
        setGear(t, KoleosGear.UNKNOWN, false);
      }
      return true;
    }
    case KOLEOS_ID_GEAR_DISPLAY: {
      const raw = extractBits(data, dlc, 0, 0, 5);
      if (raw === null) return false;
      const g = decodeGearDisplay(raw);
      if (g !== null) {
        setGear(t, g, true);
        t.passiveGearUs = now;
      } else if (!passiveFresh(t, t.passiveGearUs) || t.gear === KoleosGear.UNKNOWN) {
        setGear(t, KoleosGear.UNKNOWN, false);
      }
      return true;
    }
    case KOLEOS_ID_COOLANT: {
      if (dlc < 1) return false;
      setF(t.coolantC, data[0] - 40.0);
      t.passiveCoolantUs = now;
      if (dlc >= 5) {
        t.startStopValid = true;
        t.startStopOff = (data[4] & 0x80) !== 0;
      }
      return true;
    }
    case KOLEOS_ID_FUEL_INJ: {
      if (dlc < 1) return false;
      setF(t.fuelInjMm3, data[0] * 80.0);
      if (dlc >= 4) {
        let isLimOrCc = false;
        if (data[3] === 0x58) {
          t.cruiseValid = true;
          t.cruiseMode = 1;
          isLimOrCc = true;
        } else if (data[3] === 0x28 || data[3] === 0x18) {
          t.cruiseValid = true;
          t.cruiseMode = 2;
          isLimOrCc = true;
        } else if (data[3] === 0x08) {
          t.cruiseValid = true;
          t.cruiseMode = 0;
        }
        if (isLimOrCc && data[2] < 0xf0) {
          if (t.swcSetValid && data[2] !== t.swcSetKmh) {
            if (data[2] > t.swcSetKmh) {
              t.swcNextSeq += 1;
            } else {
              t.swcPrevSeq += 1;
            }
          }
          t.swcSetKmh = data[2];
          t.swcSetValid = true;
        } else if (!isLimOrCc || data[2] >= 0xf0) {
          t.swcSetValid = false;
        }
      }
      if (
        !t.fuelInjPrevValid ||
        now <= t.fuelInjPrevUs ||
        now - t.fuelInjPrevUs > KOLEOS_FUEL_INJ_GAP_US
      ) {
        t.fuelInjPrevValid = true;
        t.fuelInjPrevRaw = data[0];
        t.fuelInjAccRaw = 0;
        t.fuelInjPrevUs = now;
        t.fuelRateLph.valid = false;
      } else {
        const delta = (data[0] - t.fuelInjPrevRaw) & 0xff;
        t.fuelInjPrevRaw = data[0];
        t.fuelInjAccRaw += delta;
        const dtUs = now - t.fuelInjPrevUs;
        if (dtUs >= KOLEOS_FUEL_INJ_WINDOW_US) {
          const dtS = dtUs * 1e-6;
          const lph = (t.fuelInjAccRaw * KOLEOS_FUEL_INJ_LSB_TO_LPH) / dtS;
          if (lph >= 0 && lph <= 80) {
            setF(t.fuelRateLph, lph);
          }
          t.fuelInjAccRaw = 0;
          t.fuelInjPrevUs = now;
        }
      }
      return true;
    }
    case KOLEOS_ID_ODOMETER: {
      if (dlc < 3) return false;
      const km = ((data[0] << 16) | (data[1] << 8) | data[2]) >>> 0;
      if (km === 0xffffff) return false;
      t.odometerKm.valid = true;
      t.odometerKm.value = km;
      t.passiveOdoUs = now;
      return true;
    }
    case KOLEOS_ID_DISTANCE_TOTAL: {
      const raw = extractBits(data, dlc, 0, 0, 28);
      if (raw === null || raw === KOLEOS_DISTANCE_TOTAL_INVALID) return false;
      t.odometerKm.valid = true;
      t.odometerKm.value = Math.floor(raw / 100);
      t.passiveOdoUs = now;
      return true;
    }
    case KOLEOS_ID_FUEL: {
      const raw = extractBits(data, dlc, 4, 1, 7);
      if (raw === null) {
        t.fuelRawL.valid = false;
        return false;
      }
      setF(t.fuelRawL, raw);
      // Optional CLUSTER_R1 DayNightStatusForBacklights (byte 5, bit 6, 1 bit)
      const dn = extractBits(data, dlc, 5, 6, 1);
      if (dn !== null) {
        t.dayNightValid = true;
        t.isNight = dn !== 0;
        t.passiveDaynightClusterUs = now;
      }
      return true;
    }
    case KOLEOS_ID_TPMS: {
      if (dlc < 6) return false;
      const stRr = extractBits(data, dlc, 0, 2, 3);
      const stRl = extractBits(data, dlc, 0, 5, 3);
      const stFr = extractBits(data, dlc, 1, 0, 3);
      const stFl = extractBits(data, dlc, 1, 3, 3);
      if (stRr === null || stRl === null || stFr === null || stFl === null) return false;
      applyTpmsWheel(t.tire[KOLEOS_TIRE_FL], stFl, data[2]);
      applyTpmsWheel(t.tire[KOLEOS_TIRE_FR], stFr, data[3]);
      applyTpmsWheel(t.tire[KOLEOS_TIRE_RL], stRl, data[4]);
      applyTpmsWheel(t.tire[KOLEOS_TIRE_RR], stRr, data[5]);
      t.passiveTpmsUs = now;
      return true;
    }
    case KOLEOS_ID_SOC: {
      const raw = extractBits(data, dlc, 2, 2, 6);
      if (raw === null) return false;
      setF(t.batterySocPct, raw * 0.5 + 69.0);
      t.passiveSocUs = now;
      return true;
    }
    case KOLEOS_ID_BATT_VOLT: {
      if (dlc < 2) return false;
      setF(t.moduleVoltageV, data[1] * 0.06 + 6.0);
      t.passiveVoltUs = now;
      return true;
    }
    case KOLEOS_ID_CVT_OIL: {
      if (dlc < 1) return false;
      setF(t.cvtOilC, data[0] - 40.0);
      t.passiveCvtUs = now;
      return true;
    }
    case KOLEOS_ID_CLUSTER_R4: {
      const skinRaw = extractBits(data, dlc, 0, 0, 2);
      const dimRaw = extractBits(data, dlc, 1, 0, 6);
      if (skinRaw === null || dimRaw === null) return false;
      // Real-car cluster swaps S1 (ECO) and S4 (DYNAMIC) raw trigger values.
      t.clusterSkinValid = true;
      t.clusterSkin = mapSkinRaw(skinRaw);
      t.passiveSkinStatusUs = now;
      setF(t.dimmerPct, Math.min(100, dimRaw * 5.0));
      t.passiveDimmerStatusUs = now;
      return true;
    }
    case KOLEOS_ID_LIGHT_STATUS: {
      if (dlc < 2) return false;
      t.turnLeftValid = true;
      t.turnLeftOn = (data[1] & 0x08) !== 0;
      t.turnRightValid = true;
      t.turnRightOn = (data[1] & 0x10) !== 0;
      if (dlc >= 3) {
        t.lightsValid = true;
        t.lightPosOn = (data[2] & 0x80) === 0;
        t.lightLowOn = (data[1] & 0x80) !== 0;
        t.lightHighOn = (data[1] & 0x40) !== 0;
      }
      return true;
    }
    case KOLEOS_ID_BRAKE_STATUS: {
      if (dlc < 3) return false;
      if (data[2] === 0x80) {
        t.brakeValid = true;
        t.brakePressed = true;
        t.passiveBrakeUs = now;
      } else if (data[2] === 0x20) {
        t.brakeValid = true;
        t.brakePressed = false;
        t.passiveBrakeUs = now;
      } else if (data[2] === 0x40 && t.brakeValid) {
        t.passiveBrakeUs = now;
      }
      if (dlc >= 8 && !passiveFresh(t, t.passiveEpbUs)) {
        if (data[7] === 0x10) {
          t.epbValid = true;
          t.epbApplied = true;
        } else if (data[7] === 0x08) {
          t.epbValid = true;
          t.epbApplied = false;
        }
      }
      return true;
    }
    case KOLEOS_ID_BCM_STATUS_R1: {
      if (dlc < 8) return false;
      t.hazardValid = true;
      t.hazardOn = (data[4] & 0x01) !== 0;
      const b2Eco = data[2] & 0x30;
      if (b2Eco === 0x10 || b2Eco === 0x20) {
        const ecoOn = b2Eco === 0x10;
        if (t.ecoBtnFlagValid && t.ecoBtnFlagOn && !ecoOn) {
          t.ecoBtnPulseSeq += 1;
        }
        t.ecoBtnFlagValid = true;
        t.ecoBtnFlagOn = ecoOn;
      }
      const dn = extractBits(data, dlc, 7, 1, 1);
      if (dn !== null && !passiveFresh(t, t.passiveDaynightClusterUs)) {
        t.dayNightValid = true;
        t.isNight = dn !== 0;
      }
      return true;
    }
    case KOLEOS_ID_DRIVE_MODE: {
      if (dlc < 3) return false;
      const mode = data[2] & 0x07;
      if (mode >= 1 && mode <= 5) {
        t.driveModeValid = true;
        t.driveMode = mode as 1 | 2 | 3 | 4 | 5;
        return true;
      }
      return false;
    }
    case KOLEOS_ID_SEATBELT: {
      if (dlc < 2) return false;
      t.seatbeltValid = true;
      t.seatbeltUnfastened = (data[1] & 0x40) !== 0;
      return true;
    }
    case KOLEOS_ID_EPB: {
      if (dlc < 1) return false;
      t.epbValid = true;
      t.epbApplied = (data[0] & 0x10) !== 0;
      t.passiveEpbUs = now;
      return true;
    }
    case KOLEOS_ID_USER_PREF_R2: {
      const skinReq = extractBits(data, dlc, 0, 1, 3);
      const dimReq = extractBits(data, dlc, 5, 2, 6);
      if (skinReq === null || dimReq === null) return false;
      if (skinReq >= 1 && skinReq <= 4 && !passiveFresh(t, t.passiveSkinStatusUs)) {
        t.clusterSkinValid = true;
        t.clusterSkin = mapSkinRaw(skinReq - 1);
      }
      if (!passiveFresh(t, t.passiveDimmerStatusUs)) {
        setF(t.dimmerPct, Math.min(100, dimReq * 5.0));
      }
      return true;
    }
    case KOLEOS_ID_MM_MMI_R1: {
      const colRaw = extractBits(data, dlc, 3, 1, 4);
      const intRaw = extractBits(data, dlc, 3, 5, 5);
      if (colRaw === null || intRaw === null) return false;
      if (colRaw >= 1 && colRaw <= 15) {
        t.ambiColorValid = true;
        t.ambiColor = colRaw;
      } else {
        t.ambiColorValid = false;
        t.ambiColor = 0;
      }
      setF(t.ambiIntensityPct, Math.min(100, intRaw * 5.0));
      return true;
    }
    default:
      return false;
  }
}

export function udsBuildRequest(did: number): Uint8Array {
  const out = new Uint8Array(8);
  out[0] = 0x03;
  out[1] = KOLEOS_UDS_SID_READ;
  out[2] = (did >> 8) & 0xff;
  out[3] = did & 0xff;
  return out;
}

export function isotpParseSf(data: Uint8Array, dlcRaw: number): { status: KoleosUdsStatus; payload: Uint8Array } {
  const dlc = clampCanDlc(dlcRaw);
  if (dlc < 1 || (data[0] & 0xf0) !== 0x00) {
    return { status: KoleosUdsStatus.MALFORMED, payload: new Uint8Array(0) };
  }
  const len = data[0] & 0x0f;
  if (len === 0 || len > 7 || dlc < 1 + len) {
    return { status: KoleosUdsStatus.MALFORMED, payload: new Uint8Array(0) };
  }
  return { status: KoleosUdsStatus.OK, payload: data.slice(1, 1 + len) };
}

export function udsDidFromFrame(data: Uint8Array, dlcRaw: number): number | null {
  const sf = isotpParseSf(data, dlcRaw);
  if (sf.status !== KoleosUdsStatus.OK || sf.payload.length < 3 || sf.payload[0] !== KOLEOS_UDS_SID_POS) {
    return null;
  }
  return ((sf.payload[1] << 8) | sf.payload[2]) & 0xffff;
}

export function udsParseReadResponse(
  data: Uint8Array,
  dlcRaw: number,
  expectedDid: number,
): { status: KoleosUdsStatus; did: number | null; payload: Uint8Array } {
  const sf = isotpParseSf(data, dlcRaw);
  if (sf.status !== KoleosUdsStatus.OK) {
    return { status: sf.status, did: null, payload: new Uint8Array(0) };
  }
  if (sf.payload.length >= 3 && sf.payload[0] === KOLEOS_UDS_SID_NEG) {
    return { status: KoleosUdsStatus.NEGATIVE, did: null, payload: sf.payload.slice(1) };
  }
  if (sf.payload.length < 3 || sf.payload[0] !== KOLEOS_UDS_SID_POS) {
    return { status: KoleosUdsStatus.MALFORMED, did: null, payload: new Uint8Array(0) };
  }
  const did = ((sf.payload[1] << 8) | sf.payload[2]) & 0xffff;
  if (did !== expectedDid) {
    return { status: KoleosUdsStatus.DID_MISMATCH, did, payload: new Uint8Array(0) };
  }
  return { status: KoleosUdsStatus.OK, did, payload: sf.payload.slice(3) };
}

function bcmPressSlot(did: number): number {
  switch (did) {
    case KOLEOS_DID_BCM_PRESS_0: return 0;
    case KOLEOS_DID_BCM_PRESS_1: return 1;
    case KOLEOS_DID_BCM_PRESS_2: return 2;
    case KOLEOS_DID_BCM_PRESS_3: return 3;
    default: return -1;
  }
}

function bcmTempSlot(did: number): number {
  switch (did) {
    case KOLEOS_DID_BCM_TEMP_0: return 0;
    case KOLEOS_DID_BCM_TEMP_1: return 1;
    case KOLEOS_DID_BCM_TEMP_2: return 2;
    case KOLEOS_DID_BCM_TEMP_3: return 3;
    default: return -1;
  }
}

export function udsApplyPayload(
  t: VehicleTelemetry,
  rspId: number,
  did: number,
  payload: Uint8Array,
): { applied: boolean; overriddenByPassive: boolean } {
  const len = payload.length;

  if (rspId === KOLEOS_UDS_TCM_RSP) {
    if (did === KOLEOS_DID_TCM_CVT_OIL) {
      if (len < 1) return { applied: false, overriddenByPassive: false };
      if (!passiveFresh(t, t.passiveCvtUs)) {
        setF(t.cvtOilC, payload[0] - 40.0);
        return { applied: true, overriddenByPassive: false };
      }
      return { applied: true, overriddenByPassive: true };
    }
    if (did === KOLEOS_DID_TCM_GEAR) {
      if (len < 1) return { applied: false, overriddenByPassive: false };
      if (!passiveFresh(t, t.passiveGearUs)) {
        const g = decodeGearDisplay(payload[0]);
        setGear(t, g ?? KoleosGear.UNKNOWN, g !== null);
        return { applied: true, overriddenByPassive: false };
      }
      return { applied: true, overriddenByPassive: true };
    }
    return { applied: false, overriddenByPassive: false };
  }

  if (rspId === KOLEOS_UDS_BCM_RSP) {
    const pSlot = bcmPressSlot(did);
    if (pSlot >= 0) {
      if (len < 2) return { applied: false, overriddenByPassive: false };
      const raw = be16(payload, 0);
      t.tpmsSlot[pSlot].pressureRaw = raw;
      if (raw === KOLEOS_TPMS_UDS_PRESS_INVALID || raw === 0xffff) {
        t.tpmsSlot[pSlot].pressureValid = false;
        t.tpmsSlot[pSlot].pressureBar = 0;
      } else {
        t.tpmsSlot[pSlot].pressureValid = true;
        t.tpmsSlot[pSlot].pressureBar = raw * 0.0075;
        syncTpmsSlotToTire(t, pSlot);
      }
      return { applied: true, overriddenByPassive: false };
    }
    const tSlot = bcmTempSlot(did);
    if (tSlot >= 0) {
      if (len < 1) return { applied: false, overriddenByPassive: false };
      t.tpmsSlot[tSlot].tempRaw = payload[0];
      if (payload[0] === KOLEOS_TPMS_UDS_TEMP_INVALID || payload[0] === 0xff) {
        t.tpmsSlot[tSlot].tempValid = false;
        t.tpmsSlot[tSlot].tempC = 0;
      } else {
        t.tpmsSlot[tSlot].tempValid = true;
        t.tpmsSlot[tSlot].tempC = payload[0] - 30.0;
        syncTpmsSlotToTire(t, tSlot);
      }
      return { applied: true, overriddenByPassive: false };
    }
    if (did === KOLEOS_DID_BCM_TPMS_STATE && len >= 4) {
      t.tpmsState = [payload[0], payload[1], payload[2], payload[3]];
      t.tpmsStateValid = true;
      return { applied: true, overriddenByPassive: false };
    }
    if (did === KOLEOS_DID_BCM_TPMS_POS && len >= 4) {
      t.tpmsPos = [payload[0], payload[1], payload[2], payload[3]];
      t.tpmsPosValid = true;
      for (let i = 0; i < KOLEOS_TPMS_SLOT_COUNT; i++) {
        syncTpmsSlotToTire(t, i);
      }
      return { applied: true, overriddenByPassive: false };
    }
    return { applied: false, overriddenByPassive: false };
  }

  if (rspId === KOLEOS_UDS_USM_RSP) {
    if (did === KOLEOS_DID_USM_SOC && len >= 2) {
      if (!passiveFresh(t, t.passiveSocUs)) {
        setF(t.batterySocPct, be16(payload, 0) * 0.01);
        t.usmSocUs = stampOf(t);
        return { applied: true, overriddenByPassive: false };
      }
      return { applied: true, overriddenByPassive: true };
    }
    if (did === KOLEOS_DID_USM_VOLT && len >= 2) {
      if (!passiveFresh(t, t.passiveVoltUs)) {
        setF(t.moduleVoltageV, be16(payload, 0) * 0.001);
        t.usmVoltUs = stampOf(t);
        return { applied: true, overriddenByPassive: false };
      }
      return { applied: true, overriddenByPassive: true };
    }
    return { applied: false, overriddenByPassive: false };
  }

  if (rspId === KOLEOS_UDS_CLUSTER_RSP) {
    if (did === KOLEOS_DID_CLUSTER_ODO) {
      if (len < 3) return { applied: false, overriddenByPassive: false };
      const km = ((payload[0] << 16) | (payload[1] << 8) | payload[2]) >>> 0;
      if (km === 0xffffff) return { applied: false, overriddenByPassive: false };
      if (!passiveFresh(t, t.passiveOdoUs)) {
        t.odometerKm.valid = true;
        t.odometerKm.value = km;
        return { applied: true, overriddenByPassive: false };
      }
      return { applied: true, overriddenByPassive: true };
    }
    return { applied: false, overriddenByPassive: false };
  }

  if (rspId === KOLEOS_UDS_ECM_RSP) {
    switch (did) {
      case KOLEOS_DID_ECM_RPM:
        if (len < 2) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveRpmUs)) {
          setF(t.rpm, be16(payload, 0) * 12.5);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_COOLANT:
        if (len < 1) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveCoolantUs)) {
          setF(t.coolantC, payload[0] - 50.0);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_VOLT:
        if (len < 1) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveVoltUs) && !passiveFresh(t, t.usmVoltUs)) {
          setF(t.moduleVoltageV, payload[0] * 0.08);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_PEDAL:
        if (len < 1) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveAccelUs)) {
          setF(t.accelPct, payload[0] / 2.0);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_TORQUE:
        if (len < 2) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveTorqueUs)) {
          setF(t.torqueNm, (be16(payload, 0) - 800.0) / 2.0);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_SOC:
        if (len < 1) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveSocUs) && !passiveFresh(t, t.usmSocUs)) {
          setF(t.batterySocPct, payload[0] * 0.5 + 69.0);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      case KOLEOS_DID_ECM_SPEED:
        if (len < 2) return { applied: false, overriddenByPassive: false };
        if (!passiveFresh(t, t.passiveSpeedUs)) {
          setF(t.speedKmh, be16s(payload, 0) / 10.0);
          return { applied: true, overriddenByPassive: false };
        }
        return { applied: true, overriddenByPassive: true };
      default:
        return { applied: false, overriddenByPassive: false };
    }
  }

  return { applied: false, overriddenByPassive: false };
}

export function gearLabel(gear: KoleosGear): string {
  switch (gear) {
    case KoleosGear.P: return 'P';
    case KoleosGear.R: return 'R';
    case KoleosGear.N: return 'N';
    case KoleosGear.D: return 'D';
    case KoleosGear.M: return 'M';
    case KoleosGear.S: return 'S';
    case KoleosGear.L: return 'L';
    case KoleosGear.M1: return 'M1';
    case KoleosGear.M2: return 'M2';
    case KoleosGear.M3: return 'M3';
    case KoleosGear.M4: return 'M4';
    case KoleosGear.M5: return 'M5';
    case KoleosGear.M6: return 'M6';
    case KoleosGear.M7: return 'M7';
    case KoleosGear.M8: return 'M8';
    default: return '-';
  }
}

export function driveModeLabel(mode: number): string {
  switch (mode) {
    case KoleosDriveMode.ECO: return 'ECO';
    case KoleosDriveMode.COMFORT: return 'COMFORT';
    case KoleosDriveMode.NEUTRAL: return 'NEUTRAL';
    case KoleosDriveMode.SPORT: return 'SPORT';
    case KoleosDriveMode.PERSO: return 'PERSO';
    default: return 'UNKNOWN';
  }
}

export function resolveP1Skin(t: VehicleTelemetry): KoleosClusterSkin {
  if (t.clusterSkinValid && t.clusterSkin >= 0 && t.clusterSkin <= KoleosClusterSkin.DYNAMIC) {
    return t.clusterSkin;
  }
  if (t.driveModeValid) {
    switch (t.driveMode) {
      case KoleosDriveMode.ECO: return KoleosClusterSkin.ECO;
      case KoleosDriveMode.COMFORT: return KoleosClusterSkin.COMFORT;
      case KoleosDriveMode.NEUTRAL: return KoleosClusterSkin.NORMAL;
      case KoleosDriveMode.SPORT: return KoleosClusterSkin.DYNAMIC;
      case KoleosDriveMode.PERSO: return KoleosClusterSkin.NORMAL;
    }
  }
  return KoleosClusterSkin.COMFORT;
}

export function resolveP1Color(t: VehicleTelemetry): number {
  if (t.ambiColorValid && t.ambiColor >= 1 && t.ambiColor <= KOLEOS_AMBI_COLOR_COUNT) {
    return t.ambiColor;
  }
  if (t.driveModeValid) {
    switch (t.driveMode) {
      case KoleosDriveMode.ECO: return 1; // Green
      case KoleosDriveMode.COMFORT: return 3; // Blue
      case KoleosDriveMode.NEUTRAL: return 5; // Gold
      case KoleosDriveMode.SPORT: return 2; // Red
      case KoleosDriveMode.PERSO: return 4; // Purple
    }
  }
  switch (resolveP1Skin(t)) {
    case KoleosClusterSkin.ECO: return 1;
    case KoleosClusterSkin.NORMAL: return 4;
    case KoleosClusterSkin.DYNAMIC: return 2;
    case KoleosClusterSkin.COMFORT:
    default: return 3;
  }
}

export function p1StatusLabel(t: VehicleTelemetry): string {
  if (t.driveModeValid && t.driveMode >= KoleosDriveMode.ECO && t.driveMode <= KoleosDriveMode.PERSO) {
    return driveModeLabel(t.driveMode);
  }
  switch (resolveP1Skin(t)) {
    case KoleosClusterSkin.ECO: return 'ECO';
    case KoleosClusterSkin.NORMAL: return 'NORMAL';
    case KoleosClusterSkin.DYNAMIC: return 'SPORT';
    case KoleosClusterSkin.COMFORT:
    default: return 'COMFORT';
  }
}

export function parseHexBytes(input: string): Uint8Array | null {
  const cleaned = input.replace(/[^0-9a-fA-F]/g, '');
  if (cleaned.length === 0 || cleaned.length % 2 !== 0 || cleaned.length > 16) {
    return null;
  }
  const out = new Uint8Array(cleaned.length / 2);
  for (let i = 0; i < out.length; i++) {
    out[i] = parseInt(cleaned.slice(i * 2, i * 2 + 2), 16);
  }
  return out;
}

export function formatHexBytes(bytes: Uint8Array): string {
  return Array.from(bytes)
    .map((b) => b.toString(16).toUpperCase().padStart(2, '0'))
    .join(' ');
}

export enum KoleosShiftHint {
  NONE = 0,
  HOLD = 1,
  UP = 2,
  UP_URGENT = 3,
  DOWN = 4,
}

export enum KoleosShiftMode {
  ECO = 0,
  NORM = 1,
  POWER = 2,
  ENG_BRAKE = 3,
  CVT_PROT = 4,
}

export interface ShiftAdvice {
  hint: KoleosShiftHint;
  mode: KoleosShiftMode;
  currentGearNum: number; // 1..8 when M1..M8, 0 otherwise
  targetGearNum: number;  // 1..7 suggested target gear, 0 if N/A
  refSpdMinKmh: number;   // Cruise/reference speed low end for current gear
  refSpdMaxKmh: number;   // Reference speed high end (0 = top gear 90+)
  cvtOvertemp: boolean;   // True when CVT oil temp >= 110 C
  tccLockedEst: boolean;  // Estimated JF016E TCC lock-up (true when speed >= 25 km/h)
  upRpm: number;
  downRpm: number;
}

interface MGearRef {
  upMinKmh: number;
  upMaxKmh: number;
  cruiseMinKmh: number;
  cruiseMaxKmh: number;
}

// Renault Koleos II 2.0L (M5R 110kW/6000rpm, 200Nm/4400rpm) + Jatco JF016E
// simulated 7-speed CVT manual (M) mode reference table.
const M_GEAR_REF: readonly MGearRef[] = [
  { upMinKmh: 15, upMaxKmh: 20, cruiseMinKmh: 0, cruiseMaxKmh: 20 },   // M1
  { upMinKmh: 25, upMaxKmh: 35, cruiseMinKmh: 15, cruiseMaxKmh: 35 },  // M2
  { upMinKmh: 40, upMaxKmh: 50, cruiseMinKmh: 30, cruiseMaxKmh: 50 },  // M3
  { upMinKmh: 55, upMaxKmh: 65, cruiseMinKmh: 45, cruiseMaxKmh: 65 },  // M4
  { upMinKmh: 70, upMaxKmh: 80, cruiseMinKmh: 60, cruiseMaxKmh: 80 },  // M5
  { upMinKmh: 85, upMaxKmh: 95, cruiseMinKmh: 75, cruiseMaxKmh: 95 },  // M6
  { upMinKmh: 0, upMaxKmh: 0, cruiseMinKmh: 90, cruiseMaxKmh: 250 },   // M7
];

function suggestDownGear(gnum: number, spd: number, isPower: boolean, severeLug: boolean): number {
  if (gnum < 2) return 0;
  if (!severeLug) return gnum - 1;
  const minG = isPower && spd >= 20 ? 2 : 1;
  const floorG = Math.max(minG, gnum > 2 ? gnum - 2 : minG);
  for (let g = gnum - 1; g >= floorG; g--) {
    if (spd >= M_GEAR_REF[g - 1].cruiseMinKmh) return g;
  }
  return floorG;
}

export interface AutoPageState {
  initialized: boolean;
  prevManual: boolean;
  prevDriveModeValid: boolean;
  prevDriveMode: number;
  prevEcoPulseValid: boolean;
  prevEcoPulseSeq: number;
  sawEngineRunning: boolean;
  autoP6Active: boolean;
  engineOffSinceMs: number;
  prevSummary: boolean;
}

function mapSkinRaw(raw: number): KoleosClusterSkin {
  switch (raw & 0x03) {
    case 0:
      return KoleosClusterSkin.DYNAMIC;
    case 1:
      return KoleosClusterSkin.COMFORT;
    case 2:
      return KoleosClusterSkin.NORMAL;
    case 3:
      return KoleosClusterSkin.ECO;
    default:
      return KoleosClusterSkin.COMFORT;
  }
}

export function gearIsManual(gear: KoleosGear): boolean {
  return gear === KoleosGear.M || (gear >= KoleosGear.M1 && gear <= KoleosGear.M8);
}

export function evalShiftAdvice(
  t: VehicleTelemetry,
  prevHint: KoleosShiftHint = KoleosShiftHint.NONE,
): ShiftAdvice {
  const out: ShiftAdvice = {
    hint: KoleosShiftHint.NONE,
    mode: KoleosShiftMode.ECO,
    currentGearNum: 0,
    targetGearNum: 0,
    refSpdMinKmh: 0,
    refSpdMaxKmh: 0,
    cvtOvertemp: false,
    tccLockedEst: false,
    upRpm: 0,
    downRpm: 0,
  };
  if (!t.gearValid || !gearIsManual(t.gear) || !t.rpm.valid || !Number.isFinite(t.rpm.value)) {
    return out;
  }

  const gnum = t.gear >= KoleosGear.M1 && t.gear <= KoleosGear.M8 ? t.gear - KoleosGear.M1 + 1 : 0;
  out.currentGearNum = gnum;

  const ref = gnum >= 1 && gnum <= 7 ? M_GEAR_REF[gnum - 1] : null;
  if (ref) {
    out.refSpdMinKmh = ref.cruiseMinKmh;
    out.refSpdMaxKmh = gnum === 7 ? 0 : ref.cruiseMaxKmh;
  }

  const spdValid = t.speedKmh.valid && Number.isFinite(t.speedKmh.value);
  const spd = spdValid ? t.speedKmh.value : 0;
  out.tccLockedEst = spdValid && spd >= 25;
  out.cvtOvertemp = t.cvtOilC.valid && Number.isFinite(t.cvtOilC.value) && t.cvtOilC.value >= 110;

  const accelValid = t.accelPct.valid && Number.isFinite(t.accelPct.value);
  const accel = Math.max(0, Math.min(100, accelValid ? t.accelPct.value : 25));

  const engBrake =
    accelValid &&
    accel <= 2 &&
    spdValid &&
    ((t.brakeValid && t.brakePressed && spd >= 20 && gnum >= 1 && gnum <= 4) ||
      ((gnum === 2 || gnum === 3) && spd >= 25 && spd <= 55));

  const urgentRpm = 5900; // Ahead of TCU forced upshift at 6000-6200 rpm
  let mode: KoleosShiftMode;
  let upRpm: number;
  let downRpm: number;

  if (out.cvtOvertemp) {
    mode = KoleosShiftMode.CVT_PROT;
    upRpm = accel < 35 ? 2250 : 2500;
    downRpm = 1200;
  } else if (engBrake) {
    mode = KoleosShiftMode.ENG_BRAKE;
    upRpm = 4500;
    downRpm = 1200;
  } else if (accel >= 65) {
    mode = KoleosShiftMode.POWER;
    upRpm = accel >= 85 ? 5200 : 4600;
    downRpm = spdValid && spd >= 20 ? 3200 : 1200;
  } else if (accel >= 35) {
    mode = KoleosShiftMode.NORM;
    upRpm = 2800;
    downRpm = 1250;
  } else {
    mode = KoleosShiftMode.ECO;
    upRpm = 2250;
    downRpm = 1200;
  }

  out.mode = mode;
  out.upRpm = upRpm;
  out.downRpm = downRpm;

  const rpm = t.rpm.value;
  const canUp = gnum === 0 || gnum < 7;
  const canDown = gnum >= 2;
  const minDownSpd = prevHint === KoleosShiftHint.DOWN ? 8 : 10;

  if (canUp && (rpm >= urgentRpm || (prevHint === KoleosShiftHint.UP_URGENT && rpm >= urgentRpm - 250))) {
    out.hint = KoleosShiftHint.UP_URGENT;
    out.targetGearNum = gnum >= 1 && gnum < 7 ? gnum + 1 : 0;
    return out;
  }

  const rpmUpHit = rpm >= upRpm || (prevHint === KoleosShiftHint.UP && rpm >= upRpm - 250);
  let spdUpHit = false;
  if (
    spdValid &&
    ref &&
    gnum < 7 &&
    (mode === KoleosShiftMode.ECO || mode === KoleosShiftMode.CVT_PROT)
  ) {
    const spdTrig = ref.upMaxKmh;
    spdUpHit =
      (spd >= spdTrig && rpm >= 1950) ||
      (prevHint === KoleosShiftHint.UP && spd >= spdTrig - 3 && rpm >= 1750);
  }
  if (canUp && (rpmUpHit || spdUpHit)) {
    out.hint = KoleosShiftHint.UP;
    out.targetGearNum = gnum >= 1 && gnum < 7 ? gnum + 1 : 0;
    return out;
  }

  if (canDown && spdValid && spd >= minDownSpd && rpm < upRpm - 400) {
    let lowRpmHit = rpm < downRpm || (prevHint === KoleosShiftHint.DOWN && rpm < downRpm + 200);
    if (mode === KoleosShiftMode.POWER && gnum === 2 && spd >= 20 && rpm >= 1400) {
      lowRpmHit = false;
    }
    let antiLugHit = false;
    let severeLug = false;
    if (ref && gnum >= 3 && mode !== KoleosShiftMode.CVT_PROT) {
      const lugMargin = prevHint === KoleosShiftHint.DOWN ? 2 : 5;
      if (spd < ref.cruiseMinKmh - lugMargin) {
        antiLugHit = true;
        severeLug = spd < ref.cruiseMinKmh - 12;
      }
    }
    if (lowRpmHit || antiLugHit) {
      out.hint = KoleosShiftHint.DOWN;
      out.targetGearNum = suggestDownGear(gnum, spd, mode === KoleosShiftMode.POWER, severeLug);
      return out;
    }
  }

  out.hint = KoleosShiftHint.HOLD;
  return out;
}

export function createAutoPageState(): AutoPageState {
  return {
    initialized: false,
    prevManual: false,
    prevDriveModeValid: false,
    prevDriveMode: 0,
    prevEcoPulseValid: false,
    prevEcoPulseSeq: 0,
    sawEngineRunning: false,
    autoP6Active: false,
    engineOffSinceMs: 0,
    prevSummary: false,
  };
}

export function stepAutoPage(
  state: AutoPageState,
  t: VehicleTelemetry,
  inSummary: boolean,
  otaActive: boolean,
  bootDone: boolean,
  nowMs: number,
): number | null {
  if (!bootDone || otaActive) {
    return null;
  }

  let targetPage: number | null = null;
  const isManual = t.gearValid && gearIsManual(t.gear);
  const dmOk =
    t.driveModeValid && t.driveMode >= KoleosDriveMode.ECO && t.driveMode <= KoleosDriveMode.PERSO;
  const rpmOk = t.rpm.valid && Number.isFinite(t.rpm.value);
  const engRunning = rpmOk && t.rpm.value >= 350;

  if (!state.initialized) {
    state.initialized = true;
    state.prevManual = isManual;
    state.prevDriveModeValid = dmOk;
    state.prevDriveMode = dmOk ? t.driveMode : 0;
    state.prevEcoPulseValid = true;
    state.prevEcoPulseSeq = t.ecoBtnPulseSeq;
    if (isManual) {
      targetPage = 7;
    }
  } else {
    if (isManual && !state.prevManual) {
      state.prevManual = true;
      state.autoP6Active = false;
      targetPage = 7;
    } else if (!isManual && state.prevManual) {
      state.prevManual = false;
      if (t.gearValid && t.gear === KoleosGear.D) {
        targetPage = 0;
      }
    }

    if (dmOk) {
      if (!state.prevDriveModeValid) {
        state.prevDriveModeValid = true;
        state.prevDriveMode = t.driveMode;
      } else if (t.driveMode !== state.prevDriveMode) {
        state.prevDriveMode = t.driveMode;
        state.autoP6Active = false;
        targetPage = 0;
      }
    }

    if (!state.prevEcoPulseValid) {
      state.prevEcoPulseValid = true;
      state.prevEcoPulseSeq = t.ecoBtnPulseSeq;
    } else if (t.ecoBtnPulseSeq !== state.prevEcoPulseSeq) {
      state.prevEcoPulseSeq = t.ecoBtnPulseSeq;
      if (dmOk && t.driveMode === KoleosDriveMode.ECO) {
        state.autoP6Active = false;
        targetPage = 0;
      }
    }
  }

  if (engRunning) {
    state.sawEngineRunning = true;
    state.engineOffSinceMs = 0;
    if (state.autoP6Active) {
      state.autoP6Active = false;
      targetPage = isManual ? 7 : 0;
    }
  } else if (state.sawEngineRunning && rpmOk && t.rpm.value < 200) {
    const stationary = !t.speedKmh.valid || !Number.isFinite(t.speedKmh.value) || t.speedKmh.value < 2;
    const parkedOrSsOff =
      !t.gearValid ||
      t.gear === KoleosGear.P ||
      t.gear === KoleosGear.N ||
      (t.startStopValid && t.startStopOff);
    if (stationary && parkedOrSsOff) {
      if (state.engineOffSinceMs === 0) {
        state.engineOffSinceMs = nowMs || 1;
      } else if (!state.autoP6Active && nowMs - state.engineOffSinceMs >= 400) {
        state.autoP6Active = true;
        targetPage = 5;
      }
    } else {
      state.engineOffSinceMs = 0;
    }
  } else {
    state.engineOffSinceMs = 0;
  }

  if (inSummary && !state.prevSummary) {
    targetPage = 5;
  }
  state.prevSummary = inSummary;

  return targetPage;
}

export const KOLEOS_SWC_DEBOUNCE_MS = 100;
export const KOLEOS_SWC_LONG_MS = 500;

export enum KoleosSwcAction {
  NONE = 0,
  NEXT_PAGE = 1,
  PREV_PAGE = 2,
  HOME_P1 = 3,
}

export interface SwcState {
  initialized: boolean;
  seqInitialized: boolean;
  lastNextSeq: number;
  lastPrevSeq: number;
  pendingBtn: 0 | 1 | 2;
  stableBtn: 0 | 1 | 2;
  pendingSinceMs: number;
  pressSinceMs: number;
  longFired: boolean;
}

export function createSwcState(): SwcState {
  return {
    initialized: false,
    seqInitialized: false,
    lastNextSeq: 0,
    lastPrevSeq: 0,
    pendingBtn: 0,
    stableBtn: 0,
    pendingSinceMs: 0,
    pressSinceMs: 0,
    longFired: false,
  };
}

export function stepSwc(
  state: SwcState,
  t: VehicleTelemetry,
  blocked: boolean,
  nowMs: number,
): KoleosSwcAction {
  if (!state.seqInitialized) {
    state.seqInitialized = true;
    state.lastNextSeq = t.swcNextSeq;
    state.lastPrevSeq = t.swcPrevSeq;
  } else if (blocked) {
    state.lastNextSeq = t.swcNextSeq;
    state.lastPrevSeq = t.swcPrevSeq;
  } else {
    if (t.swcNextSeq !== state.lastNextSeq) {
      state.lastNextSeq = t.swcNextSeq;
      state.lastPrevSeq = t.swcPrevSeq;
      return KoleosSwcAction.NEXT_PAGE;
    }
    if (t.swcPrevSeq !== state.lastPrevSeq) {
      state.lastPrevSeq = t.swcPrevSeq;
      return KoleosSwcAction.PREV_PAGE;
    }
  }

  if (blocked || !t.swcValid) {
    state.pendingBtn = 0;
    state.stableBtn = 0;
    state.longFired = false;
    state.pendingSinceMs = nowMs;
    state.pressSinceMs = nowMs;
    return KoleosSwcAction.NONE;
  }

  const raw: 0 | 1 | 2 = t.swcPlus && !t.swcMinus ? 1 : t.swcMinus && !t.swcPlus ? 2 : 0;

  if (!state.initialized) {
    state.initialized = true;
    state.pendingBtn = raw;
    state.stableBtn = raw;
    state.pendingSinceMs = nowMs;
    state.pressSinceMs = nowMs;
    state.longFired = raw !== 0;
    return KoleosSwcAction.NONE;
  }

  if (raw !== state.pendingBtn) {
    state.pendingBtn = raw;
    state.pendingSinceMs = nowMs;
  } else if (raw !== state.stableBtn && nowMs - state.pendingSinceMs >= KOLEOS_SWC_DEBOUNCE_MS) {
    const prev = state.stableBtn;
    state.stableBtn = raw;
    if (raw !== 0) {
      state.pressSinceMs = nowMs;
      state.longFired = false;
    } else if (prev !== 0 && !state.longFired) {
      return prev === 1 ? KoleosSwcAction.NEXT_PAGE : KoleosSwcAction.PREV_PAGE;
    }
  }

  if (state.stableBtn !== 0 && !state.longFired && nowMs - state.pressSinceMs >= KOLEOS_SWC_LONG_MS) {
    state.longFired = true;
    return KoleosSwcAction.HOME_P1;
  }

  return KoleosSwcAction.NONE;
}
