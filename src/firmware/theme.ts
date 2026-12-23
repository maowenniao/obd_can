// Shared ClusterSkin, AmbiLightColor, and stepless brightness helpers
// matching firmware/components/koleos_ui/koleos_ui.c

import { KoleosClusterSkin, VehicleTelemetry } from './protocol';

export interface SkinTheme {
  skin: KoleosClusterSkin;
  label: string;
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
    label: 'ECO',
    accent: '#18D97A',
    cardBg: '#07140E',
    track: '#13261E',
    fuelBg: '#11241C',
    attRing: '#133827',
    spdLow: [0x18, 0xd9, 0x7a],
    spdMid: [0x14, 0xb8, 0xa6],
    spdHigh: [0xea, 0xb3, 0x08],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.COMFORT]: {
    skin: KoleosClusterSkin.COMFORT,
    label: 'COMFORT',
    accent: '#38BDF8',
    cardBg: '#08131E',
    track: '#162636',
    fuelBg: '#162636',
    attRing: '#1A3B52',
    spdLow: [0x22, 0xd3, 0xee],
    spdMid: [0x3b, 0x82, 0xf6],
    spdHigh: [0xf5, 0xd0, 0x00],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.NORMAL]: {
    skin: KoleosClusterSkin.NORMAL,
    label: 'NORMAL',
    accent: '#38BDF8',
    cardBg: '#0D1117',
    track: '#1F2937',
    fuelBg: '#1E293B',
    attRing: '#1E3A4A',
    spdLow: [0x18, 0xd9, 0x7a],
    spdMid: [0x2f, 0x6b, 0xff],
    spdHigh: [0xf5, 0xd0, 0x00],
    spdRed: [0xff, 0x3b, 0x30],
  },
  [KoleosClusterSkin.DYNAMIC]: {
    skin: KoleosClusterSkin.DYNAMIC,
    label: 'DYNAMIC',
    accent: '#F97316',
    cardBg: '#170D0E',
    track: '#2D1A1C',
    fuelBg: '#2A181A',
    attRing: '#442224',
    spdLow: [0xf5, 0x9e, 0x0b],
    spdMid: [0xf9, 0x73, 0x16],
    spdHigh: [0xef, 0x44, 0x44],
    spdRed: [0xff, 0x3b, 0x30],
  },
};

// Preset RGB palette for 0x529 AmbiLightColorStatus values 1..15.
// DDT4ALL labels these generically as "Color 1..15"; confirm exact mapping on vehicle.
export const AMBI_COLORS: readonly { index: number; name: string; hex: string }[] = [
  { index: 1, name: 'Ice Blue', hex: '#38BDF8' },
  { index: 2, name: 'Emerald', hex: '#18D97A' },
  { index: 3, name: 'Violet', hex: '#A855F7' },
  { index: 4, name: 'Amber', hex: '#F59E0B' },
  { index: 5, name: 'Rose Red', hex: '#FF4D6D' },
  { index: 6, name: 'Cyan', hex: '#22D3EE' },
  { index: 7, name: 'Pure White', hex: '#F8FAFC' },
  { index: 8, name: 'Cobalt', hex: '#3B82F6' },
  { index: 9, name: 'Lime', hex: '#84CC16' },
  { index: 10, name: 'Magenta', hex: '#EC4899' },
  { index: 11, name: 'Sunset', hex: '#FB923C' },
  { index: 12, name: 'Teal', hex: '#14B8A6' },
  { index: 13, name: 'Indigo', hex: '#818CF8' },
  { index: 14, name: 'Warm Gold', hex: '#FDE047' },
  { index: 15, name: 'Silver', hex: '#E2E8F0' },
];

export interface ResolvedTheme extends SkinTheme {
  accentSource: 'skin' | 'ambient';
  ambiIndex: number; // 0 if skin default
}

export function resolveTheme(t: VehicleTelemetry): ResolvedTheme {
  const skin = t.clusterSkinValid ? t.clusterSkin : KoleosClusterSkin.NORMAL;
  const base = SKIN_THEMES[skin] ?? SKIN_THEMES[KoleosClusterSkin.NORMAL];
  if (t.ambiColorValid && t.ambiColor >= 1 && t.ambiColor <= 15) {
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
