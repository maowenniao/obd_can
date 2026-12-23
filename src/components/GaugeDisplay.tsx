import React, { useRef } from 'react';
import {
  Axp2101Battery,
  axp2101DisplayLevel,
  axp2101FormatP1Footer,
  axp2101FormatP3Dev,
  Axp2101Level,
} from '../firmware/axp2101';
import { KoleosFsm, FsmState } from '../firmware/fsm';
import { FuelView } from '../firmware/fuel';
import { imuClampG, imuTotalG, KOLEOS_IMU_DIAL_MAX_G } from '../firmware/imu';
import { OtaSnapshot, otaSourceDisplay, OtaState, otaStateLabel } from '../firmware/ota';
import {
  gearLabel,
  KOLEOS_TIRE_FL,
  KOLEOS_TIRE_FR,
  KOLEOS_TIRE_RL,
  KOLEOS_TIRE_RR,
  KOLEOS_TPMS_OFFLINE_RAW,
  VehicleTelemetry,
} from '../firmware/protocol';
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

const CVT_ALERT_C = 105.0;
const COOLANT_WARN_C = 98.0;
const COOLANT_CRIT_C = 105.0;
const TPMS_LOW_BAR = 2.0;
const TPMS_HIGH_BAR = 3.0;
const TPMS_HOT_C = 75.0;
const FUEL_AMBER_PCT = 18.0;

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

