/**
 * TypeScript port of firmware/components/koleos_board/axp2101_decode.c
 * Exact register decoding, charging state, color levels, and P1/P3 label formatters.
 */

export const AXP2101_STATUS1_BAT_PRESENT = 1 << 3;
export const AXP2101_STATUS1_VBUS_GOOD = 1 << 5;
export const AXP2101_CHG_CHARGING = 0x01;
export const AXP2101_CELL_BAT_CHG_EN = 0x02; /* REG 0x18 bit 1 */
export const AXP2101_PREFER_BAT_MIN_PCT = 20;
export const AXP2101_CHG_STOP_PCT = 50;

export enum Axp2101PowerPolicy {
  ALLOW_CHARGE = 'allow_charge',
  PREFER_BATTERY = 'prefer_battery',
  FALLBACK_NO_BAT = 'fallback_no_bat',
  FALLBACK_LOW_BAT = 'fallback_low_bat',
}

export enum Axp2101Level {
  UNKNOWN = 'unknown',
  CHARGING = 'charging',
  HIGH = 'high',
  MID = 'mid',
  LOW = 'low',
}

export interface Axp2101Battery {
  valid: boolean;
  batPresent: boolean;
  vbusGood: boolean;
  chgStatus: number;
  percent: number;
}

export function axp2101Clear(): Axp2101Battery {
  return {
    valid: false,
    batPresent: false,
    vbusGood: false,
    chgStatus: 0,
    percent: 0,
  };
}

export function axp2101DecodeBattery(
  status1: number,
  status2: number,
  battPercent: number,
  i2cOk: boolean,
): Axp2101Battery {
  if (!i2cOk) return axp2101Clear();
  const batPresent = (status1 & AXP2101_STATUS1_BAT_PRESENT) !== 0;
  const vbusGood = (status1 & AXP2101_STATUS1_VBUS_GOOD) !== 0;
  const chgStatus = (status2 >> 5) & 0x03;
  if (!batPresent || battPercent < 0 || battPercent > 100) {
    return {
      valid: false,
      batPresent,
      vbusGood,
      chgStatus,
      percent: 0,
    };
  }
  return {
    valid: true,
    batPresent,
    vbusGood,
    chgStatus,
    percent: Math.round(battPercent),
  };
}

export function axp2101IsCharging(batt: Axp2101Battery): boolean {
  return batt.valid && batt.chgStatus === AXP2101_CHG_CHARGING;
}

export function axp2101DisplayLevel(batt: Axp2101Battery): Axp2101Level {
  if (!batt.valid) return Axp2101Level.UNKNOWN;
  if (axp2101IsCharging(batt)) return Axp2101Level.CHARGING;
  if (batt.percent < 20) return Axp2101Level.LOW;
  if (batt.percent < 35) return Axp2101Level.MID;
  return Axp2101Level.HIGH;
}

export function axp2101FormatFooterPct(batt: Axp2101Battery): string {
  if (!batt.valid) return '--%';
  return axp2101IsCharging(batt) ? `${batt.percent}%+` : `${batt.percent}%`;
}

export function axp2101FormatP1Footer(
  voltValid: boolean,
  voltV: number,
  odoValid: boolean,
  odoKm: number,
  batt: Axp2101Battery,
): string {
  const v = voltValid ? `${voltV.toFixed(1)}V` : '--.-V';
  const o = odoValid ? `${Math.round(odoKm)} km` : '-- km';
  return `${v} | ${o} | ${axp2101FormatFooterPct(batt)}`;
}

export function axp2101FormatP3Dev(batt: Axp2101Battery): string {
  if (!batt.valid) return 'DEV --%';
  return axp2101IsCharging(batt) ? `DEV ${batt.percent}% CHG` : `DEV ${batt.percent}%`;
}

export function axp2101ChoosePowerPolicy(
  batt: Axp2101Battery | null | undefined,
  engineOff: boolean,
  prevPolicy: Axp2101PowerPolicy = Axp2101PowerPolicy.ALLOW_CHARGE,
): Axp2101PowerPolicy {
  if (!engineOff) return Axp2101PowerPolicy.ALLOW_CHARGE;
  if (!batt || !batt.valid || !batt.batPresent) return Axp2101PowerPolicy.FALLBACK_NO_BAT;
  if (batt.percent < AXP2101_PREFER_BAT_MIN_PCT) return Axp2101PowerPolicy.FALLBACK_LOW_BAT;
  if (
    prevPolicy === Axp2101PowerPolicy.FALLBACK_LOW_BAT &&
    batt.percent <= AXP2101_CHG_STOP_PCT
  ) {
    return Axp2101PowerPolicy.FALLBACK_LOW_BAT;
  }
  return Axp2101PowerPolicy.PREFER_BATTERY;
}

export function axp2101PolicyAllowsCharging(policy: Axp2101PowerPolicy): boolean {
  return policy !== Axp2101PowerPolicy.PREFER_BATTERY;
}

export function axp2101PowerPolicyLabel(policy: Axp2101PowerPolicy): string {
  switch (policy) {
    case Axp2101PowerPolicy.PREFER_BATTERY:
      return 'BAT-FIRST (CHG PAUSED)';
    case Axp2101PowerPolicy.FALLBACK_NO_BAT:
      return 'FALLBACK: NO BATTERY';
    case Axp2101PowerPolicy.FALLBACK_LOW_BAT:
      return 'CHG: LOW BAT (<20% -> >50%)';
    case Axp2101PowerPolicy.ALLOW_CHARGE:
    default:
      return 'OBD CHG ALLOWED';
  }
}
