import React, { useEffect, useRef, useState } from 'react';
import ponyoImg from '../assets/images/ponyo_cartoon.png';
import {
  Axp2101Battery,
  axp2101DisplayLevel,
  axp2101FormatP1Footer,
  axp2101FormatP3Dev,
  Axp2101Level,
} from '../firmware/axp2101';
import {
  BootAnimState,
  CompanionState,
  evalShutdownAnim,
  FunMode,
  moodLabel,
} from '../firmware/companion';
import { KoleosFsm, FsmState } from '../firmware/fsm';
import { FuelView } from '../firmware/fuel';
import { imuClampG, imuTotalG, KOLEOS_IMU_DIAL_MAX_G } from '../firmware/imu';
import { BleRemoteState, TrafficLightPhase, TrafficLightView } from '../firmware/trafficLight';
import {
  otaResolveTimeSync,
  OtaSnapshot,
  otaSourceDisplay,
  OtaState,
  otaStateLabel,
  otaTimeIsSynced,
  otaTimeSyncLabel,
  TimeSyncSrc,
} from '../firmware/ota';
import {
  evalShiftAdvice,
  gearLabel,
  KOLEOS_TIRE_FL,
  KOLEOS_TIRE_FR,
  KOLEOS_TIRE_RL,
  KOLEOS_TIRE_RR,
  KOLEOS_TPMS_OFFLINE_RAW,
  KoleosShiftHint,
  KoleosShiftMode,
  VehicleTelemetry,
} from '../firmware/protocol';
import {
  dayAvgKmh,
  DrivingStatsState,
  formatDurationCompact,
  formatYmdShort,
  statsWeekTotals,
} from '../firmware/stats';
import { computeTargetBrightness, resolveTheme, ResolvedTheme } from '../firmware/theme';

const COL = {
  bg: '#000000',
  card: '#0D1117',
  ok: '#18D97A',
  info: '#38BDF8',
  sec: '#8E9299',
  amber: '#F59E0B',
  red: '#FF3B30',
  white: '#FFFFFF',
  rpmBg: '#1F2937',
  fuelBg: '#1E293B',
  spdGreen: [0x18, 0xd9, 0x7a] as const,
  spdBlue: [0x2f, 0x6b, 0xff] as const,
  spdYellow: [0xf5, 0xd0, 0x00] as const,
  spdRed: [0xff, 0x3b, 0x30] as const,
};

const NOUVEL_R_PATH =
  'M17.463 11.99l-4.097-7.692-.924 1.707 3.213 5.985-5.483 10.283L4.69 11.99 11.096 0H9.27L2.882 11.99 9.269 24h1.807zm3.655 0L14.711 0h-1.807L6.517 11.99l4.117 7.712.904-1.707-3.193-6.005 5.463-10.263L19.29 11.99 12.904 24h1.807Z';

const CVT_ALERT_C = 105.0;
const COOLANT_WARN_C = 98.0;
const COOLANT_CRIT_C = 105.0;
const TPMS_LOW_BAR = 2.0;
const TPMS_HIGH_BAR = 3.0;
const TPMS_HOT_C = 75.0;
const FUEL_AMBER_PCT = 18.0;
const OVERSPEED_ON_KMH = 122.0;
const OVERSPEED_OFF_KMH = 120.0;

function mixRgb(
  a: readonly [number, number, number],
  b: readonly [number, number, number],
  t: number,
): string {
  const k = Math.max(0, Math.min(1, t));
  const r = Math.round(a[0] + (b[0] - a[0]) * k);
  const g = Math.round(a[1] + (b[1] - a[1]) * k);
  const bl = Math.round(a[2] + (b[2] - a[2]) * k);
  return `rgb(${r}, ${g}, ${bl})`;
}

function mixRgbTuple(
  a: readonly [number, number, number],
  b: readonly [number, number, number],
  t: number,
): readonly [number, number, number] {
  const k = Math.max(0, Math.min(1, t));
  return [
    Math.round(a[0] + (b[0] - a[0]) * k),
    Math.round(a[1] + (b[1] - a[1]) * k),
    Math.round(a[2] + (b[2] - a[2]) * k),
  ] as const;
}

function rpmArcRgbForSpeed(kmh: number, theme: ResolvedTheme): readonly [number, number, number] {
  if (!Number.isFinite(kmh) || kmh <= 0) return theme.spdLow;
  if (kmh >= 160) return theme.spdRed;
  if (kmh < 80) return mixRgbTuple(theme.spdLow, theme.spdMid, kmh / 80);
  if (kmh < 120) return mixRgbTuple(theme.spdMid, theme.spdHigh, (kmh - 80) / 40);
  return mixRgbTuple(theme.spdHigh, theme.spdRed, (kmh - 120) / 40);
}

function rpmArcColorForSpeed(kmh: number, theme: ResolvedTheme): string {
  const c = rpmArcRgbForSpeed(kmh, theme);
  return `rgb(${c[0]}, ${c[1]}, ${c[2]})`;
}

function speedTextColorForSpeed(kmh: number, valid: boolean, theme: ResolvedTheme): string {
  if (!valid || !Number.isFinite(kmh) || kmh <= 0) return COL.white;
  const target = rpmArcRgbForSpeed(kmh, theme);
  if (kmh < 20) return mixRgb([255, 255, 255], target, kmh / 20);
  return `rgb(${target[0]}, ${target[1]}, ${target[2]})`;
}

function devBatteryColor(batt: Axp2101Battery, accent: string): string {
  switch (axp2101DisplayLevel(batt)) {
    case Axp2101Level.CHARGING:
      return accent;
    case Axp2101Level.HIGH:
      return COL.ok;
    case Axp2101Level.MID:
      return COL.amber;
    case Axp2101Level.LOW:
      return COL.red;
    case Axp2101Level.UNKNOWN:
    default:
      return COL.sec;
  }
}

function gBallColor(totalG: number, accent: string): string {
  if (totalG >= 1.0) return COL.red;
  if (totalG >= 0.7) return COL.amber;
  if (totalG >= 0.4) return COL.ok;
  return accent;
}

function otaStateColor(state: OtaState, accent: string): string {
  switch (state) {
    case OtaState.AP_READY:
    case OtaState.DONE:
      return COL.ok;
    case OtaState.CONNECTING:
    case OtaState.DOWNLOADING:
    case OtaState.STARTING:
      return COL.amber;
    case OtaState.FLASHING:
    case OtaState.REBOOTING:
      return accent;
    case OtaState.ERROR:
      return COL.red;
    default:
      return COL.sec;
  }
}

function polarToCartesian(cx: number, cy: number, r: number, angleDeg: number): [number, number] {
  const rad = (angleDeg * Math.PI) / 180;
  return [cx + r * Math.cos(rad), cy + r * Math.sin(rad)];
}

function describeArc(
  cx: number,
  cy: number,
  r: number,
  startDeg: number,
  sweepDeg: number,
): string {
  const clamped = Math.max(0.01, Math.min(359.9, sweepDeg));
  const endDeg = startDeg + clamped;
  const [x1, y1] = polarToCartesian(cx, cy, r, startDeg);
  const [x2, y2] = polarToCartesian(cx, cy, r, endDeg);
  const largeArc = clamped > 180 ? 1 : 0;
  return `M ${x1.toFixed(2)} ${y1.toFixed(2)} A ${r} ${r} 0 ${largeArc} 1 ${x2.toFixed(2)} ${y2.toFixed(2)}`;
}

export interface TrailPoint {
  lat: number;
  lon: number;
}

interface GaugeDisplayProps {
  page: number;
  onPageChange: (page: number) => void;
  telemetry: VehicleTelemetry;
  fuel: FuelView;
  fsm: KoleosFsm;
  ota: OtaSnapshot;
  boardBattery: Axp2101Battery;
  isDemoMode: boolean;
  canAlive: boolean;
  hourLocal: number;
  brightnessPct?: number;
  trail: TrailPoint[];
  onGZero: () => void;
  onOtaAp: () => void;
  onOtaUrl: () => void;
  onOtaStop: () => void;
  onOtaCycleSource: () => void;
  companion: CompanionState;
  onOrbInteract: (mode: FunMode) => void;
  bootAnim: BootAnimState;
  onBootSkip: () => void;
  drivingStats: DrivingStatsState;
  onResetTodayStats: () => void;
  trafficLight: TrafficLightView;
  onTrafficLightDismiss: () => void;
  bleRemoteState: BleRemoteState;
  onBleRemotePair: () => void;
  onBleRemoteClear: () => void;
}

