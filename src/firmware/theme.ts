// Shared ClusterSkin, AmbiLightColor, and stepless brightness helpers
// matching firmware/components/koleos_ui/koleos_ui.c

import { KoleosClusterSkin, VehicleTelemetry } from './protocol';

export interface SkinTheme {
  skin: KoleosClusterSkin;
  label: string;
  name: string;
  accent: string;
  cardBg: string;
  track: string;
  fuelBg: string;
  attRing: string;
  spdLow: readonly [number, number, number];
  spdMid: readonly [number, number, number];
  spdHigh: readonly [number, number, number];
  spdRed: readonly [number, number, number];
}

export const SKIN_THEMES: Record<KoleosClusterSkin, SkinTheme> = {
  [KoleosClusterSkin.ECO]: {
    skin: KoleosClusterSkin.ECO,
    label: 'S1 ECO',
    name: 'ECO',
    accent: '#8FD929',
    cardBg: '#091408',
    track: '#192917',
    fuelBg: '#162814',
    attRing: '#1B3A18',
    spdLow: [0x8f, 0xd9, 0x29],
    spdMid: [0x22, 0xc5, 0x5e],
    spdHigh: [0xea, 0xb3, 0x08],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.COMFORT]: {
    skin: KoleosClusterSkin.COMFORT,
    label: 'S2 CMF',
    name: 'COMFORT',
    accent: '#2E9BFF',
    cardBg: '#0D1117',
    track: '#1F2937',
    fuelBg: '#1E293B',
    attRing: '#1E3A4A',
    spdLow: [0x18, 0xd9, 0x7a],
    spdMid: [0x2e, 0x9b, 0xff],
    spdHigh: [0xf5, 0xd0, 0x00],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.NORMAL]: {
    skin: KoleosClusterSkin.NORMAL,
    label: 'S3 NRM',
    name: 'NORMAL',
    accent: '#C44DFF',
    cardBg: '#110D19',
    track: '#231D30',
    fuelBg: '#201A2C',
    attRing: '#31234A',
    spdLow: [0x38, 0xbd, 0xf8],
    spdMid: [0x81, 0x8c, 0xf8],
    spdHigh: [0xf5, 0xd0, 0x00],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.DYNAMIC]: {
    skin: KoleosClusterSkin.DYNAMIC,
    label: 'S4 DYN',
    name: 'SPORT',
    accent: '#F43F3E',
    cardBg: '#170C0C',
    track: '#2E1818',
    fuelBg: '#2A1616',
    attRing: '#471F1F',
    spdLow: [0xf5, 0x9e, 0x0b],
    spdMid: [0xf9, 0x73, 0x16],
    spdHigh: [0xf4, 0x3f, 0x3e],
    spdRed: [0xff, 0x3b, 0x30],
  },
};

// Exact 5 selectable colors from the Koleos II R-Link 2 Instrument Panel screen:
// 1 Green, 2 Red, 3 Blue, 4 Purple, 5 Gold.
export const AMBI_COLORS: readonly { index: number; name: string; hex: string }[] = [
  { index: 1, name: 'Green', hex: '#8FD929' },
  { index: 2, name: 'Red', hex: '#F43F3E' },
  { index: 3, name: 'Blue', hex: '#2E9BFF' },
  { index: 4, name: 'Purple', hex: '#C44DFF' },
  { index: 5, name: 'Gold', hex: '#E2C04F' },
];

export interface ResolvedTheme extends SkinTheme {
  accentSource: 'skin' | 'ambient';
  ambiIndex: number; // 0 if style default, 1..5 for R-Link 2 colors
}

export function resolveTheme(t: VehicleTelemetry): ResolvedTheme {
  const skin = t.clusterSkinValid ? t.clusterSkin : KoleosClusterSkin.COMFORT;
  const base = SKIN_THEMES[skin] ?? SKIN_THEMES[KoleosClusterSkin.COMFORT];
  if (t.ambiColorValid && t.ambiColor >= 1 && t.ambiColor <= AMBI_COLORS.length) {
    const entry = AMBI_COLORS[t.ambiColor - 1];
    return {
      ...base,
      accent: entry.hex,
      accentSource: 'ambient',
      ambiIndex: t.ambiColor,
    };
  }
  return {
    ...base,
    accentSource: 'skin',
    ambiIndex: 0,
  };
}

export interface BrightnessInfo {
  isNight: boolean;
  nightSource: 'can' | 'rtc';
  hasDimmer: boolean;
  dimmerPct: number;
  targetPct: number; // 15..100
}

export function computeTargetBrightness(t: VehicleTelemetry, hourLocal: number): BrightnessInfo {
  let isNight = false;
  let nightSource: 'can' | 'rtc' = 'rtc';
  if (t.dayNightValid) {
    isNight = t.isNight;
    nightSource = 'can';
  } else if (hourLocal >= 0) {
    isNight = hourLocal >= 20 || hourLocal < 6;
    nightSource = 'rtc';
  }

  if (t.dimmerPct.valid && Number.isFinite(t.dimmerPct.value)) {
    const d = Math.max(0, Math.min(100, t.dimmerPct.value));
    const raw = isNight ? 15 + (d / 100) * 45 : 45 + (d / 100) * 55;
    const targetPct = Math.max(15, Math.min(100, Math.round(raw)));
    return {
      isNight,
      nightSource,
      hasDimmer: true,
      dimmerPct: Math.round(d),
      targetPct,
    };
  }

  const targetPct = t.dayNightValid || hourLocal >= 0 ? (isNight ? 35 : 90) : 80;
  return {
    isNight,
    nightSource,
    hasDimmer: false,
    dimmerPct: targetPct,
    targetPct,
  };
}