function rpmArcColorForSpeed(kmh: number, theme: ResolvedTheme): string {
  if (!Number.isFinite(kmh) || kmh <= 0) return `rgb(${theme.spdLow[0]}, ${theme.spdLow[1]}, ${theme.spdLow[2]})`;
  if (kmh >= 160) return `rgb(${theme.spdRed[0]}, ${theme.spdRed[1]}, ${theme.spdRed[2]})`;
  if (kmh < 80) return mixRgb(theme.spdLow, theme.spdMid, kmh / 80);
  if (kmh < 120) return mixRgb(theme.spdMid, theme.spdHigh, (kmh - 80) / 40);
  return mixRgb(theme.spdHigh, theme.spdRed, (kmh - 120) / 40);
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
}: GaugeDisplayProps) {
  const pointerStartRef = useRef<{ x: number; y: number } | null>(null);
  const lastTapRef = useRef<number>(0);
  const longPressTimerRef = useRef<number | null>(null);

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
        onPageChange(Math.min(4, page + 1));
      } else {
        onPageChange(Math.max(0, page - 1));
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

  // --- P1 computed values ---
  const rpmVal = t.rpm.valid ? Math.max(0, Math.min(6500, t.rpm.value)) : 0;
  const spdVal = t.speedKmh.valid ? t.speedKmh.value : 0;
  const rpmFraction = rpmVal / 6500;
  const rpmColor = rpmArcColorForSpeed(spdVal, theme);
  const eco = !t.accelPct.valid || t.accelPct.value < 40.0;
  const statusText = isDemoMode
    ? eco
      ? 'ECO  DEMO'
      : 'DEMO MODE'
    : !canAlive
      ? 'NO LINK'
      : eco
        ? 'ECO  OBD'
        : 'OBD OK';
  const statusColor = isDemoMode ? COL.amber : !canAlive ? COL.red : COL.ok;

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
  const pitchDeg = t.imuValid ? Math.max(-20, Math.min(30, t.lonG * 18)) : 0;
  const rollDeg = t.imuValid ? Math.max(-25, Math.min(25, t.latG * 22)) : 0;
  const crossDx = Math.max(-28, Math.min(28, rollDeg * 1.6));
  const crossDy = Math.max(-28, Math.min(28, pitchDeg * 1.6));

  // --- P4 G-Meter ---
  const [cLat, cLon] = imuClampG(t.latG, t.lonG, KOLEOS_IMU_DIAL_MAX_G);
  const gmRadius = 112;
  const ballX = (cLat / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
  const ballY = (-cLon / KOLEOS_IMU_DIAL_MAX_G) * gmRadius;
  const ballColor = gBallColor(t.totalG, theme.accent);

  const fadeOverlayOpacity =
    fsm.fadeActive || fsm.state === FsmState.SLEEP ? (100 - fsm.fadePct) / 100 : 0;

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

            {/* Sliding 5-page tileview */}
            <div
              className="flex h-[466px] w-[2330px] transition-transform duration-300 ease-out"
              style={{ transform: `translateX(-${page * 466}px)` }}
            >
              {/* ================= P1: MAIN (4 distinct Styles x 5 independent colors) ================= */}
              {(() => {
                const skin = theme.skin;
                const isEco = skin === 0;
                const isNormal = skin === 2;
                const isDynamic = skin === 3;
                const pedalPct = t.accelPct.valid ? Math.max(0, Math.min(100, t.accelPct.value)) : 0;
                const torqueLabel = t.torqueNm.valid ? `${Math.round(t.torqueNm.value)}Nm` : '--Nm';

                // Arc geometry per Style (replaces fixed single layout)
                const rpmStart = isEco ? 150 : isNormal ? 130 : isDynamic ? 125 : 135;
                const rpmSweep = isEco ? 240 : isNormal ? 280 : isDynamic ? 290 : 270;
                const rpmWidth = isEco ? 10 : isNormal ? 14 : isDynamic ? 30 : 22;

                const fuelStart = isEco ? 40 : isDynamic ? 62 : 55;
                const fuelSweep = isEco ? 100 : isDynamic ? 56 : 70;
                const fuelWidth = isEco ? 18 : isNormal ? 10 : isDynamic ? 8 : 12;

                // Positions per Style (verified non-overlapping on 466x466 circle)
                const statusTop = isEco ? 64 : isNormal ? 66 : isDynamic ? 68 : 78;
                const speedTop = isEco ? 114 : isNormal ? 124 : isDynamic ? 102 : 116;
                const unitTop = isEco ? 236 : isNormal ? 248 : isDynamic ? 222 : 242;
                const gearClass = isEco
                  ? 'top-[264px] h-[48px] w-[80px] rounded-[14px] border-2'
                  : isNormal
                    ? 'top-[280px] h-[50px] w-[96px] rounded-[25px] border-2'
                    : isDynamic
                      ? 'top-[248px] h-[48px] w-[88px] rounded-[8px] border-[3px]'
                      : 'top-[274px] h-[58px] w-[88px] rounded-[12px] border-2';
                const coolPos = isEco
                  ? 'bottom-[114px] left-[58px] w-[98px]'
                  : isNormal
                    ? 'bottom-[134px] left-[62px] w-[108px]'
                    : isDynamic
                      ? 'bottom-[116px] left-[82px] w-[96px]'
                      : 'bottom-[141px] left-[62px] w-[108px]';
                const fuelPos = isEco
                  ? 'bottom-[114px] right-[58px] w-[98px]'
                  : isNormal
                    ? 'bottom-[134px] right-[62px] w-[108px]'
                    : isDynamic
                      ? 'bottom-[116px] right-[82px] w-[96px]'
                      : 'bottom-[141px] right-[62px] w-[108px]';
                const footerBottom = isEco ? 78 : isNormal ? 94 : isDynamic ? 84 : 96;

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

                      {/* Fuel track & indicator */}
                      <path
                        d={describeArc(233, 233, 186, fuelStart, fuelSweep)}
                        fill="none"
                        stroke={theme.fuelBg}
                        strokeWidth={fuelWidth}
                        strokeLinecap="round"
                      />
                      {fuelPct > 0.5 && (
                        <path
                          d={describeArc(233, 233, 186, fuelStart, (fuelPct / 100) * fuelSweep)}
                          fill="none"
                          stroke={fuelColor}
                          strokeWidth={fuelWidth}
                          strokeLinecap="round"
                        />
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
                        style={{ top: isEco ? 90 : 93 }}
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
                      className="absolute left-0 right-0 text-center font-sans text-[128px] font-bold leading-none tracking-tight text-white tabular-nums transition-all duration-200"
                      style={{ top: speedTop }}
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

                    {/* Style 1 ECO: horizontal eco throttle bar neatly between COOLANT and FUEL */}
                    {isEco && (
                      <div
                        className="absolute left-1/2 top-[324px] h-[8px] w-[124px] -translate-x-1/2 overflow-hidden rounded-full"
                        style={{ backgroundColor: theme.track }}
                      >
                        <div
                          className="h-full rounded-full transition-all duration-100"
                          style={{
                            width: `${pedalPct}%`,
                            backgroundColor: pedalPct >= 45 ? COL.amber : theme.accent,
                          }}
                        />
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

                {/* Tappable CVT warning badge */}
                {cvtAlert && (
                  <button
                    type="button"
                    onClick={(e) => {
                      e.stopPropagation();
                      onPageChange(2);
                    }}
                    className="absolute right-[92px] top-[108px] flex h-[28px] w-[64px] items-center justify-center rounded-full text-[13px] font-extrabold text-black shadow-lg animate-pulse cursor-pointer"
                    style={{ backgroundColor: COL.amber }}
                    title="CVT oil over threshold — tap to open P3"
                  >
                    CVT
                  </button>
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

                {/* CVT card (x=240, y=300, 168x78 — CVT temp only per koleos_ui.c) */}
                <div
                  className="absolute left-[240px] top-[300px] flex h-[78px] w-[168px] flex-col items-center justify-center rounded-[14px] border-2 px-2 transition-colors duration-300"
                  style={{ backgroundColor: theme.cardBg, borderColor: theme.accent }}
                >
                  <div
                    className="font-mono text-[16px] font-bold tabular-nums"
                    style={{
                      color: t.cvtOilC.valid && t.cvtOilC.value >= CVT_ALERT_C ? COL.red : COL.ok,
                    }}
                  >
                    {t.cvtOilC.valid ? `CVT ${Math.round(t.cvtOilC.value)}°C` : 'CVT --°C'}
                  </div>
                </div>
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

              {/* ================= P5: OTA UPDATE ================= */}
              <div className="relative h-[466px] w-[466px] shrink-0 bg-black">
                <div className="absolute left-0 right-0 top-[28px] text-center font-sans text-[16px] font-bold tracking-wider text-white">
                  OTA UPDATE
                </div>
                <div
                  className="absolute left-0 right-0 top-[52px] text-center font-mono text-[14px]"
                  style={{ color: COL.sec }}
                >
                  v{ota.version} · {ota.slot}
                </div>

                {/* Status badge (168x30, y=78) */}
                <div
                  className="absolute left-1/2 top-[78px] flex h-[30px] w-[168px] -translate-x-1/2 items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold tracking-wider transition-colors duration-300"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: otaStateColor(ota.state, theme.accent),
                    color: otaStateColor(ota.state, theme.accent),
                  }}
                >
                  {otaStateLabel(ota.state)}
                </div>

                {/* Info line (w=296, y=118) */}
                <div
                  className="absolute left-1/2 top-[118px] w-[296px] -translate-x-1/2 truncate text-center font-mono text-[14px]"
                  style={{ color: ota.wifiOn ? theme.accent : COL.sec }}
                >
                  {ota.info || 'Wi-Fi off'}
                </div>

                {/* Progress bar (240x18, y=148) */}
                <div
                  className="absolute left-1/2 top-[148px] h-[18px] w-[240px] -translate-x-1/2 overflow-hidden rounded-[9px]"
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

                {/* Source selector (256x36, y=204) */}
                <button
                  type="button"
                  disabled={ota.active}
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaCycleSource();
                  }}
                  title="Tap to switch OTA download mirror or AUTO fallback"
                  className="absolute left-1/2 top-[204px] flex h-[36px] w-[256px] -translate-x-1/2 items-center justify-center rounded-[12px] border-2 font-sans text-[13px] font-bold tracking-wide transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: ota.active ? COL.sec : theme.accent,
                    color: ota.active ? COL.sec : theme.accent,
                  }}
                >
                  SRC: {otaSourceDisplay(ota.source)}
                </button>

                {/* AP OTA / URL OTA / STOP buttons (118x40, y=252 & y=304) */}
                <button
                  type="button"
                  onClick={(e) => {
                    e.stopPropagation();
                    onOtaAp();
                  }}
                  className="absolute left-1/2 top-[252px] flex h-[40px] w-[118px] -translate-x-[127px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 cursor-pointer"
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
                  className="absolute left-1/2 top-[252px] flex h-[40px] w-[118px] translate-x-[9px] items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 cursor-pointer"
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
                  className="absolute left-1/2 top-[304px] flex h-[40px] w-[118px] -translate-x-1/2 items-center justify-center rounded-[14px] border-2 font-sans text-[14px] font-bold transition active:scale-95 disabled:opacity-45 disabled:cursor-not-allowed cursor-pointer"
                  style={{
                    backgroundColor: theme.cardBg,
                    borderColor: ota.active ? COL.red : COL.sec,
                    color: ota.active ? COL.red : COL.sec,
                  }}
                >
                  STOP
                </button>
              </div>
            </div>

            {/* Bottom page indicator dots */}
            <div className="pointer-events-none absolute bottom-[14px] left-1/2 flex -translate-x-1/2 gap-[8px]">
              {[0, 1, 2, 3, 4].map((i) => (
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

            {/* Stepless light sensor + dimmer brightness dim overlay */}
            {nightDimOpacity > 0.005 && (
              <div
                className="pointer-events-none absolute inset-0 bg-black"
                style={{ opacity: nightDimOpacity }}
              />
            )}

            {/* Sleep fade-to-black overlay */}
            {fadeOverlayOpacity > 0 && (
              <div
                className="pointer-events-none absolute inset-0 bg-black"
                style={{ opacity: fadeOverlayOpacity }}
              />
            )}
          </div>
        </div>
      </div>

      {/* Subtle page switcher underneath bezel */}
      <div className="mt-2.5 flex items-center gap-1.5 lg:mt-5">
        {['P1 MAIN', 'P2 TPMS', 'P3 PWR', 'P4 G', 'P5 OTA'].map((label, i) => (
          <button
            key={label}
            type="button"
            onClick={() => onPageChange(i)}
            className="rounded-lg px-2.5 py-1.5 font-mono text-[11px] font-semibold tracking-wider transition cursor-pointer ring-1"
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