export function GaugeDisplay({
  page,
  onPageChange,
  telemetry: t,
  fuel,
  fsm,
  ota,
  boardBattery,
  isDemoMode,
  canAlive,
  hourLocal,
  brightnessPct,
  trail,
  onGZero,
  onOtaAp,
  onOtaUrl,
  onOtaStop,
  onOtaCycleSource,
  companion,
  onOrbInteract,
  bootAnim,
  onBootSkip,
  drivingStats,
  onResetTodayStats,
  trafficLight,
  onTrafficLightDismiss,
  bleRemoteState,
  onBleRemotePair,
  onBleRemoteClear,
}: GaugeDisplayProps) {
  const [funMode, setFunMode] = useState<FunMode>('buddy');
  const [statsSelIdx, setStatsSelIdx] = useState<number>(-1);
  const [statsViewTime, setStatsViewTime] = useState<boolean>(false);
  const [statsResetArmed, setStatsResetArmed] = useState<boolean>(false);
  const [attOffset, setAttOffset] = useState<{ pitch: number; roll: number }>({ pitch: 0, roll: 0 });
  const [attCalOk, setAttCalOk] = useState<boolean>(false);
  const pointerStartRef = useRef<{ x: number; y: number } | null>(null);
  const lastTapRef = useRef<number>(0);
  const longPressTimerRef = useRef<number | null>(null);
  const attCalTimerRef = useRef<number | null>(null);
  const statsResetTimerRef = useRef<number | null>(null);
  const overspeedActiveRef = useRef<boolean>(false);
  const shiftHintRef = useRef<KoleosShiftHint>(KoleosShiftHint.NONE);
  const [canLogActive, setCanLogActive] = useState<boolean>(false);
  const [canLogSeq, setCanLogSeq] = useState<number>(0);
  const [canLogFrames, setCanLogFrames] = useState<number>(0);
  const canLogTimerRef = useRef<number | null>(null);

  useEffect(() => {
    if (!canLogActive) {
      if (canLogTimerRef.current) {
        window.clearInterval(canLogTimerRef.current);
        canLogTimerRef.current = null;
      }
      return;
    }
    const startedAt = performance.now();
    canLogTimerRef.current = window.setInterval(() => {
      if (performance.now() - startedAt >= 180000) {
        setCanLogActive(false);
        return;
      }
      setCanLogFrames((n) => n + 185);
    }, 100);
    return () => {
      if (canLogTimerRef.current) {
        window.clearInterval(canLogTimerRef.current);
        canLogTimerRef.current = null;
      }
    };
  }, [canLogActive]);

  const canLogFilename = canLogSeq > 0 ? `SWC${String(canLogSeq).padStart(3, '0')}.CSV` : '';

  const theme = resolveTheme(t);
  const briInfo = computeTargetBrightness(t, hourLocal);
  const effectiveBri = Math.max(15, Math.min(100, brightnessPct ?? briInfo.targetPct));
  // Map hardware brightness [15..100%] smoothly to realistic AMOLED web dim overlay [0.68..0]
  const nightDimOpacity = ((100 - effectiveBri) / 85) * 0.68;

  const handlePointerDown = (e: React.PointerEvent<HTMLDivElement>) => {
    pointerStartRef.current = { x: e.clientX, y: e.clientY };
  };

  const handlePointerUp = (e: React.PointerEvent<HTMLDivElement>) => {
    const start = pointerStartRef.current;
    pointerStartRef.current = null;
    if (!start) return;
    const dx = e.clientX - start.x;
    const dy = e.clientY - start.y;
    if (Math.abs(dx) > 42 && Math.abs(dx) > Math.abs(dy) * 1.2) {
      if (dx < 0) {
        onPageChange((page + 1) % 8);
      } else {
        onPageChange((page + 7) % 8);
      }
      return;
    }

    // Double-tap returns to P1 (ignores buttons)
    const target = e.target as HTMLElement;
    if (target.closest('button')) return;
    const now = performance.now();
    if (lastTapRef.current && now - lastTapRef.current < 340) {
      onPageChange(0);
      lastTapRef.current = 0;
    } else {
      lastTapRef.current = now;
    }
  };

  const startGmLongPress = () => {
    if (longPressTimerRef.current) window.clearTimeout(longPressTimerRef.current);
    longPressTimerRef.current = window.setTimeout(() => {
      onGZero();
      longPressTimerRef.current = null;
    }, 650);
  };

  const clearGmLongPress = () => {
    if (longPressTimerRef.current) {
      window.clearTimeout(longPressTimerRef.current);
      longPressTimerRef.current = null;
    }
  };

  useEffect(() => {
    return () => {
      if (longPressTimerRef.current) {
        window.clearTimeout(longPressTimerRef.current);
        longPressTimerRef.current = null;
      }
      if (statsResetTimerRef.current) {
        window.clearTimeout(statsResetTimerRef.current);
        statsResetTimerRef.current = null;
      }
    };
  }, []);

  // --- P1 computed values ---
  const rpmVal = t.rpm.valid ? Math.max(0, Math.min(6500, t.rpm.value)) : 0;
  const targetSpd = t.speedKmh.valid ? t.speedKmh.value : 0;
  // Keep speed damping synchronized with firmware damp_speed (0.32 factor)
  const dispSpeedRef = useRef<number>(0);
  dispSpeedRef.current = dispSpeedRef.current + (targetSpd - dispSpeedRef.current) * 0.32;
  const spdVal = dispSpeedRef.current;
  const rpmFraction = rpmVal / 6500;
  const rpmColor = rpmArcColorForSpeed(spdVal, theme);
  const speedRgb = rpmArcRgbForSpeed(spdVal, theme);
  const speedTextColor = speedTextColorForSpeed(spdVal, t.speedKmh.valid, theme);
  const speedTextShadow =
    t.speedKmh.valid && spdVal >= 80
      ? `0 0 ${spdVal >= 120 ? 24 : 14}px rgba(${speedRgb.join(', ')}, ${spdVal >= 120 ? 0.45 : 0.25})`
      : 'none';
  const rawSpdForOverspeed = t.speedKmh.valid ? t.speedKmh.value : 0;
  const overspeedActive =
    !t.speedKmh.valid || !Number.isFinite(t.speedKmh.value)
      ? false
      : overspeedActiveRef.current
        ? rawSpdForOverspeed >= OVERSPEED_OFF_KMH
        : rawSpdForOverspeed > OVERSPEED_ON_KMH;
  useEffect(() => {
    overspeedActiveRef.current = overspeedActive;
  }, [overspeedActive]);
  const showOverspeedFlash =
    overspeedActive &&
    !bootAnim.active &&
    !fsm.showSummary &&
    !fsm.fadeActive &&
    fsm.state !== FsmState.SLEEP;
  const statusText = isDemoMode ? theme.modeLabel : !canAlive ? 'NO LINK' : theme.modeLabel;
  const statusColor = !isDemoMode && !canAlive ? COL.red : theme.accent;

  const coolantColor =
    t.coolantC.valid && t.coolantC.value >= COOLANT_CRIT_C
      ? COL.red
      : t.coolantC.valid && t.coolantC.value >= COOLANT_WARN_C
        ? COL.amber
        : theme.accent;

  const fuelColor = fuel.showDashes
    ? theme.accent
    : fuel.red
      ? COL.red
      : fuel.percent <= FUEL_AMBER_PCT || fuel.amber
        ? COL.amber
        : theme.accent;
  const fuelPct = fuel.showDashes ? 0 : Math.max(0, Math.min(100, fuel.percent));
  const cvtAlert = t.cvtOilC.valid && t.cvtOilC.value >= CVT_ALERT_C;
  const fuelAlert =
    !fuel.showDashes && (fuel.red || fuel.amber || fuel.percent <= FUEL_AMBER_PCT);

  // --- P2 TPMS computed ---
  const wheelDefs = [
    { idx: KOLEOS_TIRE_FL, name: 'FL', pos: 'left-[64px] top-[90px] items-end text-right' },
    { idx: KOLEOS_TIRE_FR, name: 'FR', pos: 'left-[290px] top-[90px] items-start text-left' },
    { idx: KOLEOS_TIRE_RR, name: 'RR', pos: 'left-[290px] top-[256px] items-start text-left' },
    { idx: KOLEOS_TIRE_RL, name: 'RL', pos: 'left-[64px] top-[256px] items-end text-right' },
  ];
  let tpmsOfflineCount = 0;
  let tpmsWarnCount = 0;
  for (let i = 0; i < 4; i++) {
    const tire = t.tire[i];
    const offline = !tire.online || !tire.pressureValid || tire.pressureRaw === KOLEOS_TPMS_OFFLINE_RAW;
    if (offline) tpmsOfflineCount++;
    else if (
      tire.pressureBar < TPMS_LOW_BAR ||
      tire.pressureBar > TPMS_HIGH_BAR ||
      (tire.tempValid && tire.tempC >= TPMS_HOT_C)
    ) {
      tpmsWarnCount++;
    }
  }
  const tpmsFooterText =
    tpmsOfflineCount > 0 ? 'SENSOR OFFLINE' : tpmsWarnCount > 0 ? 'CHECK PRESSURE' : 'TPMS OK';
  const tpmsFooterColor = tpmsOfflineCount > 0 ? COL.red : tpmsWarnCount > 0 ? COL.amber : COL.ok;

  // --- P3 Attitude & Power ---
  const steerDeg = t.steerDeg.valid ? t.steerDeg.value : 0;
  const steerPct = Math.max(0, Math.min(100, ((steerDeg + 45) / 90) * 100));
  const rawPitchDeg = t.imuValid ? Math.max(-20, Math.min(30, t.lonG * 18)) : 0;
  const rawRollDeg = t.imuValid ? Math.max(-25, Math.min(25, t.latG * 22)) : 0;
  const pitchDeg = t.imuValid ? Math.max(-20, Math.min(30, rawPitchDeg - attOffset.pitch)) : 0;
  const rollDeg = t.imuValid ? Math.max(-25, Math.min(25, rawRollDeg - attOffset.roll)) : 0;
  const crossDx = Math.max(-28, Math.min(28, rollDeg * 1.6));
  const crossDy = Math.max(-28, Math.min(28, pitchDeg * 1.6));
  const handleAttZero = () => {
    setAttOffset({ pitch: rawPitchDeg, roll: rawRollDeg });
    setAttCalOk(true);
    if (attCalTimerRef.current) window.clearTimeout(attCalTimerRef.current);
    attCalTimerRef.current = window.setTimeout(() => setAttCalOk(false), 1500);
  };

  // --- P4 G-Meter ---
  const [cLat, cLon] = imuClampG(t.latG, t.lonG, KOLEOS_IMU_DIAL_MAX_G);
  const gmRadius = 112;
  const ballX = (cLat / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
  const ballY = (-cLon / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
  const ballColor = gBallColor(t.totalG, theme.accent);

  const shutdownAnim =
    fsm.fadeActive || fsm.state === FsmState.SLEEP
      ? evalShutdownAnim(fsm.fadePct, fsm.state === FsmState.SLEEP)
      : null;

  return (
    <div className="relative flex flex-col items-center select-none">
      {/* Physical aluminum/glass bezel for Waveshare ESP32-S3-Touch-AMOLED-1.75 */}
      <div
        className="relative rounded-full p-[10px] lg:p-[14px] shadow-[0_30px_90px_rgba(0,0,0,0.85),0_0_0_1px_rgba(255,255,255,0.08)]"
        style={{
          background:
            'radial-gradient(circle at 30% 25%, #2a313b 0%, #11151b 55%, #07090d 100%)',
        }}
      >
        {/* Subtle specular rim */}
        <div
          className="pointer-events-none absolute inset-[2px] rounded-full border border-white/10"
          aria-hidden="true"
        />

        {/* Responsive viewport scaling for 466x466 AMOLED canvas */}
        <div className="relative h-[280px] w-[280px] sm:h-[320px] sm:w-[320px] lg:h-[466px] lg:w-[466px] rounded-full overflow-hidden bg-black ring-2 ring-black">
          {/* Logical 466x466 coordinate plane scaled smoothly to container */}
          <div
            onPointerDown={handlePointerDown}
            onPointerUp={handlePointerUp}
            onPointerCancel={() => {
              pointerStartRef.current = null;
              clearGmLongPress();
            }}
            className="gauge-scale-layer absolute left-1/2 top-1/2 h-[466px] w-[466px] origin-center touch-pan-y cursor-grab active:cursor-grabbing bg-black"
          >

            {/* Sliding 8-page tileview */}
            <div
              className="flex h-[466px] w-[3728px] transition-transform duration-300 ease-out"
              style={{ transform: `translateX(-${page * 466}px)` }}
            >
              {/* ================= P1: MAIN (4 distinct Styles x 5 independent colors) ================= */}
              {(() => {
                const skin = theme.skin;
                const isEco = skin === 0;
                const isNormal = skin === 2;
                const isDynamic = skin === 3;
                const pedalPct = t.accelPct.valid ? Math.max(0, Math.min(100, t.accelPct.value)) : 0;
                const torqueMinNm = -80;
                const torqueMaxNm = 200;
                const torqueSpanNm = torqueMaxNm - torqueMinNm;
                const torqueZeroPct = (-torqueMinNm / torqueSpanNm) * 100;
                const torqueVal = t.torqueNm.valid
                  ? Math.max(torqueMinNm, Math.min(torqueMaxNm, t.torqueNm.value))
                  : 0;
                const torqueValPct = t.torqueNm.valid
                  ? ((torqueVal - torqueMinNm) / torqueSpanNm) * 100
                  : torqueZeroPct;
                const torqueNeg = t.torqueNm.valid && torqueVal < 0;
                const torqueLeftPct = Math.min(torqueZeroPct, torqueValPct);
                const torqueWidthPct = t.torqueNm.valid
                  ? Math.abs(torqueValPct - torqueZeroPct)
                  : 0;
                const torqueBarColor = torqueNeg
                  ? COL.info
                  : torqueVal >= 140
                    ? COL.amber
                    : theme.accent;
                const torqueRounded = Math.round(t.torqueNm.value);
                const torqueLabel = t.torqueNm.valid
                  ? `${torqueRounded === 0 ? 0 : torqueRounded}Nm`
                  : '--Nm';

                // Arc geometry per Style (replaces fixed single layout)
                const rpmStart = isEco ? 150 : isNormal ? 130 : isDynamic ? 125 : 135;
                const rpmSweep = isEco ? 240 : isNormal ? 280 : isDynamic ? 290 : 270;
                const rpmWidth = isEco ? 10 : isNormal ? 14 : isDynamic ? 30 : 22;

                const fuelStart = isEco ? 48 : isDynamic ? 62 : 55;
                const fuelSweep = isEco ? 84 : isDynamic ? 56 : 70;
                const fuelWidth = isEco ? 14 : isNormal ? 10 : isDynamic ? 8 : 12;

                // Positions per Style (verified non-overlapping on 466x466 circle)
                const statusTop = isEco ? 62 : isNormal ? 66 : isDynamic ? 68 : 78;
                const speedTop = isEco ? 104 : isNormal ? 124 : isDynamic ? 102 : 116;
                const unitTop = isEco ? 222 : isNormal ? 248 : isDynamic ? 222 : 242;
                const gearClass = isEco
                  ? 'top-[252px] h-[46px] w-[78px] rounded-[14px] border-2'
                  : isNormal
                    ? 'top-[280px] h-[50px] w-[96px] rounded-[25px] border-2'
                    : isDynamic
                      ? 'top-[248px] h-[48px] w-[88px] rounded-[8px] border-[3px]'
                      : 'top-[274px] h-[58px] w-[88px] rounded-[12px] border-2';
                const coolPos = isEco
                  ? 'bottom-[152px] left-[68px] w-[94px]'
                  : isNormal
                    ? 'bottom-[134px] left-[62px] w-[108px]'
                    : isDynamic
                      ? 'bottom-[116px] left-[82px] w-[96px]'
                      : 'bottom-[141px] left-[62px] w-[108px]';
                const fuelPos = isEco
                  ? 'bottom-[152px] right-[68px] w-[94px]'
                  : isNormal
                    ? 'bottom-[134px] right-[62px] w-[108px]'
                    : isDynamic
                      ? 'bottom-[116px] right-[82px] w-[96px]'
                      : 'bottom-[141px] right-[62px] w-[108px]';
                const footerBottom = isEco ? 112 : isNormal ? 94 : isDynamic ? 84 : 96;
                const speedMidY = speedTop + 62;
                const sideWarnTop = speedMidY - 42;
                const sideWarnInset = isDynamic ? 86 : isNormal ? 84 : 76;
                const epbBottom = isEco ? 66 : isNormal ? 56 : isDynamic ? 49 : 58;
                const turnTop = speedMidY + 4;
                const turnInset = sideWarnInset + 2;
                const cvtTop = isEco ? 233 : isNormal ? 242 : isDynamic ? 237 : 234;
                const cvtRight = isDynamic ? 72 : isNormal ? 70 : 66;
                const turnBlinkOn = (Date.now() % 700) < 350;
                const showBrakeWarn = t.brakeValid && t.brakePressed;
                const showSeatbeltWarn = t.seatbeltValid && t.seatbeltUnfastened;
                const showEpbWarn = t.epbValid && t.epbApplied;
                const cruiseMode = t.cruiseValid ? t.cruiseMode : 0;
                const showCruiseWarn = cruiseMode === 1 || cruiseMode === 2;
                const showStartStopWarn = t.startStopValid;
                const hazOn = t.hazardValid && t.hazardOn;
                const showTurnLeft = (hazOn || (t.turnLeftValid && t.turnLeftOn)) && turnBlinkOn;
                const showTurnRight = (hazOn || (t.turnRightValid && t.turnRightOn)) && turnBlinkOn;

                return (
                  <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                    <svg className="pointer-events-none absolute inset-0" width="466" height="466" viewBox="0 0 466 466">
                      {/* Style 3 NORMAL: inner decorative accent ring */}
                      {isNormal && (
                        <circle
                          cx="233"
                          cy="233"
                          r="186"
                          fill="none"
                          stroke={theme.accent}
                          strokeWidth="3"
                          strokeOpacity="0.4"
                        />
                      )}

                      {/* RPM track & indicator */}
                      <path
                        d={describeArc(233, 233, 208, rpmStart, rpmSweep)}
                        fill="none"
                        stroke={theme.track}
                        strokeWidth={rpmWidth}
                        strokeLinecap="round"
                      />
                      {rpmFraction > 0.005 && (
                        <path
                          d={describeArc(233, 233, 208, rpmStart, rpmFraction * rpmSweep)}
                          fill="none"
                          stroke={rpmColor}
                          strokeWidth={rpmWidth}
                          strokeLinecap="round"
                          style={{ filter: `drop-shadow(0 0 6px ${rpmColor}55)` }}
                        />
                      )}

                      {/* Fuel track & indicator (hidden in Sport/Dynamic theme so bottom icons stay clear) */}
                      {!isDynamic && (
                        <>
                          <path
                            d={describeArc(233, 233, 186, fuelStart, fuelSweep)}
                            fill="none"
                            stroke={theme.fuelBg}
                            strokeWidth={fuelWidth}
                            strokeLinecap="round"
                          />
                          {fuelPct > 0.5 && (() => {
                            const fillSweep = (fuelPct / 100) * fuelSweep;
                            return (
                              <path
                                d={describeArc(233, 233, 186, fuelStart + fuelSweep - fillSweep, fillSweep)}
                                fill="none"
                                stroke={fuelColor}
                                strokeWidth={fuelWidth}
                                strokeLinecap="round"
                              />
                            );
                          })()}
                        </>
                      )}
                    </svg>

                    {/* Status line */}
                    <div
                      className="absolute left-0 right-0 text-center font-sans text-[22px] font-bold tracking-wider transition-all duration-200"
                      style={{ top: statusTop, color: statusColor }}
                    >
                      {statusText}
                    </div>

                    {/* Style-specific extra top readout: ECO=Pedal%, NORMAL=RPM */}
                    {(isEco || isNormal) && (
                      <div
                        className="absolute left-0 right-0 text-center font-mono leading-tight"
                        style={{ top: isEco ? 88 : 93 }}
                      >
                        <span className="mr-1.5 text-[11px] font-semibold tracking-widest" style={{ color: COL.sec }}>
                          {isEco ? 'PEDAL' : 'RPM'}
                        </span>
                        <span
                          className="text-[18px] font-bold tabular-nums"
                          style={{
                            color: isEco && pedalPct >= 45 ? COL.amber : theme.accent,
                          }}
                        >
                          {isEco
                            ? t.accelPct.valid
                              ? `${Math.round(pedalPct)}%`
                              : '--%'
                            : t.rpm.valid
                              ? Math.round(rpmVal)
                              : '--'}
                        </span>
                      </div>
                    )}

                    {/* Style 4 DYNAMIC: top throttle / boost bar */}
                    {isDynamic && (
                      <div
                        className="absolute left-1/2 top-[96px] h-[8px] w-[150px] -translate-x-1/2 overflow-hidden rounded-full"
                        style={{ backgroundColor: theme.track }}
                      >
                        <div
                          className="h-full rounded-full transition-all duration-100"
                          style={{
                            width: `${pedalPct}%`,
                            backgroundColor: pedalPct >= 80 ? COL.red : theme.accent,
                          }}
                        />
                      </div>
                    )}

                    {/* Speed 128px */}
                    <div
                      className="absolute left-0 right-0 text-center font-sans text-[128px] font-bold leading-none tracking-tight tabular-nums transition-all duration-200"
                      style={{
                        top: speedTop,
                        color: speedTextColor,
                        textShadow: speedTextShadow,
                      }}
                    >
                      {t.speedKmh.valid ? Math.round(t.speedKmh.value) : '--'}
                    </div>

                    <div
                      className="absolute left-0 right-0 text-center font-sans text-[20px] font-medium transition-all duration-200"
                      style={{ top: unitTop, color: COL.sec }}
                    >
                      km/h
                    </div>

                    {/* Gear badge */}
                    <div
                      className={`absolute left-1/2 flex -translate-x-1/2 items-center justify-center transition-all duration-200 ${gearClass}`}
                      style={{ backgroundColor: theme.cardBg, borderColor: theme.accent }}
                    >
                      <span className="font-sans text-[28px] font-bold text-white">
                        {t.gearValid ? gearLabel(t.gear) : '-'}
                      </span>
                    </div>

                    {/* Style 1 ECO: asymmetric torque bar (-80..200 Nm) neatly between COOLANT and FUEL */}
                    {isEco && (
                      <div className="absolute left-1/2 top-[308px] flex w-[120px] -translate-x-1/2 flex-col items-center">
                        <div
                          className="relative h-[8px] w-full overflow-hidden rounded-full"
                          style={{ backgroundColor: theme.track }}
                        >
                          <div
                            className="absolute top-0 bottom-0 transition-all duration-100"
                            style={{
                              left: `${torqueLeftPct}%`,
                              width: `${torqueWidthPct}%`,
                              backgroundColor: torqueBarColor,
                              borderRadius: torqueNeg
                                ? '9999px 0 0 9999px'
                                : '0 9999px 9999px 0',
                            }}
                          />
                          <div
                            className="pointer-events-none absolute top-0 h-full w-[2px] -translate-x-1/2 bg-white/60"
                            style={{ left: `${torqueZeroPct}%` }}
                          />
                        </div>
                        <div
                          className="mt-[2px] font-mono text-[10px] font-semibold leading-none tracking-wider tabular-nums"
                          style={{ color: COL.sec }}
                        >
                          TRQ {torqueLabel}
                        </div>
                      </div>
                    )}

                    {/* Coolant readout */}
                    <div className={`absolute text-center transition-all duration-200 ${coolPos}`}>
                      <div
                        className={`${isDynamic ? 'text-[22px]' : 'text-[26px]'} font-sans font-bold leading-tight tabular-nums`}
                        style={{ color: coolantColor }}
                      >
                        {t.coolantC.valid ? `${Math.round(t.coolantC.value)}°C` : '--°C'}
                      </div>
                      <div className="font-sans text-[13px] font-medium tracking-wider" style={{ color: COL.sec }}>
                        COOLANT
                      </div>
                    </div>

                    {/* Style 4 DYNAMIC: center Torque readout cleanly below gear box */}
                    {isDynamic && (
                      <div className="absolute bottom-[116px] left-1/2 w-[108px] -translate-x-1/2 text-center">
                        <div
                          className="font-sans text-[22px] font-bold leading-tight tabular-nums"
                          style={{ color: theme.accent }}
                        >
                          {torqueLabel}
                        </div>
                        <div className="font-sans text-[13px] font-medium tracking-wider" style={{ color: COL.sec }}>
                          TORQUE
                        </div>
                      </div>
                    )}

                    {/* Fuel readout */}
                    <div className={`absolute text-center transition-all duration-200 ${fuelPos}`}>
                      <div
                        className={`${isDynamic ? 'text-[22px]' : 'text-[26px]'} font-sans font-bold leading-tight tabular-nums`}
                        style={{ color: fuelColor }}
                      >
                        {fuel.showDashes ? '-- L' : `${Math.round(fuel.liters)} L`}
                      </div>
                      <div className="font-sans text-[13px] font-medium tracking-wider" style={{ color: COL.sec }}>
                        FUEL
                      </div>
                    </div>

                    {/* Footer voltage | odometer | onboard AXP2101 battery % */}
                    <div
                      className="absolute left-0 right-0 text-center font-mono text-[16px] font-medium tabular-nums transition-all duration-200"
                      style={{ bottom: footerBottom, color: COL.sec }}
                    >
                      {axp2101FormatP1Footer(
                        t.moduleVoltageV.valid,
                        t.moduleVoltageV.value,
                        t.odometerKm.valid,
                        t.odometerKm.value,
                        boardBattery,
                      )}
                    </div>

                    {/* Brake pedal warning icon (left of speed) */}
                    {showBrakeWarn && (
                      <div
                        className="pointer-events-none absolute flex h-[38px] w-[38px] items-center justify-center drop-shadow-[0_0_6px_rgba(255,59,48,0.55)]"
                        style={{ top: sideWarnTop, left: sideWarnInset }}
                        title="Brake Pedal Pressed"
                      >
                        <svg width="38" height="38" viewBox="0 0 38 38" fill="none">
                          <path d="M8.5 9.5A14.5 14.5 0 0 0 8.5 28.5" stroke="#FF3B30" strokeWidth="2.8" strokeLinecap="round" />
                          <path d="M29.5 9.5A14.5 14.5 0 0 1 29.5 28.5" stroke="#FF3B30" strokeWidth="2.8" strokeLinecap="round" />
                          <path d="M24 9.5L16.5 21.5" stroke="#FF3B30" strokeWidth="3" strokeLinecap="round" />
                          <path d="M11 24.5L22.5 19.5" stroke="#FF3B30" strokeWidth="4.6" strokeLinecap="round" />
                          <path d="M13 11L16 14.5M9.5 16L13.5 17.8" stroke="#FF3B30" strokeWidth="2" strokeLinecap="round" />
                        </svg>
                      </div>
                    )}

                    {/* Seatbelt unfastened warning icon (right of speed) */}
                    {showSeatbeltWarn && (
                      <div
                        className="pointer-events-none absolute flex h-[38px] w-[38px] items-center justify-center drop-shadow-[0_0_6px_rgba(255,59,48,0.55)]"
                        style={{ top: sideWarnTop, right: sideWarnInset }}
                        title="Seatbelt Unfastened"
                      >
                        <svg width="38" height="38" viewBox="0 0 38 38" fill="none">
                          <circle cx="19" cy="10" r="4.8" fill="#FF3B30" />
                          <rect x="9.5" y="17.5" width="19" height="14.5" rx="5.5" stroke="#FF3B30" strokeWidth="2.8" />
                          <path d="M29.5 16L8.5 30" stroke="#FF3B30" strokeWidth="3.8" strokeLinecap="round" />
                        </svg>
                      </div>
                    )}

                    {/* Cruise Control (0x412 0x58) / Speed Limiter (0x412 0x28) mutually exclusive icon left of EPB */}
                    {showCruiseWarn && (
                      <div
                        className="pointer-events-none absolute flex h-[34px] w-[34px] -translate-x-1/2 items-center justify-center"
                        style={{
                          bottom: epbBottom,
                          left: 'calc(50% - 46px)',
                          filter:
                            cruiseMode === 2
                              ? 'drop-shadow(0 0 6px rgba(245,158,11,0.55))'
                              : 'drop-shadow(0 0 6px rgba(24,217,122,0.55))',
                        }}
                        title={cruiseMode === 2 ? 'Speed Limiter Active (0x412 0x28)' : 'Cruise Control Active (0x412 0x58)'}
                      >
                        {cruiseMode === 2 ? (
                          <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                            <path d="M5.2 12.9A12 12 0 0 1 28.8 12.9" stroke="#F59E0B" strokeWidth="2" strokeLinecap="round" />
                            <line x1="6" y1="15" x2="28" y2="15" stroke="#F59E0B" strokeWidth="2" strokeLinecap="round" />
                            <line x1="15" y1="15" x2="22" y2="8" stroke="#F59E0B" strokeWidth="2" strokeLinecap="round" />
                            <text
                              x="17"
                              y="29"
                              textAnchor="middle"
                              fill="#F59E0B"
                              fontSize="11"
                              fontWeight="700"
                              fontFamily="system-ui, sans-serif"
                            >
                              LIM
                            </text>
                          </svg>
                        ) : (
                          <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                            <path d="M7.2 24.9A12 12 0 1 1 26.8 24.9" stroke="#18D97A" strokeWidth="2" strokeLinecap="round" />
                            <line x1="17" y1="18" x2="24" y2="11" stroke="#18D97A" strokeWidth="2" strokeLinecap="round" />
                            <circle cx="17" cy="18" r="2" fill="#18D97A" />
                            <polygon points="24,11 31,7 28,14" fill="#18D97A" />
                          </svg>
                        )}
                      </div>
                    )}

                    {/* Electronic Parking Brake (EPB) warning icon (below odometer) */}
                    {showEpbWarn && (
                      <div
                        className="pointer-events-none absolute left-1/2 flex h-[34px] w-[34px] -translate-x-1/2 items-center justify-center drop-shadow-[0_0_6px_rgba(255,59,48,0.55)]"
                        style={{ bottom: epbBottom }}
                        title="Electronic Parking Brake Applied"
                      >
                        <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                          <circle cx="17" cy="17" r="10" stroke="#FF3B30" strokeWidth="2.2" />
                          <path d="M7.5 6.8A14.5 14.5 0 0 0 7.5 27.2" stroke="#FF3B30" strokeWidth="2.2" strokeLinecap="round" />
                          <path d="M26.5 6.8A14.5 14.5 0 0 1 26.5 27.2" stroke="#FF3B30" strokeWidth="2.2" strokeLinecap="round" />
                          <text
                            x="17"
                            y="22.5"
                            textAnchor="middle"
                            fill="#FF3B30"
                            fontSize="16"
                            fontWeight="700"
                            fontFamily="system-ui, sans-serif"
                          >
                            P
                          </text>
                        </svg>
                      </div>
                    )}

                    {/* Auto Start-Stop (0x411 B4 bit7) icon right of EPB */}
                    {showStartStopWarn && (() => {
                      const ssCol = t.startStopOff ? '#F59E0B' : '#18D97A';
                      return (
                        <div
                          className="pointer-events-none absolute flex h-[34px] w-[34px] -translate-x-1/2 items-center justify-center"
                          style={{
                            bottom: epbBottom,
                            left: 'calc(50% + 46px)',
                            filter: t.startStopOff
                              ? 'drop-shadow(0 0 6px rgba(245,158,11,0.55))'
                              : 'drop-shadow(0 0 6px rgba(24,217,122,0.55))',
                          }}
                          title={t.startStopOff ? 'Auto Start-Stop Disabled (0x411 0x80)' : 'Auto Start-Stop Enabled (0x411 0x00)'}
                        >
                          <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                            <path d="M27.4 23.0A12 12 0 1 1 23.9 7.2" stroke={ssCol} strokeWidth="2" strokeLinecap="round" />
                            <polygon points="28,10 25,4 21,10" fill={ssCol} />
                            <text
                              x="17"
                              y="22"
                              textAnchor="middle"
                              fill={ssCol}
                              fontSize="14"
                              fontWeight="700"
                              fontFamily="system-ui, sans-serif"
                            >
                              A
                            </text>
                            {t.startStopOff && (
                              <line x1="28" y1="6" x2="6" y2="28" stroke="#F59E0B" strokeWidth="2" strokeLinecap="round" />
                            )}
                          </svg>
                        </div>
                      );
                    })()}

                    {/* Left turn signal icon (below brake icon) */}
                    {showTurnLeft && (
                      <div
                        className="pointer-events-none absolute flex h-[34px] w-[34px] items-center justify-center drop-shadow-[0_0_7px_rgba(24,217,122,0.7)]"
                        style={{ top: turnTop, left: turnInset }}
                        title="Left Turn Signal"
                      >
                        <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                          <path d="M3 17L15 7V13H30V21H15V27L3 17Z" fill="#18D97A" />
                        </svg>
                      </div>
                    )}

                    {/* Right turn signal icon (below seatbelt icon) */}
                    {showTurnRight && (
                      <div
                        className="pointer-events-none absolute flex h-[34px] w-[34px] items-center justify-center drop-shadow-[0_0_7px_rgba(24,217,122,0.7)]"
                        style={{ top: turnTop, right: turnInset }}
                        title="Right Turn Signal"
                      >
                        <svg width="34" height="34" viewBox="0 0 34 34" fill="none">
                          <path d="M31 17L19 7V13H4V21H19V27L31 17Z" fill="#18D97A" />
                        </svg>
                      </div>
                    )}

                {/* Tappable CVT warning badge (cleanly below left turn icon, above COOLANT) */}
                {cvtAlert && (
                  <button
                    type="button"
                    onClick={(e) => {
                      e.stopPropagation();
                      onPageChange(2);
                    }}
                    className="absolute flex h-[24px] w-[58px] items-center justify-center rounded-full text-[12px] font-extrabold text-black shadow-lg animate-pulse cursor-pointer"
                    style={{ top: cvtTop, left: cvtRight, backgroundColor: COL.amber }}
                    title="CVT oil over threshold — tap to open P3"
                  >
                    CVT
                  </button>
                )}

                {/* Symmetric low-fuel warning badge (cleanly below right turn icon, above FUEL) */}
                {fuelAlert && (
                  <div
                    className="pointer-events-none absolute flex h-[24px] w-[58px] items-center justify-center rounded-full text-[12px] font-extrabold shadow-lg animate-pulse"
                    style={{
                      top: cvtTop,
                      right: cvtRight,
                      backgroundColor: fuel.red ? COL.red : COL.amber,
                      color: fuel.red ? COL.white : COL.bg,
                    }}
                    title="Low fuel warning"
                  >
                    FUEL
                  </div>
                )}
                  </div>
                );
              })()}

              {/* ================= P2: TPMS ================= */}
              <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                <div className="absolute left-0 right-0 top-[28px] text-center font-sans text-[24px] font-bold tracking-wider text-white">
                  TPMS
                </div>

                {/* Built-in Koleos II SUV image from firmware/components/koleos_ui/koleos_suv_img.c */}
                <img
                  src="/koleos_suv_img.png"
                  width={100}
                  height={195}
                  alt="Koleos II"
                  draggable={false}
                  className="pointer-events-none absolute left-1/2 top-[239px] h-[195px] w-[100px] -translate-x-1/2 -translate-y-1/2 select-none"
                />

                {/* Borderless inward FL/FR/RR/RL readouts */}
                {wheelDefs.map(({ idx, name, pos }) => {
                  const tire = t.tire[idx];
                  const offline =
                    !tire.online || !tire.pressureValid || tire.pressureRaw === KOLEOS_TPMS_OFFLINE_RAW;
                  const warn =
                    !offline &&
                    (tire.pressureBar < TPMS_LOW_BAR ||
                      tire.pressureBar > TPMS_HIGH_BAR ||
                      (tire.tempValid && tire.tempC >= TPMS_HOT_C));
                  const pColor = offline ? COL.red : warn ? COL.amber : COL.ok;
                  const tColor = offline ? COL.red : warn ? COL.amber : COL.sec;
                  return (
                    <div key={name} className={`absolute flex w-[112px] flex-col ${pos}`}>
                      <span className="font-sans text-[17px] font-semibold" style={{ color: COL.sec }}>
                        {name}
                      </span>
                      <span
                        className="font-sans text-[36px] font-bold leading-tight tabular-nums"
                        style={{ color: pColor }}
                      >
                        {offline ? '--' : tire.pressureBar.toFixed(2)}
                      </span>
                      <span className="font-sans text-[16px] font-medium tabular-nums" style={{ color: tColor }}>
                        {offline
                          ? 'OFFLINE'
                          : `bar  ${tire.tempValid ? `${Math.round(tire.tempC)}°C` : '--°C'}`}
                      </span>
                    </div>
                  );
                })}

                <div
                  className="absolute bottom-[40px] left-0 right-0 text-center font-sans text-[22px] font-bold tracking-wider"
                  style={{ color: tpmsFooterColor }}
                >
                  {tpmsFooterText}
                </div>
              </div>

              {/* ================= P3: TELEMETRY & POWER ================= */}
              <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                <div className="absolute left-0 right-0 top-[32px] text-center font-sans text-[20px] font-bold tracking-wider text-white">
                  TELEMETRY & POWER
                </div>

                {/* Steering arc (left) */}
                <div className="absolute left-[26px] top-[128px] w-[104px] text-center">
                  <div className="font-sans text-[14px] font-semibold tracking-wider" style={{ color: COL.sec }}>
                    STEERING
                  </div>
                  <svg width="96" height="96" viewBox="0 0 96 96" className="mx-auto mt-1">
                    <path
                      d={describeArc(48, 48, 36, 145, 90)}
                      fill="none"
                      stroke={theme.track}
                      strokeWidth="11"
                      strokeLinecap="round"
                    />
                    <path
                      d={describeArc(48, 48, 36, 145, Math.max(2, (steerPct / 100) * 90))}
                      fill="none"
                      stroke={theme.accent}
                      strokeWidth="11"
                      strokeLinecap="round"
                    />
                  </svg>
                  <div className="-mt-2 font-mono text-[15px] font-semibold tabular-nums transition-colors duration-300" style={{ color: theme.accent }}>
                    {t.steerDeg.valid ? `STR ${steerDeg >= 0 ? '+' : ''}${steerDeg.toFixed(1)}°` : 'STR --'}
                  </div>
                </div>

                {/* Attitude meter (center-right) */}
                <div className="absolute left-[144px] top-[58px] h-[214px] w-[214px]">
                  <svg width="214" height="214" viewBox="0 0 214 214">
                    {/* Outer ring */}
                    <path
                      d={describeArc(107, 107, 88, 120, 300)}
                      fill="none"
                      stroke={theme.attRing}
                      strokeWidth="3"
                    />
                    {/* Tick marks */}
                    {Array.from({ length: 26 }).map((_, i) => {
                      const angle = 120 + (i / 25) * 300;
                      const major = i % 5 === 0;
                      const [x1, y1] = polarToCartesian(107, 107, 88, angle);
                      const [x2, y2] = polarToCartesian(107, 107, major ? 76 : 82, angle);
                      return (
                        <line
                          key={i}
                          x1={x1}
                          y1={y1}
                          x2={x2}
                          y2={y2}
                          stroke={major ? theme.accent : COL.sec}
                          strokeWidth={major ? 2 : 1}
                        />
                      );
                    })}
                    {/* Crosshair */}
                    <line
                      x1={107 - 52 + crossDx}
                      y1={107 + crossDy}
                      x2={107 + 52 + crossDx}
                      y2={107 + crossDy}
                      stroke={COL.amber}
                      strokeWidth="4"
                      strokeLinecap="round"
                    />
                    <line
                      x1={107 + crossDx}
                      y1={107 - 52 + crossDy}
                      x2={107 + crossDx}
                      y2={107 + 52 + crossDy}
                      stroke={theme.accent}
                      strokeWidth="3"
                      strokeLinecap="round"
                    />
                  </svg>
                  <span className="absolute left-1/2 top-[20px] -translate-x-1/2 font-mono text-[13px]" style={{ color: COL.sec }}>30°</span>
                  <span className="absolute right-[24px] top-[52px] font-mono text-[13px]" style={{ color: COL.sec }}>10°</span>
                  <span className="absolute right-[16px] top-[101px] font-mono text-[13px]" style={{ color: COL.sec }}>0°</span>
                  <span className="absolute right-[22px] bottom-[48px] font-mono text-[13px]" style={{ color: COL.sec }}>-10°</span>
                  <span className="absolute left-1/2 bottom-[16px] -translate-x-1/2 font-mono text-[13px]" style={{ color: COL.sec }}>-20°</span>
                </div>

                {/* Pitch / Roll labels */}
                <div className="absolute left-[138px] top-[270px] w-[112px] text-center font-mono text-[15px] font-semibold text-white tabular-nums">
                  {t.imuValid ? `PITCH ${pitchDeg >= 0 ? '+' : ''}${pitchDeg.toFixed(1)}°` : 'PITCH --'}
                </div>
                <div
                  className="absolute left-[260px] top-[270px] w-[112px] text-center font-mono text-[15px] font-semibold tabular-nums transition-colors duration-300"
                  style={{ color: theme.accent }}
                >
                  {t.imuValid ? `ROLL ${rollDeg >= 0 ? '+' : ''}${rollDeg.toFixed(1)}°` : 'ROLL --'}
                </div>

                {/* Battery card (x=58, y=300, 168x78) */}
                <div
                  className="absolute left-[58px] top-[300px] flex h-[78px] w-[168px] flex-col items-center justify-between rounded-[14px] border-2 px-2 py-[12px] transition-colors duration-300"
                  style={{ backgroundColor: theme.cardBg, borderColor: COL.amber }}
                >
                  <div className="w-[148px] truncate font-mono text-[14px] font-bold tabular-nums text-center leading-tight" style={{ color: COL.amber }}>
                    {t.moduleVoltageV.valid ? `${t.moduleVoltageV.value.toFixed(1)}V` : '--.-V'}
                    {'  SOC '}
                    {t.batterySocPct.valid ? `${Math.round(Math.max(0, Math.min(100, t.batterySocPct.value)))}%` : '--%'}
                  </div>
                  <div
                    className="w-[148px] truncate text-center font-mono text-[14px] font-semibold tabular-nums leading-tight"
                    style={{ color: devBatteryColor(boardBattery, theme.accent) }}
                  >
                    {axp2101FormatP3Dev(boardBattery)}
                  </div>
                </div>

                {/* CVT card (x=240, y=300, 168x78 — CVT temp & speed) */}
                <div
                  className="absolute left-[240px] top-[300px] flex h-[78px] w-[168px] flex-col items-center justify-between rounded-[14px] border-2 px-2 py-[12px] transition-colors duration-300"
                  style={{ backgroundColor: theme.cardBg, borderColor: theme.accent }}
                >
                  <div
                    className="w-[148px] truncate font-mono text-[16px] font-bold tabular-nums text-center leading-tight"
                    style={{
                      color: t.cvtOilC.valid && t.cvtOilC.value >= CVT_ALERT_C ? COL.red : COL.ok,
                    }}
                  >
                    {t.cvtOilC.valid ? `CVT ${Math.round(t.cvtOilC.value)}°C` : 'CVT --°C'}
                  </div>
                  <div
                    className="w-[148px] truncate text-center font-mono text-[14px] font-semibold tabular-nums leading-tight transition-colors duration-300"
                    style={{ color: theme.accent }}
                  >
                    {t.speedKmh.valid ? `${Math.round(t.speedKmh.value)} km/h` : 'SPD --'}
                  </div>
                </div>

                {/* Attitude ZERO calibration button */}
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    handleAttZero();
                  }}
                  className="absolute bottom-[40px] left-1/2 flex h-[28px] w-[88px] -translate-x-1/2 items-center justify-center rounded-full border-2 font-sans text-[13px] font-bold transition active:scale-95 cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: attCalOk ? COL.ok : theme.accent,
                    color: attCalOk ? COL.ok : COL.white,
                  }}
                >
                  {attCalOk ? 'CAL OK' : 'ZERO'}
                </button>
              </div>

              {/* ================= P4: G-METER ================= */}
              <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                <div className="absolute left-0 right-0 top-[26px] text-center font-sans text-[15px] font-bold tracking-[0.18em] text-white">
                  G-METER
                </div>
                <div
                  className="absolute left-0 right-0 top-[48px] text-center font-mono text-[22px] font-bold tabular-nums"
                  style={{ color: t.imuValid ? ballColor : theme.accent }}
                >
                  {t.imuValid ? `TOTAL ${t.totalG.toFixed(2)}` : 'TOTAL --'}
                </div>

                {/* Radar dial (long-press to zero) */}
                <div
                  onPointerDown={startGmLongPress}
                  onPointerUp={clearGmLongPress}
                  onPointerLeave={clearGmLongPress}
                  className="absolute left-1/2 top-[237px] h-[268px] w-[268px] -translate-x-1/2 -translate-y-1/2 rounded-full"
                >
                  <svg width="268" height="268" viewBox="0 0 268 268">
                    <circle cx="134" cy="134" r="130" fill="none" stroke={COL.sec} strokeOpacity="0.6" strokeWidth="2" />
                    <circle cx="134" cy="134" r="86" fill="none" stroke={COL.sec} strokeOpacity="0.6" strokeWidth="2" />
                    <circle cx="134" cy="134" r="43" fill="none" stroke={COL.sec} strokeOpacity="0.6" strokeWidth="2" />
                    <line x1="4" y1="134" x2="264" y2="134" stroke={COL.sec} strokeOpacity="0.45" strokeWidth="1" />
                    <line x1="134" y1="4" x2="134" y2="264" stroke={COL.sec} strokeOpacity="0.45" strokeWidth="1" />

                    {/* Fading trail */}
                    {t.imuValid &&
                      trail.map((pt, i) => {
                        const [tl, tlo] = imuClampG(pt.lat, pt.lon, KOLEOS_IMU_DIAL_MAX_G);
                        const tx = 134 + (tl / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
                        const ty = 134 + (-tlo / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
                        const opa = (30 + i * 18) / 255;
                        return (
                          <circle
                            key={i}
                            cx={tx}
                            cy={ty}
                            r="4"
                            fill={gBallColor(imuTotalG(pt.lat, pt.lon), theme.accent)}
                            fillOpacity={opa}
                          />
                        );
                      })}

                    {/* Live G-ball */}
                    {t.imuValid && (
                      <g>
                        <circle
                          cx={134 + ballX}
                          cy={134 + ballY}
                          r="15"
                          fill={ballColor}
                          fillOpacity="0.28"
                        />
                        <circle
                          cx={134 + ballX}
                          cy={134 + ballY}
                          r="11"
                          fill={ballColor}
                          stroke={COL.white}
                          strokeWidth="2"
                        />
                      </g>
                    )}
                  </svg>

                  {/* Dial axis & ring labels (aligned to koleos_ui.c make_gm_mark offsets) */}
                  <span className="pointer-events-none absolute left-1/2 top-[26px] -translate-x-1/2 -translate-y-1/2 font-mono text-[12px]" style={{ color: COL.sec }}>ACCEL</span>
                  <span className="pointer-events-none absolute left-1/2 bottom-[26px] -translate-x-1/2 translate-y-1/2 font-mono text-[12px]" style={{ color: COL.sec }}>BRAKE</span>
                  <span className="pointer-events-none absolute left-[22px] top-1/2 -translate-x-1/2 -translate-y-1/2 font-mono text-[12px]" style={{ color: COL.sec }}>L</span>
                  <span className="pointer-events-none absolute right-[22px] top-1/2 translate-x-1/2 -translate-y-1/2 font-mono text-[12px]" style={{ color: COL.sec }}>R</span>
                  <span className="pointer-events-none absolute left-[172px] top-[96px] -translate-x-1/2 -translate-y-1/2 font-mono text-[11px]" style={{ color: COL.sec }}>0.5</span>
                  <span className="pointer-events-none absolute left-[196px] top-[72px] -translate-x-1/2 -translate-y-1/2 font-mono text-[11px]" style={{ color: COL.sec }}>1.0</span>
                  <span className="pointer-events-none absolute left-[220px] top-[48px] -translate-x-1/2 -translate-y-1/2 font-mono text-[11px]" style={{ color: COL.sec }}>1.5</span>
                </div>

                {/* LAT / PEAK / LON readouts */}
                <div className="absolute bottom-[78px] left-[66px] font-mono text-[14px] font-semibold tabular-nums transition-colors duration-300" style={{ color: theme.accent }}>
                  {t.imuValid ? `LAT ${t.latG >= 0 ? '+' : ''}${t.latG.toFixed(2)}` : 'LAT --'}
                </div>
                <div className="absolute bottom-[78px] left-1/2 -translate-x-1/2 font-mono text-[14px] font-semibold tabular-nums" style={{ color: COL.amber }}>
                  {t.imuValid ? `PEAK ${t.peakTotalG.toFixed(2)}` : 'PEAK --'}
                </div>
                <div className="absolute bottom-[78px] right-[66px] font-mono text-[14px] font-semibold tabular-nums transition-colors duration-300" style={{ color: theme.accent }}>
                  {t.imuValid ? `LON ${t.lonG >= 0 ? '+' : ''}${t.lonG.toFixed(2)}` : 'LON --'}
                </div>

                {/* ZERO pill button */}
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    onGZero();
                  }}
                  className="absolute bottom-[40px] left-1/2 flex h-[28px] w-[88px] -translate-x-1/2 items-center justify-center rounded-full border-2 font-sans text-[13px] font-bold text-white transition active:scale-95 cursor-pointer"
                  style={{ backgroundColor: theme.cardBg, borderColor: theme.accent }}
                >
                  ZERO
                </button>
              </div>

              {/* ================= P5: PONYO / HYDRO WATER BALL ================= */}
              {(() => {
                const moodColor =
                  companion.mood === 'brake'
                    ? COL.red
                    : companion.mood === 'happy'
                      ? '#FB7185'
                      : companion.mood === 'sport'
                        ? COL.amber
                        : companion.mood === 'sleepy'
                          ? COL.sec
                          : theme.accent;
                const petWiggle = companion.petSec > 0 ? Math.sin(companion.petSec * 20) * 6.5 : 0;
                const bx = companion.x * 26 + petWiggle * 0.45;
                const bobY =
                  companion.mood === 'sport'
                    ? Math.sin(companion.wavePhase * 1.4) * 3.5
                    : Math.sin(companion.wavePhase * 0.7) * 1.8;
                const by = companion.y * 14 + companion.hopY * 22 + bobY;
                const baseScale =
                  companion.mood === 'sport' ? 1.04 : companion.mood === 'brake' ? 0.96 : 1.0;
                const sx = (baseScale * (1 + companion.hopY * 0.08)).toFixed(3);
                const sy = (baseScale * (1 - companion.hopY * 0.10)).toFixed(3);
                const tilt = (companion.tiltDeg * 0.65 + petWiggle).toFixed(1);
                const gazeX = companion.lookX * 2.5;
                const gazeY = companion.lookY * 1.8;
                const petLift = (1.55 - companion.petSec) * 18;
                const heartOpa = companion.petSec > 0.35 ? 1 : Math.max(0, companion.petSec / 0.35);
                const sleepBubbleR = 5.5 + (Math.sin(companion.wavePhase * 0.9) + 1) * 3.2;

                const slope = Math.tan((companion.sloshDeg * Math.PI) / 180);
                const baseY = 124 + companion.y * 28;
                const wavePts: string[] = [];
                for (let i = 0; i <= 18; i++) {
                  const u = i / 18;
                  const px = u * 248;
                  const dx = px - 124;
                  const wave =
                    Math.sin(u * Math.PI * 2 + companion.wavePhase) *
                    (5 + Math.abs(companion.sloshVel) * 0.25);
                  const py = Math.max(20, Math.min(228, baseY + dx * slope * 0.72 + wave));
                  wavePts.push(`${i === 0 ? 'M' : 'L'} ${px.toFixed(1)} ${py.toFixed(1)}`);
                }
                const waveLine = wavePts.join(' ');
                const liquidFill = `${waveLine} L 248 248 L 0 248 Z`;
                const toggleFunMode = (e: React.MouseEvent) => {
                  e.stopPropagation();
                  setFunMode((m) => (m === 'buddy' ? 'hydro' : 'buddy'));
                };

                return (
                  <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                    <button
                      type="button"
                      onClick={toggleFunMode}
                      title="Tap to switch between Ponyo and Hydro Ball"
                      className="absolute left-1/2 top-[30px] -translate-x-1/2 rounded-full px-3 py-1 font-sans text-[16px] font-bold tracking-wider text-white transition hover:text-white/80 cursor-pointer"
                    >
                      {funMode === 'buddy' ? 'PONYO' : 'HYDRO BALL'}
                    </button>

                    <button
                      type="button"
                      onClick={(e) => {
                        e.stopPropagation();
                        onOrbInteract(funMode);
                      }}
                      title={funMode === 'buddy' ? 'Tap to pet Ponyo!' : 'Tap to splash the liquid!'}
                      className="absolute left-1/2 top-[103px] h-[248px] w-[248px] -translate-x-1/2 overflow-hidden rounded-full border-[3px] transition-colors duration-200 active:scale-[0.98] cursor-pointer"
                      style={{
                        backgroundColor: theme.cardBg,
                        borderColor: moodColor,
                        boxShadow: `0 0 28px ${moodColor}33 inset`,
                      }}
                    >
                      <svg viewBox="0 0 248 248" className="h-full w-full">
                        <defs>
                          <clipPath id="funOrbClip">
                            <circle cx="124" cy="124" r="122" />
                          </clipPath>
                          <radialGradient id="ponyoAura" cx="50%" cy="56%" r="52%">
                            <stop offset="0%" stopColor={moodColor} stopOpacity={companion.mood === 'happy' ? '0.45' : '0.30'} />
                            <stop offset="100%" stopColor={moodColor} stopOpacity="0" />
                          </radialGradient>
                          <linearGradient id="ponyoSkinLid" x1="0" y1="0" x2="0" y2="1">
                            <stop offset="0%" stopColor="#F2CAA6" />
                            <stop offset="100%" stopColor="#F5CAA7" />
                          </linearGradient>
                          <linearGradient id="ponyoSkinMouth" x1="0" y1="0" x2="0" y2="1">
                            <stop offset="0%" stopColor="#F2CAA6" />
                            <stop offset="100%" stopColor="#F5C9A7" />
                          </linearGradient>
                          <linearGradient id="hydroGrad" x1="0" y1="0" x2="0" y2="1">
                            <stop offset="0%" stopColor={moodColor} stopOpacity="0.65" />
                            <stop offset="100%" stopColor={moodColor} stopOpacity="0.22" />
                          </linearGradient>
                        </defs>

                        {funMode === 'buddy' ? (
                          <g clipPath="url(#funOrbClip)">
                            {/* Soft mood-reactive ocean aura & drifting sea bubbles */}
                            <circle cx="124" cy="136" r="118" fill="url(#ponyoAura)" />
                            <circle
                              cx={42 + bx * 0.25}
                              cy={78 + Math.sin(companion.wavePhase * 0.9) * 6}
                              r="5.5"
                              fill="#7DD3FC"
                              fillOpacity="0.28"
                              stroke="#BAE6FD"
                              strokeOpacity="0.45"
                              strokeWidth="1.2"
                            />
                            <circle
                              cx={204 + bx * 0.25}
                              cy={92 + Math.cos(companion.wavePhase * 1.1) * 5}
                              r="4"
                              fill="#7DD3FC"
                              fillOpacity="0.25"
                              stroke="#BAE6FD"
                              strokeOpacity="0.42"
                              strokeWidth="1"
                            />
                            <circle
                              cx={190 + bx * 0.18}
                              cy={52 + Math.sin(companion.wavePhase * 0.7) * 4}
                              r="2.8"
                              fill="#BAE6FD"
                              fillOpacity="0.4"
                            />
                            {companion.petSec > 1.05 && (
                              <circle
                                cx="124"
                                cy="130"
                                r={66 + (1.55 - companion.petSec) * 110}
                                fill="none"
                                stroke="#FB7185"
                                strokeWidth="2.5"
                                strokeOpacity={Math.max(0, (companion.petSec - 1.05) * 1.4)}
                              />
                            )}

                            {/* Authentic Miyazaki Ponyo + Exact-Aligned Dynamic Mood Overlays */}
                            <g
                              transform={`translate(${(124 + bx).toFixed(1)} ${(126 + by).toFixed(1)}) rotate(${tilt}) scale(${sx} ${sy})`}
                              style={{ opacity: companion.mood === 'sleepy' ? 0.88 : 1 }}
                            >
                              <image href={ponyoImg} x="-98" y="-98" width="196" height="196" />

                              {companion.mood === 'sleepy' ? (
                                <g>
                                  <ellipse cx="-14.5" cy="-33.8" rx="7.2" ry="6.8" fill="url(#ponyoSkinLid)" />
                                  <ellipse cx="14.5" cy="-34.3" rx="7.2" ry="6.8" fill="url(#ponyoSkinLid)" />
                                  <path d="M -20 -34.5 Q -14.5 -30.5 -9 -34.5" fill="none" stroke="#432012" strokeWidth="2.2" strokeLinecap="round" />
                                  <path d="M 9 -35 Q 14.5 -31 20 -35" fill="none" stroke="#432012" strokeWidth="2.2" strokeLinecap="round" />
                                  <ellipse cx="0" cy="-16.2" rx="19" ry="7.2" fill="url(#ponyoSkinMouth)" />
                                  <circle cx="0" cy="-16" r="3.2" fill="#FB7185" stroke="#432012" strokeWidth="1.7" />
                                  <circle
                                    cx={4 + gazeX + sleepBubbleR}
                                    cy={-16 + gazeY + sleepBubbleR * 0.55}
                                    r={sleepBubbleR}
                                    fill="#BAE6FD"
                                    fillOpacity="0.68"
                                    stroke="#38BDF8"
                                    strokeWidth="1.8"
                                  />
                                  <circle
                                    cx={4 + gazeX + sleepBubbleR * 0.7}
                                    cy={-16 + gazeY + sleepBubbleR * 0.3}
                                    r={sleepBubbleR * 0.28}
                                    fill="#FFFFFF"
                                    fillOpacity="0.9"
                                  />
                                </g>
                              ) : companion.mood === 'brake' ? (
                                <g>
                                  <ellipse cx="0" cy="-16.2" rx="19" ry="7.2" fill="url(#ponyoSkinMouth)" />
                                  <circle cx="0" cy="-16" r="4.2" fill="#991B1B" stroke="#432012" strokeWidth="1.8" />
                                  <path
                                    d="M -20.5 -44 Q -14.5 -48 -8.5 -44.5 M 8.5 -44.5 Q 14.5 -48 20.5 -44"
                                    fill="none"
                                    stroke="#432012"
                                    strokeWidth="2.0"
                                    strokeLinecap="round"
                                  />
                                  <g transform="translate(66 -66)">
                                    <rect x="-2.8" y="-12" width="5.6" height="16" rx="2.8" fill={COL.red} />
                                    <circle cx="0" cy="9" r="3" fill={COL.red} />
                                  </g>
                                </g>
                              ) : companion.mood === 'cruise' ? (
                                <g>
                                  <path d="M -29 -36 L -24 -34.5 M 24 -34.5 L 29 -36" stroke="#432012" strokeWidth="2.0" strokeLinecap="round" />
                                  <rect x="-24.5" y="-40.5" width="20" height="13" rx="5" fill="#0F172A" stroke="#432012" strokeWidth="1.8" />
                                  <rect x="4.5" y="-40.5" width="20" height="13" rx="5" fill="#0F172A" stroke="#432012" strokeWidth="1.8" />
                                  <path d="M -4.5 -35.5 Q 0 -38.5 4.5 -35.5" fill="none" stroke="#432012" strokeWidth="2.0" strokeLinecap="round" />
                                  <line
                                    x1={-19 + gazeX * 0.5}
                                    y1="-30.5"
                                    x2={-13.5 + gazeX * 0.5}
                                    y2="-38"
                                    stroke="#FFFFFF"
                                    strokeOpacity="0.68"
                                    strokeWidth="2.0"
                                    strokeLinecap="round"
                                  />
                                  <line
                                    x1={10 + gazeX * 0.5}
                                    y1="-30.5"
                                    x2={15.5 + gazeX * 0.5}
                                    y2="-38"
                                    stroke="#FFFFFF"
                                    strokeOpacity="0.68"
                                    strokeWidth="2.0"
                                    strokeLinecap="round"
                                  />
                                </g>
                              ) : companion.mood === 'sport' ? (
                                <g>
                                  <path
                                    d="M -21 -45 L -8.5 -41 M 8.5 -41 L 21 -45"
                                    fill="none"
                                    stroke="#432012"
                                    strokeWidth="2.1"
                                    strokeLinecap="round"
                                  />
                                  <line x1="-90" y1="-34" x2="-74" y2="-34" stroke={COL.amber} strokeWidth="2.4" strokeLinecap="round" opacity="0.85" />
                                  <line x1="74" y1="-34" x2="90" y2="-34" stroke={COL.amber} strokeWidth="2.4" strokeLinecap="round" opacity="0.85" />
                                  <line x1="-86" y1="-24" x2="-75" y2="-24" stroke={COL.amber} strokeWidth="2" strokeLinecap="round" opacity="0.6" />
                                  <line x1="75" y1="-24" x2="86" y2="-24" stroke={COL.amber} strokeWidth="2" strokeLinecap="round" opacity="0.6" />
                                </g>
                              ) : companion.blinking && companion.mood === 'calm' ? (
                                <g>
                                  <ellipse cx="-14.5" cy="-33.8" rx="7.2" ry="6.8" fill="url(#ponyoSkinLid)" />
                                  <ellipse cx="14.5" cy="-34.3" rx="7.2" ry="6.8" fill="url(#ponyoSkinLid)" />
                                  <path d="M -20 -34.5 Q -14.5 -30.5 -9 -34.5" fill="none" stroke="#432012" strokeWidth="2.2" strokeLinecap="round" />
                                  <path d="M 9 -35 Q 14.5 -31 20 -35" fill="none" stroke="#432012" strokeWidth="2.2" strokeLinecap="round" />
                                </g>
                              ) : null}
                            </g>

                            {/* Floating hearts & sparkles when petted / HAPPY */}
                            {companion.mood === 'happy' && (
                              <g opacity={heartOpa}>
                                <path
                                  d="M0 4.5 C0 1.8 -3.5 0 -5.5 2 C-7.5 4 -5.5 7.5 0 11 C5.5 7.5 7.5 4 5.5 2 C3.5 0 0 1.8 0 4.5 Z"
                                  fill="#FB7185"
                                  transform={`translate(${(60 + bx * 0.4).toFixed(1)} ${(82 - petLift).toFixed(1)}) scale(1.15)`}
                                />
                                <path
                                  d="M0 4.5 C0 1.8 -3.5 0 -5.5 2 C-7.5 4 -5.5 7.5 0 11 C5.5 7.5 7.5 4 5.5 2 C3.5 0 0 1.8 0 4.5 Z"
                                  fill="#F472B6"
                                  transform={`translate(${(186 + bx * 0.35).toFixed(1)} ${(68 - petLift * 0.75).toFixed(1)}) scale(0.95) rotate(12)`}
                                />
                                <path
                                  d="M 0 -5 L 1.4 -1.4 L 5 0 L 1.4 1.4 L 0 5 L -1.4 1.4 L -5 0 L -1.4 -1.4 Z"
                                  fill="#FBBF24"
                                  transform={`translate(${(164 + bx * 0.25).toFixed(1)} ${(48 - petLift * 0.55).toFixed(1)})`}
                                />
                              </g>
                            )}

                            {/* Floating zZ when sleepy */}
                            {companion.mood === 'sleepy' && (
                              <text
                                x={124 + bx + 62}
                                y={124 + by - 64 + Math.sin(companion.wavePhase) * 5}
                                fill={COL.amber}
                                fontSize="16"
                                fontWeight="700"
                                fontFamily="monospace"
                              >
                                zZ
                              </text>
                            )}
                          </g>
                        ) : (
                          <g clipPath="url(#funOrbClip)">
                            {/* Sloshing liquid fill */}
                            <path d={liquidFill} fill="url(#hydroGrad)" />
                            {/* Glowing meniscus surface */}
                            <path
                              d={waveLine}
                              fill="none"
                              stroke={moodColor}
                              strokeWidth="4"
                              strokeLinecap="round"
                            />
                            {/* Floating translucent bubbles */}
                            {[0, 1, 2].map((i) => {
                              const ph = companion.wavePhase + i * 2.1;
                              const cx = 124 + companion.x * (24 + i * 10) + (i - 1) * 34;
                              const cy = 162 + i * 14 + Math.sin(ph) * 9 + companion.y * 18;
                              return (
                                <circle
                                  key={i}
                                  cx={cx}
                                  cy={cy}
                                  r={8 - i * 2}
                                  fill={COL.white}
                                  fillOpacity="0.34"
                                />
                              );
                            })}
                          </g>
                        )}

                        {/* Glass dome specular highlight */}
                        <path
                          d="M 52 80 A 92 92 0 0 1 132 30"
                          fill="none"
                          stroke={COL.white}
                          strokeOpacity="0.18"
                          strokeWidth="4"
                          strokeLinecap="round"
                        />
                      </svg>
                    </button>

                    {/* Mood badge (tappable mode switch) */}
                    <button
                      type="button"
                      onClick={toggleFunMode}
                      title="Tap to switch between Ponyo and Hydro Ball"
                      className="absolute bottom-[68px] left-1/2 flex h-[32px] w-[140px] -translate-x-1/2 items-center justify-center rounded-full border-2 font-mono text-[13px] font-bold tracking-wider transition-colors duration-300 cursor-pointer"
                      style={{ backgroundColor: theme.cardBg, borderColor: moodColor, color: moodColor }}
                    >
                      {moodLabel(companion.mood)}
                    </button>
                    <div className="pointer-events-none absolute bottom-[42px] left-0 right-0 text-center font-mono text-[11px] tracking-widest" style={{ color: COL.sec }}>
                      {funMode === 'buddy' ? 'TAP PET - BADGE MODE' : 'TAP SPLASH - BADGE MODE'}
                    </div>
                  </div>
                );
              })()}

              {/* ================= P6: DAILY DRIVING STATS ================= */}
              {(() => {
                const days = drivingStats.days;
                const latestIdx = Math.max(0, days.length - 1);
                const activeIdx = statsSelIdx >= 0 && statsSelIdx <= latestIdx ? statsSelIdx : latestIdx;
                const activeDay = days[activeIdx] ?? {
                  ymd: 0,
                  distanceM: 0,
                  driveSec: 0,
                  maxSpeedX10: 0,
                  trips: 0,
                };
                const week = statsWeekTotals(drivingStats);
                const avgKmh = dayAvgKmh(activeDay);
                const distKm = activeDay.distanceM / 1000;
                const weekKm = Math.round(week.distanceM / 1000);
                const maxVal = Math.max(
                  1,
                  ...days.map((d) => (statsViewTime ? d.driveSec : d.distanceM)),
                );
                const paddedDays = [
                  ...Array.from({ length: Math.max(0, 7 - days.length) }, () => null),
                  ...days,
                ];
                const offset = 7 - days.length;

                const handleResetClick = () => {
                  if (!statsResetArmed) {
                    setStatsResetArmed(true);
                    if (statsResetTimerRef.current) window.clearTimeout(statsResetTimerRef.current);
                    statsResetTimerRef.current = window.setTimeout(() => {
                      setStatsResetArmed(false);
                      statsResetTimerRef.current = null;
                    }, 3000);
                    return;
                  }
                  setStatsResetArmed(false);
                  if (statsResetTimerRef.current) {
                    window.clearTimeout(statsResetTimerRef.current);
                    statsResetTimerRef.current = null;
                  }
                  setStatsSelIdx(-1);
                  onResetTodayStats();
                };

                return (
                  <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                    <div className="pt-[26px] text-center font-sans text-[16px] font-bold tracking-wider text-white">
                      TRIP STATS
                    </div>
                    <div
                      className="mt-[2px] text-center font-mono text-[12px] font-semibold tracking-wider tabular-nums"
                      style={{ color: theme.accent }}
                    >
                      {activeIdx === latestIdx
                        ? `TODAY - ${formatYmdShort(activeDay.ymd)} - ${activeDay.trips} TRIPS`
                        : `${formatYmdShort(activeDay.ymd)} - ${activeDay.trips} TRIPS`}
                    </div>

                    {/* Hero Dual KPI Split */}
                    <div className="mx-auto mt-[14px] flex w-[312px] items-center justify-between px-2">
                      <div className="flex-1 text-left">
                        <div className="font-mono text-[11px] tracking-widest" style={{ color: COL.sec }}>
                          DISTANCE
                        </div>
                        <div className="mt-0.5 font-sans text-[28px] font-extrabold leading-none tracking-tight text-white tabular-nums">
                          {distKm.toFixed(1)}
                          <span className="ml-1 font-mono text-[14px] font-semibold text-[#8E9299]">km</span>
                        </div>
                      </div>
                      <div className="mx-3 h-[44px] w-px bg-white/10" aria-hidden="true" />
                      <div className="flex-1 pl-2 text-left">
                        <div className="font-mono text-[11px] tracking-widest" style={{ color: COL.sec }}>
                          DRIVE TIME
                        </div>
                        <div
                          className="mt-0.5 font-sans text-[28px] font-extrabold leading-none tracking-tight tabular-nums"
                          style={{ color: theme.accent }}
                        >
                          {formatDurationCompact(activeDay.driveSec)}
                        </div>
                      </div>
                    </div>

                    {/* Secondary 3-column summary strip */}
                    <div className="mx-auto mt-[10px] flex w-[320px] items-center justify-between border-y border-white/10 py-1.5 px-2 font-mono text-[12px] tabular-nums text-[#8E9299]">
                      <span>
                        AVG <strong className="text-white font-semibold">{avgKmh > 0.1 ? Math.round(avgKmh) : '--'}</strong>
                      </span>
                      <span aria-hidden="true">-</span>
                      <span>
                        MAX{' '}
                        <strong className="text-white font-semibold">
                          {activeDay.maxSpeedX10 > 0 ? Math.round(activeDay.maxSpeedX10 / 10) : '--'}
                        </strong>
                      </span>
                      <span aria-hidden="true">-</span>
                      <span>
                        7D <strong className="text-white font-semibold">{weekKm} km</strong>
                      </span>
                    </div>

                    {/* 7-Day Activity Histogram */}
                    <div className="mx-auto mt-[12px] flex w-[294px] items-end justify-between px-1">
                      {paddedDays.map((ds, slot) => {
                        const di = slot - offset;
                        if (!ds || di < 0) {
                          return (
                            <div key={slot} className="flex flex-col items-center gap-1.5">
                              <div className="flex h-[106px] w-[26px] items-end rounded-md bg-[#131B29]">
                                <div className="h-[4px] w-full rounded-md bg-[#1E293B]" />
                              </div>
                              <span className="font-mono text-[11px] text-[#8E9299]">--</span>
                            </div>
                          );
                        }
                        const val = statsViewTime ? ds.driveSec : ds.distanceM;
                        const fillPx = val <= 0 ? 4 : Math.max(10, Math.round((val / maxVal) * 102));
                        const isSel = di === activeIdx;
                        const dayText =
                          di === latestIdx
                            ? 'NOW'
                            : ds.ymd > 0
                              ? String(ds.ymd % 100).padStart(2, '0')
                              : `D${di + 1}`;
                        const topLabel = statsViewTime
                          ? `${Math.round(ds.driveSec / 60)}m`
                          : (ds.distanceM / 1000).toFixed(1);

                        return (
                          <button
                            key={slot}
                            type="button"
                            onClick={() => setStatsSelIdx(di)}
                            title={`${formatYmdShort(ds.ymd)}: ${(ds.distanceM / 1000).toFixed(1)} km - ${formatDurationCompact(ds.driveSec)}`}
                            className="group flex flex-col items-center gap-1 cursor-pointer focus:outline-none"
                          >
                            <span
                              className="h-[14px] font-mono text-[10px] font-semibold tabular-nums transition-opacity"
                              style={{
                                color: isSel ? theme.accent : '#8E9299',
                                opacity: isSel ? 1 : 0,
                              }}
                            >
                              {topLabel}
                            </span>
                            <div className="flex h-[102px] w-[26px] items-end rounded-md bg-[#131B29] overflow-hidden ring-1 ring-white/5 group-hover:ring-white/20 transition">
                              <div
                                className="w-full rounded-md transition-all duration-300"
                                style={{
                                  height: `${fillPx}px`,
                                  backgroundColor: isSel ? theme.accent : '#475569',
                                }}
                              />
                            </div>
                            <span
                              className="font-mono text-[11px] font-semibold tabular-nums"
                              style={{ color: isSel ? theme.accent : COL.sec }}
                            >
                              {dayText}
                            </span>
                          </button>
                        );
                      })}
                    </div>

                    {/* Bottom Controls */}
                    <div className="mx-auto mt-[14px] flex w-[252px] items-center justify-center gap-3">
                      <button
                        type="button"
                        onClick={() => setStatsViewTime((v) => !v)}
                        className="h-[34px] w-[118px] rounded-[10px] border bg-[#0D1117] font-mono text-[11px] font-semibold tracking-wider transition hover:brightness-125 cursor-pointer"
                        style={{ borderColor: theme.accent, color: theme.accent }}
                      >
                        {statsViewTime ? 'VIEW: TIME' : 'VIEW: KM'}
                      </button>
                      <button
                        type="button"
                        onClick={handleResetClick}
                        className="h-[34px] w-[118px] rounded-[10px] border bg-[#0D1117] font-mono text-[11px] font-semibold tracking-wider transition hover:brightness-125 cursor-pointer"
                        style={{
                          borderColor: statsResetArmed ? COL.red : COL.sec,
                          color: statsResetArmed ? COL.red : COL.sec,
                        }}
                      >
                        {statsResetArmed ? 'CONFIRM?' : 'RESET DAY'}
                      </button>
                    </div>
                  </div>
                );
              })()}

              {/* ================= P7: OTA UPDATE ================= */}
              <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                <div className="absolute left-0 right-0 top-[28px] text-center font-sans text-[16px] font-bold tracking-wider text-white">
                  OTA UPDATE
                </div>
                <div
                  className="absolute left-0 right-0 top-[52px] text-center font-mono text-[14px]"
                  style={{ color: COL.sec }}
                >
                  v{ota.version} - {ota.slot}
                </div>

                {/* Status badge (168x28, y=74) */}
                <div
                  className="absolute left-1/2 top-[74px] flex h-[28px] w-[168px] -translate-x-1/2 items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold tracking-wider transition-colors duration-300"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: otaStateColor(ota.state, theme.accent),
                    color: otaStateColor(ota.state, theme.accent),
                  }}
                >
                  {otaStateLabel(ota.state)}
                </div>

                {/* Info line (w=296, y=108) */}
                <div
                  className="absolute left-1/2 top-[108px] w-[296px] -translate-x-1/2 truncate text-center font-mono text-[14px]"
                  style={{ color: ota.wifiOn ? theme.accent : COL.sec }}
                >
                  {ota.info || 'Wi-Fi off'}
                </div>

                {/* IP line (w=296, y=128) */}
                <div
                  className="absolute left-1/2 top-[128px] w-[296px] -translate-x-1/2 truncate text-center font-mono text-[14px] tabular-nums"
                  style={{ color: ota.wifiOn && ota.ip ? COL.ok : COL.sec }}
                >
                  {ota.wifiOn && ota.ip ? `IP: ${ota.ip}` : 'IP: --'}
                </div>

                {/* Progress bar (240x16, y=150) */}
                <div
                  className="absolute left-1/2 top-[150px] h-[16px] w-[240px] -translate-x-1/2 overflow-hidden rounded-[8px]"
                  style={{ backgroundColor: theme.track }}
                >
                  <div
                    className="h-full rounded-[9px] transition-all duration-200"
                    style={{
                      width: `${ota.progress}%`,
                      backgroundColor:
                        otaStateColor(ota.state, theme.accent) === COL.sec
                          ? theme.accent
                          : otaStateColor(ota.state, theme.accent),
                    }}
                  />
                </div>
                <div className="absolute left-0 right-0 top-[172px] text-center font-mono text-[16px] font-semibold text-white tabular-nums">
                  {ota.progress}%
                </div>

                {/* Source selector (256x32, y=194) */}
                <button
                  type="button"
                  disabled={ota.active}
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaCycleSource();
                  }}
                  title="Tap to switch OTA download mirror or AUTO fallback"
                  className="absolute left-1/2 top-[194px] flex h-[32px] w-[256px] -translate-x-1/2 items-center justify-center rounded-[12px] border-2 font-sans text-[13px] font-bold tracking-wide transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: ota.active ? COL.sec : theme.accent,
                    color: ota.active ? COL.sec : theme.accent,
                  }}
                >
                  SRC: {otaSourceDisplay(ota.source)}
                </button>

                {/* AP OTA / URL OTA / STOP / CAN LOG buttons (118x36, y=234 & y=276) */}
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaAp();
                  }}
                  className="absolute left-1/2 top-[234px] flex h-[36px] w-[118px] -translate-x-[127px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 cursor-pointer"
                  style={{ backgroundColor: theme.cardBg, borderColor: theme.accent, color: theme.accent }}
                >
                  AP OTA
                </button>
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaUrl();
                  }}
                  className="absolute left-1/2 top-[234px] flex h-[36px] w-[118px] translate-x-[9px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 cursor-pointer"
                  style={{ backgroundColor: theme.cardBg, borderColor: COL.amber, color: COL.amber }}
                >
                  URL OTA
                </button>
                <button
                  type="button"
                  disabled={!ota.active}
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaStop();
                  }}
                  className="absolute left-1/2 top-[276px] flex h-[36px] w-[118px] -translate-x-[127px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: ota.active ? COL.red : COL.sec,
                    color: ota.active ? COL.red : COL.sec,
                  }}
                >
                  STOP
                </button>
                <button
                  type="button"
                  disabled={!canLogActive && ota.active}
                  onClick={(e) => {
                    e.stopPropagation();
                    if (canLogActive) {
                      setCanLogActive(false);
                    } else {
                      setCanLogSeq((s) => (s % 999) + 1);
                      setCanLogFrames(0);
                      setCanLogActive(true);
                    }
                  }}
                  className="absolute left-1/2 top-[276px] flex h-[36px] w-[118px] translate-x-[9px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: canLogActive ? COL.red : ota.active ? COL.sec : COL.amber,
                    color: canLogActive ? COL.red : ota.active ? COL.sec : COL.amber,
                  }}
                >
                  {canLogActive ? 'STOP LOG' : 'CAN LOG'}
                </button>

                <div
                  className="absolute left-0 right-0 top-[316px] text-center font-sans text-[12px] font-bold tracking-wider tabular-nums"
                  style={{
                    color: canLogActive ? COL.red : canLogFilename ? COL.ok : COL.sec,
                  }}
                >
                  {canLogActive
                    ? `REC ${canLogFilename} ${canLogFrames}`
                    : canLogFilename
                      ? `SAVED ${canLogFilename} (${canLogFrames})`
                      : 'TEMP SWC LOG (SD)'}
                </div>

                {/* BLE 5.3 HID Remote Pair / Unpair (y=334, h=32) */}
                {(() => {
                  const pTxt =
                    bleRemoteState === BleRemoteState.PAIRING
                      ? 'PAIRING...'
                      : bleRemoteState === BleRemoteState.SEARCHING
                        ? 'REM SEARCH'
                        : bleRemoteState === BleRemoteState.CONNECTING
                          ? 'REM LINK...'
                          : bleRemoteState === BleRemoteState.READY
                            ? 'REM: READY'
                            : 'BLE PAIR';
                  const pCol =
                    bleRemoteState === BleRemoteState.READY
                      ? COL.ok
                      : bleRemoteState === BleRemoteState.UNPAIRED
                        ? theme.accent
                        : COL.amber;
                  const canClear = bleRemoteState !== BleRemoteState.UNPAIRED;
                  return (
                    <>
                      <button
                        type="button"
                        onClick={(e) => {
                          e.stopPropagation();
                          onBleRemotePair();
                        }}
                        title="Scan & pair nearby BLE 5.3 HID remote (60s)"
                        className="absolute left-1/2 top-[334px] flex h-[32px] w-[146px] -translate-x-[121px] items-center justify-center rounded-[12px] border-2 font-sans text-[13px] font-bold transition active:scale-95 cursor-pointer"
                        style={{ backgroundColor: theme.cardBg, borderColor: pCol, color: pCol }}
                      >
                        {pTxt}
                      </button>
                      <button
                        type="button"
                        disabled={!canClear}
                        onClick={(e) => {
                          e.stopPropagation();
                          onBleRemoteClear();
                        }}
                        title="Clear bonded BLE remote"
                        className="absolute left-1/2 top-[334px] flex h-[32px] w-[86px] translate-x-[33px] items-center justify-center rounded-[12px] border-2 font-sans text-[13px] font-bold transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                        style={{
                          backgroundColor: theme.cardBg,
                          borderColor: canClear ? COL.amber : COL.sec,
                          color: canClear ? COL.amber : COL.sec,
                        }}
                      >
                        UNPAIR
                      </button>
                    </>
                  );
                })()}

                {/* Bottom RTC sync status + live clock (y=372 & y=389, clear above page dots) */}
                {(() => {
                  const rtcOk = ota.timeSynced !== false;
                  const tState = otaResolveTimeSync(
                    rtcOk,
                    Boolean(ota.timeSyncing),
                    ota.timeSyncSrc ?? TimeSyncSrc.NONE,
                  );
                  const synced = otaTimeIsSynced(tState);
                  const d = new Date();
                  const p = (n: number) => String(n).padStart(2, '0');
                  const timeStr = rtcOk
                    ? `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`
                    : '----/--/-- --:--:--';
                  return (
                    <>
                      <div
                        className="absolute left-0 right-0 top-[372px] text-center font-sans text-[12px] font-bold tracking-wider"
                        style={{ color: synced ? COL.ok : COL.amber }}
                      >
                        {otaTimeSyncLabel(tState)}
                      </div>
                      <div
                        className="absolute left-0 right-0 top-[389px] text-center font-mono text-[16px] font-semibold tracking-wide tabular-nums"
                        style={{ color: rtcOk ? COL.white : COL.amber }}
                      >
                        {timeStr}
                      </div>
                    </>
                  );
                })()}
              </div>

              {/* ================= P8: MANUAL SHIFT ADVISOR ================= */}
              {(() => {
                const adv = evalShiftAdvice(t, shiftHintRef.current);
                shiftHintRef.current = adv.hint;
                const flashOn = (Date.now() % 300) < 150;
                const p8Color =
                  adv.hint === KoleosShiftHint.UP_URGENT
                    ? COL.red
                    : adv.hint === KoleosShiftHint.UP
                      ? COL.amber
                      : adv.hint === KoleosShiftHint.DOWN
                        ? COL.info
                        : adv.hint === KoleosShiftHint.HOLD
                          ? COL.ok
                          : theme.accent;
                const bannerBg =
                  adv.hint === KoleosShiftHint.UP_URGENT
                    ? flashOn
                      ? COL.red
                      : '#3B0A0A'
                    : adv.hint === KoleosShiftHint.UP
                      ? '#2B1B05'
                      : adv.hint === KoleosShiftHint.DOWN
                        ? '#082233'
                        : adv.hint === KoleosShiftHint.HOLD
                          ? '#072617'
                          : '#0D1117';
                const bannerBorder =
                  adv.hint === KoleosShiftHint.NONE ? '#1F2937' : p8Color;
                const bannerTextColor =
                  adv.hint === KoleosShiftHint.UP_URGENT && flashOn
                    ? COL.white
                    : adv.hint === KoleosShiftHint.NONE
                      ? COL.sec
                      : p8Color;
                const bannerLabel =
                  adv.hint === KoleosShiftHint.UP_URGENT || adv.hint === KoleosShiftHint.UP
                    ? adv.targetGearNum > 0
                      ? `SHIFT +  M${adv.targetGearNum}`
                      : 'UPSHIFT +'
                    : adv.hint === KoleosShiftHint.DOWN
                      ? adv.targetGearNum > 0
                        ? `SHIFT -  M${adv.targetGearNum}`
                        : 'DOWNSHIFT -'
                      : adv.hint === KoleosShiftHint.HOLD
                        ? 'OPTIMAL BAND'
                        : 'SHIFT TO M';
                const modeTag =
                  adv.mode === KoleosShiftMode.CVT_PROT
                    ? 'CVT HOT'
                    : adv.mode === KoleosShiftMode.ENG_BRAKE
                      ? 'ENG BRK'
                      : adv.mode === KoleosShiftMode.POWER
                        ? 'PWR'
                        : adv.mode === KoleosShiftMode.NORM
                          ? 'NORM'
                          : 'ECO';
                const bandColor =
                  adv.hint === KoleosShiftHint.NONE
                    ? COL.sec
                    : adv.mode === KoleosShiftMode.CVT_PROT
                      ? COL.red
                      : adv.mode === KoleosShiftMode.ENG_BRAKE
                        ? COL.info
                        : adv.mode === KoleosShiftMode.POWER
                          ? COL.amber
                          : COL.sec;
                const bandHint =
                  adv.hint === KoleosShiftHint.NONE
                    ? 'AUTO SHIFT ADVISOR'
                    : adv.mode === KoleosShiftMode.CVT_PROT
                      ? `${modeTag} | UP ${Math.round(adv.upRpm)}`
                      : adv.mode === KoleosShiftMode.ENG_BRAKE
                        ? `${modeTag} | HOLD <= ${Math.round(adv.upRpm)}`
                        : adv.currentGearNum >= 7
                          ? `${modeTag} | TOP  DN ${Math.round(adv.downRpm)}`
                          : adv.currentGearNum === 1
                            ? `${modeTag} | UP ${Math.round(adv.upRpm)}  1ST`
                            : adv.currentGearNum >= 2
                              ? `${modeTag} | UP ${Math.round(adv.upRpm)}  DN ${Math.round(adv.downRpm)}`
                              : `${modeTag} | UP ${Math.round(adv.upRpm)} RPM`;
                const refHint =
                  adv.hint === KoleosShiftHint.NONE
                    ? 'M5R 2.0L | JF016E'
                    : adv.currentGearNum >= 7
                      ? `REF ${adv.refSpdMinKmh}+ km/h${adv.tccLockedEst ? '  TCC' : ''}`
                      : adv.currentGearNum >= 1
                        ? `REF ${adv.refSpdMinKmh}-${adv.refSpdMaxKmh} km/h${adv.tccLockedEst ? '  TCC' : ''}`
                        : adv.tccLockedEst
                          ? 'TCC LOCKED'
                          : 'TCC SLIP';
                const refColor =
                  adv.hint !== KoleosShiftHint.NONE && adv.tccLockedEst ? COL.ok : COL.sec;
                const showArrow =
                  adv.hint === KoleosShiftHint.UP ||
                  adv.hint === KoleosShiftHint.UP_URGENT ||
                  adv.hint === KoleosShiftHint.DOWN;
                const isDown = adv.hint === KoleosShiftHint.DOWN;

                return (
                  <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                    <svg className="pointer-events-none absolute inset-0" width="466" height="466" viewBox="0 0 466 466">
                      <path
                        d={describeArc(233, 233, 208, 135, 270)}
                        fill="none"
                        stroke={theme.track}
                        strokeWidth={16}
                        strokeLinecap="round"
                      />
                      {rpmFraction > 0.005 && (
                        <path
                          d={describeArc(233, 233, 208, 135, rpmFraction * 270)}
                          fill="none"
                          stroke={p8Color}
                          strokeWidth={16}
                          strokeLinecap="round"
                          style={{ filter: `drop-shadow(0 0 7px ${p8Color}66)` }}
                        />
                      )}
                    </svg>

                    <div
                      className="absolute left-0 right-0 top-[44px] text-center font-sans text-[18px] font-bold tracking-wider"
                      style={{ color: COL.sec }}
                    >
                      MANUAL SHIFT
                    </div>

                    {/* Shift Prompt Banner */}
                    <div
                      className="absolute left-1/2 top-[74px] flex h-[54px] w-[232px] -translate-x-1/2 items-center justify-between rounded-[16px] border-2 px-4 transition-colors duration-100"
                      style={{
                        backgroundColor: bannerBg,
                        borderColor: bannerBorder,
                        boxShadow:
                          adv.hint !== KoleosShiftHint.NONE && adv.hint !== KoleosShiftHint.HOLD
                            ? `0 0 18px ${p8Color}44`
                            : 'none',
                      }}
                    >
                      <svg width="18" height="18" viewBox="0 0 18 18" className={showArrow ? 'opacity-100' : 'opacity-0'}>
                        <polygon
                          points={isDown ? '9,16 1,3 17,3' : '9,2 1,15 17,15'}
                          fill={bannerTextColor}
                        />
                      </svg>
                      <span
                        className="font-sans text-[17px] font-extrabold tracking-wider"
                        style={{ color: bannerTextColor }}
                      >
                        {bannerLabel}
                      </span>
                      <svg width="18" height="18" viewBox="0 0 18 18" className={showArrow ? 'opacity-100' : 'opacity-0'}>
                        <polygon
                          points={isDown ? '9,16 1,3 17,3' : '9,2 1,15 17,15'}
                          fill={bannerTextColor}
                        />
                      </svg>
                    </div>

                    {/* Hero Current Gear Card */}
                    <div
                      className="absolute left-1/2 top-[144px] flex h-[84px] w-[134px] -translate-x-1/2 items-center justify-center rounded-[18px] border-[3px] transition-colors duration-150"
                      style={{
                        backgroundColor: theme.cardBg,
                        borderColor: p8Color,
                        boxShadow: `0 0 20px ${p8Color}33`,
                      }}
                    >
                      <span className="font-sans text-[48px] font-extrabold leading-none text-white">
                        {t.gearValid ? gearLabel(t.gear) : '-'}
                      </span>
                    </div>

                    {/* Speed & Torque Split */}
                    <div className="absolute left-1/2 top-[248px] flex w-[296px] -translate-x-1/2 items-center justify-between">
                      <div className="w-[136px] text-center">
                        <div className="font-sans text-[32px] font-bold leading-none text-white tabular-nums">
                          {t.speedKmh.valid ? Math.round(t.speedKmh.value) : '--'}
                        </div>
                        <div className="mt-1 font-sans text-[13px] font-semibold tracking-wider" style={{ color: COL.sec }}>
                          SPEED km/h
                        </div>
                      </div>
                      <div className="h-[46px] w-[2px]" style={{ backgroundColor: theme.track }} />
                      <div className="w-[136px] text-center">
                        <div
                          className="font-sans text-[32px] font-bold leading-none tabular-nums"
                          style={{ color: theme.accent }}
                        >
                          {t.torqueNm.valid ? Math.round(t.torqueNm.value) : '--'}
                        </div>
                        <div className="mt-1 font-sans text-[13px] font-semibold tracking-wider" style={{ color: COL.sec }}>
                          TORQUE Nm
                        </div>
                      </div>
                    </div>

                    {/* Bottom RPM & Dynamic Band Hint */}
                    <div
                      className="absolute left-0 right-0 top-[326px] text-center font-sans text-[24px] font-bold tabular-nums"
                      style={{ color: p8Color }}
                    >
                      {t.rpm.valid ? `${Math.round(t.rpm.value)} RPM` : '-- RPM'}
                    </div>
                    <div
                      className="absolute left-0 right-0 top-[358px] text-center font-mono text-[13px] font-semibold tracking-wider tabular-nums"
                      style={{ color: bandColor }}
                    >
                      {bandHint}
                    </div>
                    <div
                      className="absolute left-0 right-0 top-[380px] text-center font-mono text-[13px] font-semibold tracking-wider tabular-nums"
                      style={{ color: refColor }}
                    >
                      {refHint}
                    </div>
                  </div>
                );
              })()}
            </div>

            {/* Bottom page indicator dots (8 pages) */}
            <div className="pointer-events-none absolute bottom-[14px] left-1/2 flex -translate-x-1/2 gap-[6px]">
              {[0, 1, 2, 3, 4, 5, 6, 7].map((i) => (
                <span
                  key={i}
                  className="h-[8px] w-[8px] rounded-full transition-colors duration-300"
                  style={{
                    backgroundColor: i === page ? theme.accent : COL.sec,
                    opacity: i === page ? 1 : 0.45,
                  }}
                />
              ))}
            </div>

            {/* Shutdown Summary overlay (koleos_fsm SUMMARY state) */}
            {fsm.showSummary && (
              <div className="absolute inset-0 flex items-center justify-center bg-black/95">
                <div className="flex h-[196px] w-[290px] flex-col items-center justify-center gap-3 rounded-2xl border border-[#1E293B] bg-[#0D1117]/90">
                  <div className="font-sans text-[17px] font-bold tracking-wider text-white">
                    SHUTDOWN SUMMARY
                  </div>
                  <div className="font-mono text-[15px] tabular-nums" style={{ color: theme.accent }}>
                    {t.maxCoolantValid ? `MAX COOLANT  ${Math.round(t.maxCoolantC)}°C` : 'MAX COOLANT  --'}
                  </div>
                  <div className="font-mono text-[15px] tabular-nums" style={{ color: theme.accent }}>
                    {t.maxCvtValid ? `MAX CVT  ${Math.round(t.maxCvtC)}°C` : 'MAX CVT  --'}
                  </div>
                  <div className="font-mono text-[15px] tabular-nums" style={{ color: theme.accent }}>
                    {t.tripVoltageValid ? `BATT  ${t.tripVoltageV.toFixed(1)}V` : 'BATT  --'}
                  </div>
                </div>
              </div>
            )}

            {/* Overspeed pulsing red edge warning (>122 km/h on, <120 km/h off) */}
            {showOverspeedFlash && (
              <div
                aria-hidden="true"
                className="overspeed-edge-flash pointer-events-none absolute inset-0 z-20 rounded-full"
              />
            )}

            {/* Stepless light sensor + dimmer brightness dim overlay */}
            {nightDimOpacity > 0.005 && (
              <div
                className="pointer-events-none absolute inset-0 bg-black"
                style={{ opacity: nightDimOpacity }}
              />
            )}

            {/* Shutdown Renault Nouvel'R fade-out animation & Sleep black screen */}
            {shutdownAnim && (
              <div
                className="pointer-events-none absolute inset-0 z-30 flex flex-col items-center justify-center"
                style={{ backgroundColor: `rgba(0, 0, 0, ${shutdownAnim.bgOpa})` }}
              >
                <svg viewBox="0 0 466 466" className="h-full w-full">
                  <g
                    transform={`translate(233 209) scale(${(5.4 * (shutdownAnim.scalePct / 100)).toFixed(3)}) translate(-12 -12)`}
                    opacity={shutdownAnim.logoOpa}
                  >
                    <path d={NOUVEL_R_PATH} fill="#D8DFEA" />
                  </g>
                  <text
                    x="233"
                    y="324"
                    textAnchor="middle"
                    fill={COL.white}
                    fillOpacity={shutdownAnim.logoOpa}
                    fontSize="28"
                    fontWeight="800"
                    letterSpacing="4"
                    fontFamily="sans-serif"
                  >
                    KOLEOS II
                  </text>
                  <text
                    x="233"
                    y="350"
                    textAnchor="middle"
                    fill={theme.accent}
                    fillOpacity={shutdownAnim.logoOpa}
                    fontSize="14"
                    fontWeight="600"
                    letterSpacing="3"
                    fontFamily="monospace"
                  >
                    GOODBYE
                  </text>
                </svg>
              </div>
            )}

            {/* 3.0s Renault Nouvel'R Boot Welcome Animation overlay (tap to skip) */}
            {bootAnim.active && (() => {
              const logoScale = 5.4 * (bootAnim.scalePct / 100);
              const glintX = 12 + bootAnim.glintPos * 12;
              return (
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    onBootSkip();
                  }}
                  aria-label="Skip boot animation"
                  className="absolute inset-0 z-30 flex flex-col items-center justify-center bg-black cursor-pointer"
                  style={{ opacity: bootAnim.overlayOpa }}
                >
                  <svg viewBox="0 0 466 466" className="h-full w-full">
                    <defs>
                      <clipPath id="nouvelRClip">
                        <path d={NOUVEL_R_PATH} />
                      </clipPath>
                      <linearGradient id="nouvelRSheen" x1="0" y1="0" x2="1" y2="0.35">
                        <stop offset="0%" stopColor="#FFFFFF" stopOpacity="0" />
                        <stop offset="50%" stopColor="#FFFFFF" stopOpacity="0.95" />
                        <stop offset="100%" stopColor="#FFFFFF" stopOpacity="0" />
                      </linearGradient>
                    </defs>
                    {/* Outer charging ring */}
                    <circle
                      cx="233"
                      cy="233"
                      r="159"
                      fill="none"
                      stroke={theme.track}
                      strokeWidth="8"
                    />
                    <path
                      d={describeArc(233, 233, 159, -90, Math.max(1, (bootAnim.ringPct / 100) * 359.9))}
                      fill="none"
                      stroke={theme.accent}
                      strokeWidth="8"
                      strokeLinecap="round"
                    />
                    {/* Official 2021 Renault Nouvel'R flat interlocking diamond emblem */}
                    <g transform={`translate(233 209) scale(${logoScale.toFixed(3)}) translate(-12 -12)`}>
                      <path d={NOUVEL_R_PATH} fill="#D8DFEA" />
                      {bootAnim.glintPos > -0.95 && bootAnim.glintPos < 0.95 && (
                        <g clipPath="url(#nouvelRClip)">
                          <polygon
                            points={`${glintX - 4.5},26 ${glintX + 1.5},-2 ${glintX + 7.5},-2 ${glintX + 1.5},26`}
                            fill="url(#nouvelRSheen)"
                          />
                        </g>
                      )}
                    </g>
                    {/* Wordmark */}
                    <text
                      x="233"
                      y="324"
                      textAnchor="middle"
                      fill={COL.white}
                      fillOpacity={bootAnim.textOpa}
                      fontSize="28"
                      fontWeight="800"
                      letterSpacing="4"
                      fontFamily="sans-serif"
                    >
                      KOLEOS II
                    </text>
                    <text
                      x="233"
                      y="350"
                      textAnchor="middle"
                      fill={theme.accent}
                      fillOpacity={bootAnim.textOpa}
                      fontSize="14"
                      fontWeight="600"
                      letterSpacing="3"
                      fontFamily="monospace"
                    >
                      CMF1 - 2.0L
                    </text>
                  </svg>
                </button>
              );
            })()}

            {/* BLE Traffic-Light non-preemptive wait pill (red > 5s) */}
            {!trafficLight.preempt &&
              trafficLight.phase === TrafficLightPhase.WAIT &&
              !trafficLight.suppressed && (
                <div
                  className="pointer-events-none absolute top-[14px] left-1/2 z-40 flex h-[30px] min-w-[118px] -translate-x-1/2 items-center justify-center rounded-full border-2 border-[#FF3B30] bg-[#3B0A0A]/90 px-3 font-mono text-[14px] font-bold tracking-wider text-white shadow-lg"
                >
                  RED {trafficLight.remainingSec}s
                </div>
              )}

            {/* BLE Traffic-Light highest-Z-order preemption overlay (red <= 5s flash / green 1s GO) */}
            {trafficLight.preempt && (
              <button
                type="button"
                onClick={onTrafficLightDismiss}
                title="Tap to dismiss traffic light alert"
                aria-label={
                  trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                    ? 'Green light GO'
                    : `Red light countdown ${trafficLight.remainingSec}`
                }
                className="absolute inset-0 z-50 flex flex-col items-center justify-center rounded-full cursor-pointer select-none border-[12px] transition-colors duration-75"
                style={
                  trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                    ? {
                        backgroundColor: '#0F7A43',
                        borderColor: '#18D97A',
                      }
                    : {
                        backgroundColor: trafficLight.flashOn ? '#DC2626' : '#3B0A0A',
                        borderColor: trafficLight.flashOn ? '#FF9999' : '#991B1B',
                      }
                }
              >
                <span className="font-mono text-[22px] font-bold tracking-[0.18em] text-white">
                  {trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN ? 'GREEN LIGHT' : 'RED LIGHT'}
                </span>
                <span
                  className="my-2 font-mono font-extrabold leading-none text-white tabular-nums"
                  style={{
                    fontSize:
                      trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN ? '96px' : '148px',
                  }}
                >
                  {trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                    ? 'GO'
                    : trafficLight.remainingSec}
                </span>
                <span className="font-mono text-[16px] font-semibold tracking-[0.14em] text-white/95">
                  {trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                    ? 'SAFE TO PROCEED'
                    : 'WAIT - GET READY'}
                </span>
              </button>
            )}
          </div>
        </div>
      </div>

      {/* Subtle page switcher underneath bezel */}
      <div className="mt-2.5 flex flex-wrap items-center justify-center gap-1.5 lg:mt-5">
        {['P1 MAIN', 'P2 TPMS', 'P3 PWR', 'P4 G', 'P5 FUN', 'P6 TRIP', 'P7 OTA', 'P8 SHIFT'].map((label, i) => (
          <button
            key={label}
            type="button"
            onClick={() => onPageChange(i)}
            className="rounded-lg px-2 py-1.5 font-mono text-[11px] font-semibold tracking-wider transition cursor-pointer ring-1"
            style={
              page === i
                ? {
                    backgroundColor: `${theme.accent}24`,
                    color: theme.accent,
                    borderColor: `${theme.accent}80`,
                    boxShadow: `0 0 0 1px ${theme.accent}80`,
                  }
                : {
                    backgroundColor: '#0D1117',
                    color: '#8E9299',
                    borderColor: 'rgba(255,255,255,0.06)',
                  }
            }
          >
            {label}
          </button>
        ))}
      </div>
    </div>
  );
}
