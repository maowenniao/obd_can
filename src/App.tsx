import { useCallback, useEffect, useRef, useState } from 'react';
import { BenchPanel, FrameLogEntry, ManualState, SimMode, ThemeOverrideState } from './components/BenchPanel';
import { GaugeDisplay, TrailPoint } from './components/GaugeDisplay';
import {
  AXP2101_CHG_CHARGING,
  AXP2101_STATUS1_BAT_PRESENT,
  AXP2101_STATUS1_VBUS_GOOD,
  axp2101ChoosePowerPolicy,
  axp2101DecodeBattery,
  axp2101PolicyAllowsCharging,
  Axp2101PowerPolicy,
} from './firmware/axp2101';
import {
  createCompanion,
  evalBootAnim,
  FunMode,
  KOLEOS_BOOT_DURATION_MS,
  petCompanion,
  splashCompanion,
  stepCompanion,
} from './firmware/companion';
import { demoFill } from './firmware/demo';
import { createFsm, fsmOnCan, fsmTick, FsmState } from './firmware/fsm';
import { createFuelFilter, fuelPush, fuelTick, fuelView } from './firmware/fuel';
import {
  createImuFilter,
  imuFilterPushVehicle,
  imuFilterResetPeaks,
  imuFilterTare,
} from './firmware/imu';
import {
  DEFAULT_OTA_URL,
  OtaSource,
  otaBuildCandidates,
  otaSourceNext,
  otaSsidValid,
  otaStateInhibitsSleep,
  otaUrlHost,
  OtaSnapshot,
  OtaState,
  TimeSyncSrc,
} from './firmware/ota';
import {
  createAutoPageState,
  createVehicleTelemetry,
  decodePassive,
  formatHexBytes,
  KOLEOS_ID_BCM_STATUS_R1,
  KOLEOS_ID_CLUSTER_R4,
  KOLEOS_ID_DRIVE_MODE,
  KOLEOS_ID_FUEL,
  KOLEOS_ID_MM_MMI_R1,
  KOLEOS_ID_USER_PREF_R2,
  KoleosGear,
  evalShiftAdvice,
  KoleosShiftHint,
  KOLEOS_TIRE_RL,
  KOLEOS_TPMS_OFFLINE_RAW,
  KoleosUdsStatus,
  noteTelemetryRx,
  parseHexBytes,
  stepAutoPage,
  udsApplyPayload,
  udsParseReadResponse,
  updateTripMax,
  VehicleTelemetry,
} from './firmware/protocol';
import {
  applyTrafficLightPacket,
  BleRemoteActionType,
  BleRemoteState,
  clearTrafficLightState,
  createTrafficLightState,
  onTrafficLightDisconnect,
  parseBleRemoteCmd,
  parseTrafficLightPacket,
  tickTrafficLight,
  TrafficLightPhase,
} from './firmware/trafficLight';
import {
  createDrivingStats,
  DrivingStatsState,
  localYmd,
  resetTodayDrivingStats,
  saveDrivingStats,
  stepDrivingStats,
} from './firmware/stats';
import { computeTargetBrightness } from './firmware/theme';

const INITIAL_MANUAL: ManualState = {
  rpm: 2150,
  speedKmh: 76,
  gear: KoleosGear.D,
  coolantC: 90,
  cvtOilC: 88,
  fuelL: 42,
  dropFuelFrame: false,
  voltageV: 14.1,
  socPct: 84,
  steerDeg: 12,
  odometerKm: 48210,
  rlOffline: false,
  tpmsPressBar: 2.35,
  tpmsTempC: 31,
  latG: 0.28,
  lonG: -0.15,
  brakePressed: false,
  seatbeltUnfastened: false,
  epbApplied: false,
  turnLeftOn: false,
  turnRightOn: false,
  cruiseMode: 0,
  startStopOff: false,
};

function playChime880() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'sine';
    osc.frequency.value = 880;
    gain.gain.setValueAtTime(0.08, ctx.currentTime);
    gain.gain.exponentialRampToValueAtTime(0.0001, ctx.currentTime + 0.28);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start();
    osc.stop(ctx.currentTime + 0.28);
    osc.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

function playPetChirp() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'triangle';
    const t0 = ctx.currentTime;
    osc.frequency.setValueAtTime(620, t0);
    osc.frequency.exponentialRampToValueAtTime(980, t0 + 0.08);
    osc.frequency.setValueAtTime(760, t0 + 0.11);
    osc.frequency.exponentialRampToValueAtTime(1180, t0 + 0.19);
    gain.gain.setValueAtTime(0.06, t0);
    gain.gain.exponentialRampToValueAtTime(0.0001, t0 + 0.22);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(t0);
    osc.stop(t0 + 0.22);
    osc.onended = () => ctx.close();
  } catch {
    // Ignore audio lock before gesture
  }
}

function playTlTick(finalSec: boolean) {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    const t0 = ctx.currentTime;
    const dur = finalSec ? 0.09 : 0.08;
    osc.type = 'sine';
    osc.frequency.value = finalSec ? 780 : 660;
    gain.gain.setValueAtTime(0.0001, t0);
    gain.gain.linearRampToValueAtTime(finalSec ? 0.08 : 0.065, t0 + 0.008);
    gain.gain.setValueAtTime(finalSec ? 0.08 : 0.065, t0 + dur - 0.008);
    gain.gain.linearRampToValueAtTime(0.0001, t0 + dur);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(t0);
    osc.stop(t0 + dur + 0.01);
    osc.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

function playTlGo() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const t0 = ctx.currentTime;
    const playSeg = (freq: number, startOffset: number, dur: number, vol: number) => {
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      const s = t0 + startOffset;
      osc.type = 'sine';
      osc.frequency.value = freq;
      gain.gain.setValueAtTime(0.0001, s);
      gain.gain.linearRampToValueAtTime(vol, s + 0.01);
      gain.gain.setValueAtTime(vol, s + dur - 0.012);
      gain.gain.linearRampToValueAtTime(0.0001, s + dur);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(s);
      osc.stop(s + dur + 0.01);
      return osc;
    };
    playSeg(880, 0, 0.1, 0.08);
    const second = playSeg(1320, 0.13, 0.13, 0.085);
    second.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

function playBootChime() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const t0 = ctx.currentTime;
    const playSeg = (freq: number, startOffset: number, dur: number, vol: number) => {
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      const s = t0 + startOffset;
      osc.type = 'sine';
      osc.frequency.value = freq;
      gain.gain.setValueAtTime(0.0001, s);
      gain.gain.linearRampToValueAtTime(vol, s + 0.008);
      gain.gain.setValueAtTime(vol, s + dur - 0.01);
      gain.gain.linearRampToValueAtTime(0.0001, s + dur);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(s);
      osc.stop(s + dur + 0.01);
      return osc;
    };
    playSeg(587.33, 0, 0.075, 0.075);
    const second = playSeg(880, 0.1, 0.13, 0.08);
    second.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

function playShutdownChime() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const t0 = ctx.currentTime;
    const playSeg = (freq: number, startOffset: number, dur: number, vol: number) => {
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      const s = t0 + startOffset;
      osc.type = 'sine';
      osc.frequency.value = freq;
      gain.gain.setValueAtTime(0.0001, s);
      gain.gain.linearRampToValueAtTime(vol, s + 0.008);
      gain.gain.setValueAtTime(vol, s + dur - 0.01);
      gain.gain.linearRampToValueAtTime(0.0001, s + dur);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(s);
      osc.stop(s + dur + 0.01);
      return osc;
    };
    playSeg(880, 0, 0.075, 0.07);
    playSeg(739.99, 0.095, 0.075, 0.065);
    const third = playSeg(587.33, 0.19, 0.11, 0.06);
    third.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

function playShiftBeep() {
  try {
    const AudioCtx = window.AudioContext || (window as unknown as { webkitAudioContext: typeof AudioContext }).webkitAudioContext;
    if (!AudioCtx) return;
    const ctx = new AudioCtx();
    const t0 = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'sine';
    osc.frequency.value = 1174.66;
    gain.gain.setValueAtTime(0.0001, t0);
    gain.gain.linearRampToValueAtTime(0.075, t0 + 0.006);
    gain.gain.setValueAtTime(0.075, t0 + 0.07 - 0.008);
    gain.gain.linearRampToValueAtTime(0.0001, t0 + 0.07);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(t0);
    osc.stop(t0 + 0.08);
    osc.onended = () => ctx.close();
  } catch {
    // Audio playback blocked before user interaction
  }
}

export function App() {
  const [page, setPage] = useState(0);
  const [simMode, setSimMode] = useState<SimMode>('demo');
  const [manual, setManual] = useState<ManualState>(INITIAL_MANUAL);
  const [hourLocal, setHourLocal] = useState(14);
  const [soundEnabled, setSoundEnabled] = useState(true);
  const [devBattPresent, setDevBattPresent] = useState(true);
  const [devBattCharging, setDevBattCharging] = useState(false);
  const [devBattPct, setDevBattPct] = useState(84);
  const [themeOverride, setThemeOverride] = useState<ThemeOverrideState>({
    driveMode: 'auto',
    skin: 'auto',
    ambi: 'auto',
    light: 'auto',
    dimmer: 'auto',
  });

  const [otaSsid, setOtaSsid] = useState('');
  const [otaPass, setOtaPass] = useState('');
  const [otaUrl, setOtaUrl] = useState(DEFAULT_OTA_URL);
  const [otaSource, setOtaSource] = useState<OtaSource>(OtaSource.AUTO);
  const [otaSimFailFirst, setOtaSimFailFirst] = useState(false);
  const [ota, setOta] = useState<OtaSnapshot>({
    state: OtaState.IDLE,
    source: OtaSource.AUTO,
    version: __SIM_FW_VERSION__,
    slot: 'ota_0',
    info: 'Wi-Fi off',
    ip: '',
    progress: 0,
    wifiOn: false,
    active: false,
    timeSynced: true,
    timeSyncing: false,
    timeSyncSrc: TimeSyncSrc.NONE,
  });

  const [frameLog, setFrameLog] = useState<FrameLogEntry[]>([]);
  const [bleConnected, setBleConnected] = useState<boolean>(true);
  const [bleRemoteState, setBleRemoteState] = useState<BleRemoteState>(BleRemoteState.UNPAIRED);
  const blePairTimerRef = useRef<number | null>(null);

  // Mutable simulation refs so the 20 Hz loop stays zero-overhead and faithful to C firmware
  const telemRef = useRef<VehicleTelemetry>(createVehicleTelemetry());
  const fuelRef = useRef(createFuelFilter());
  const fsmRef = useRef(createFsm());
  const imuRef = useRef(createImuFilter());
  const trailRef = useRef<TrailPoint[]>([]);
  const startTimeRef = useRef<number>(performance.now());
  const lastSampleRef = useRef<number>(0);
  const chimeArmedRef = useRef<boolean>(true);
  const logIdRef = useRef<number>(1);
  const injectedHoldRef = useRef<boolean>(false);
  const otaTimerRef = useRef<number | null>(null);
  const otaApTimerRef = useRef<number | null>(null);
  const companionRef = useRef(createCompanion());
  const bootStartRef = useRef<number>(performance.now());
  const bootSkippedRef = useRef<boolean>(false);
  const autoPageRef = useRef(createAutoPageState());
  const statsRef = useRef<DrivingStatsState>(createDrivingStats(true));
  const lastStatsSaveRef = useRef<number>(0);
  const tlRef = useRef(createTrafficLightState());
  const tlCycleTimerRef = useRef<number | null>(null);
  const prevTlPhaseRef = useRef<TrafficLightPhase>(TrafficLightPhase.NONE);
  const prevTlSecRef = useRef<number>(0);
  const prevPowerPolicyRef = useRef<Axp2101PowerPolicy>(Axp2101PowerPolicy.ALLOW_CHARGE);
  const bleConnectedRef = useRef(bleConnected);
  bleConnectedRef.current = bleConnected;

  const simModeRef = useRef(simMode);
  simModeRef.current = simMode;
  const manualRef = useRef(manual);
  manualRef.current = manual;
  const soundRef = useRef(soundEnabled);
  soundRef.current = soundEnabled;
  const lastBootDoneRef = useRef<boolean>(false);
  const lastShutdownRef = useRef<boolean>(false);
  const lastShiftHintRef = useRef<KoleosShiftHint>(KoleosShiftHint.NONE);
  const otaRef = useRef(ota);
  otaRef.current = ota;
  const hourRef = useRef(hourLocal);
  hourRef.current = hourLocal;
  const themeOverrideRef = useRef(themeOverride);
  themeOverrideRef.current = themeOverride;
  const dispBriRef = useRef<number>(-1);

  const [, setTick] = useState(0);

  // Keyboard arrow navigation between P1–P8
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.target as HTMLElement)?.tagName === 'INPUT' || (e.target as HTMLElement)?.tagName === 'SELECT') {
        return;
      }
      if (e.key === 'ArrowRight') setPage((p) => (p + 1) % 8);
      else if (e.key === 'ArrowLeft') setPage((p) => (p + 7) % 8);
      else if (e.key >= '1' && e.key <= '8') setPage(Number(e.key) - 1);
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  // Main 20 Hz firmware simulation tick (replaces Core 0 CAN + Core 1 LVGL loop)
  useEffect(() => {
    const timer = window.setInterval(() => {
      const nowMs = Math.floor(performance.now() - startTimeRef.current);
      const t = telemRef.current;
      const fuel = fuelRef.current;
      const fsm = fsmRef.current;
      const imu = imuRef.current;
      const mode = simModeRef.current;

      const otaSuppressTl =
        otaRef.current.state === OtaState.FLASHING || otaRef.current.state === OtaState.REBOOTING;
      const tlViewNow = tickTrafficLight(
        tlRef.current,
        nowMs,
        otaSuppressTl,
        bleConnectedRef.current,
      );

      if (!tlViewNow.preempt) {
        prevTlPhaseRef.current = tlViewNow.phase;
        prevTlSecRef.current = 0;
      } else if (tlViewNow.phase === TrafficLightPhase.PREEMPT_RED) {
        if (
          tlViewNow.remainingSec >= 1 &&
          tlViewNow.remainingSec <= 5 &&
          (prevTlPhaseRef.current !== TrafficLightPhase.PREEMPT_RED ||
            tlViewNow.remainingSec !== prevTlSecRef.current)
        ) {
          if (soundRef.current) playTlTick(tlViewNow.remainingSec === 1);
          prevTlSecRef.current = tlViewNow.remainingSec;
        }
        prevTlPhaseRef.current = tlViewNow.phase;
      } else if (tlViewNow.phase === TrafficLightPhase.PREEMPT_GREEN) {
        if (prevTlPhaseRef.current !== TrafficLightPhase.PREEMPT_GREEN) {
          if (soundRef.current) playTlGo();
        }
        prevTlPhaseRef.current = tlViewNow.phase;
        prevTlSecRef.current = 0;
      }

      fsm.demoHold = mode === 'demo';
      fsm.sleepHold = otaStateInhibitsSleep(otaRef.current.state) || tlViewNow.preempt;

      if (mode === 'demo') {
        demoFill(t, imu, nowMs);
        fsmOnCan(fsm, nowMs);
        fuelPush(fuel, nowMs, t.fuelRawL.valid, t.fuelRawL.value);
      } else if (mode === 'manual') {
        fsmOnCan(fsm, nowMs);
        if (!injectedHoldRef.current) {
          const m = manualRef.current;
          noteTelemetryRx(t, nowMs * 1000);
          t.rpm = { valid: true, value: m.rpm };
          t.accelPct = { valid: true, value: Math.min(100, (m.rpm / 6500) * 85) };
          t.torqueNm = { valid: true, value: Math.round((m.rpm / 6500) * 195) };
          t.speedKmh = { valid: true, value: m.speedKmh };
          t.gearValid = true;
          t.gear = m.gear;
          t.coolantC = { valid: true, value: m.coolantC };
          t.cvtOilC = { valid: true, value: m.cvtOilC };
          t.moduleVoltageV = { valid: true, value: m.voltageV };
          t.batterySocPct = { valid: true, value: m.socPct };
          t.steerDeg = { valid: true, value: m.steerDeg };
          t.odometerKm = { valid: true, value: m.odometerKm };
          t.fuelRawL = { valid: !m.dropFuelFrame, value: m.fuelL };
          t.brakeValid = true;
          t.brakePressed = m.brakePressed;
          t.seatbeltValid = true;
          t.seatbeltUnfastened = m.seatbeltUnfastened;
          t.epbValid = true;
          t.epbApplied = m.epbApplied;
          t.turnLeftValid = true;
          t.turnLeftOn = m.turnLeftOn;
          t.turnRightValid = true;
          t.turnRightOn = m.turnRightOn;
          t.cruiseValid = true;
          t.cruiseMode = m.cruiseMode;
          t.startStopValid = true;
          t.startStopOff = m.startStopOff;

          for (let i = 0; i < 4; i++) {
            if (i === KOLEOS_TIRE_RL && m.rlOffline) {
              t.tire[i] = {
                online: false,
                pressureValid: false,
                tempValid: false,
                pressureRaw: KOLEOS_TPMS_OFFLINE_RAW,
                pressureBar: 0,
                tempC: 0,
                status: 1,
              };
            } else {
              t.tire[i] = {
                online: true,
                pressureValid: true,
                tempValid: true,
                pressureRaw: Math.round(m.tpmsPressBar / 0.03),
                pressureBar: m.tpmsPressBar + (i === 1 ? 0.03 : 0),
                tempC: m.tpmsTempC + i,
                status: 0,
              };
            }
          }

          imuFilterPushVehicle(imu, m.latG, m.lonG);
          t.latG = imu.latG;
          t.lonG = imu.lonG;
          t.totalG = imu.totalG;
          t.peakLatG = imu.peakLatG;
          t.peakLonG = imu.peakLonG;
          t.peakTotalG = imu.peakTotalG;
          t.imuValid = true;

          updateTripMax(t);
          fuelPush(fuel, nowMs, !m.dropFuelFrame, m.fuelL);
        } else {
          // Keep passive timestamp aging realistic during direct CAN injection testing
          fuelTick(fuel, nowMs);
        }
      } else {
        // Offline CAN mode — do not call fsmOnCan; let 10 s timeout run
        fuelTick(fuel, nowMs);
      }

      // Apply manual theme / drive-mode / ambient / light-sensor / dimmer overrides across Demo & Manual modes
      const ov = themeOverrideRef.current;
      if (ov.driveMode !== 'auto') {
        t.driveModeValid = true;
        t.driveMode = ov.driveMode;
        if (ov.skin === 'auto') {
          t.clusterSkinValid = false;
        }
        if (ov.ambi === 'auto') {
          t.ambiColorValid = false;
          t.ambiColor = 0;
        }
      } else if (mode === 'manual' && !injectedHoldRef.current) {
        t.driveModeValid = false;
        t.driveMode = 0;
      }
      if (ov.skin !== 'auto') {
        t.clusterSkinValid = true;
        t.clusterSkin = ov.skin;
      }
      if (ov.ambi !== 'auto') {
        t.ambiColorValid = ov.ambi >= 1 && ov.ambi <= 5;
        t.ambiColor = ov.ambi;
      }
      if (ov.light !== 'auto') {
        t.dayNightValid = true;
        t.isNight = ov.light === 'night';
      }
      if (ov.dimmer !== 'auto') {
        t.dimmerPct = { valid: true, value: ov.dimmer };
      }

      // Stepless damped brightness tracking (matches koleos_ui.c)
      const targetBri = computeTargetBrightness(t, hourRef.current).targetPct;
      if (dispBriRef.current < 0) {
        dispBriRef.current = targetBri;
      } else {
        dispBriRef.current += (targetBri - dispBriRef.current) * 0.22;
        if (Math.abs(targetBri - dispBriRef.current) < 0.45) {
          dispBriRef.current = targetBri;
        }
      }

      fsmTick(fsm, nowMs);

      const bootDoneNow =
        bootSkippedRef.current || performance.now() - bootStartRef.current >= KOLEOS_BOOT_DURATION_MS;
      if (!lastBootDoneRef.current && bootDoneNow) {
        if (soundRef.current) playBootChime();
        lastBootDoneRef.current = true;
      }

      const isShutdownNow = fsm.state === FsmState.SUMMARY || fsm.state === FsmState.SLEEP;
      if (!lastShutdownRef.current && isShutdownNow) {
        if (soundRef.current) playShutdownChime();
        lastShutdownRef.current = true;
      } else if (!isShutdownNow) {
        lastShutdownRef.current = false;
      }

      const shiftAdv = evalShiftAdvice(t, lastShiftHintRef.current);
      if (shiftAdv.hint !== lastShiftHintRef.current) {
        if (
          shiftAdv.hint === KoleosShiftHint.UP ||
          shiftAdv.hint === KoleosShiftHint.UP_URGENT ||
          shiftAdv.hint === KoleosShiftHint.DOWN
        ) {
          if (soundRef.current) playShiftBeep();
        }
        lastShiftHintRef.current = shiftAdv.hint;
      }

      const otaBusyNow = otaRef.current.active || otaRef.current.wifiOn;
      const autoPg = stepAutoPage(
        autoPageRef.current,
        t,
        fsm.showSummary,
        otaBusyNow,
        bootDoneNow,
        nowMs,
      );
      if (autoPg !== null) {
        setPage(autoPg);
      }

      // Update P6 buddy / hydro water ball spring physics at 20 Hz
      stepCompanion(
        companionRef.current,
        0.05,
        t.latG,
        t.lonG,
        t.speedKmh.valid ? t.speedKmh.value : 0,
        t.imuValid,
      );

      // Accumulate daily driving duration & mileage (mirrors koleos_stats.c)
      const statsChanged = stepDrivingStats(
        statsRef.current,
        nowMs,
        localYmd(),
        mode !== 'offline' && t.speedKmh.valid,
        t.speedKmh.value,
        mode !== 'offline' && t.rpm.valid,
        t.rpm.value,
      );
      if (statsChanged && nowMs - lastStatsSaveRef.current >= 5000) {
        saveDrivingStats(statsRef.current);
        lastStatsSaveRef.current = nowMs;
      }

      // Update G-meter 7-point fading trail ~every 80ms
      if (t.imuValid && nowMs - lastSampleRef.current >= 80) {
        lastSampleRef.current = nowMs;
        trailRef.current.push({ lat: t.latG, lon: t.lonG });
        if (trailRef.current.length > 7) trailRef.current.shift();
      }

      // ES8311 880 Hz chime edge trigger on CVT >= 105°C
      const cvtHot = t.cvtOilC.valid && t.cvtOilC.value >= 105.0;
      if (cvtHot) {
        if (chimeArmedRef.current) {
          if (soundRef.current) playChime880();
          chimeArmedRef.current = false;
        }
      } else {
        chimeArmedRef.current = true;
      }

      setTick((n) => (n + 1) % 1000000);
    }, 50);

    return () => window.clearInterval(timer);
  }, []);

  const clearOtaTimer = useCallback(() => {
    if (otaTimerRef.current !== null) {
      window.clearInterval(otaTimerRef.current);
      otaTimerRef.current = null;
    }
    if (otaApTimerRef.current !== null) {
      window.clearTimeout(otaApTimerRef.current);
      otaApTimerRef.current = null;
    }
  }, []);

  const handleOtaStop = useCallback(() => {
    clearOtaTimer();
    setOta((prev) => ({
      ...prev,
      state: OtaState.IDLE,
      info: 'Wi-Fi off',
      ip: '',
      progress: 0,
      wifiOn: false,
      active: false,
    }));
  }, [clearOtaTimer]);

  const handleOtaAp = useCallback(() => {
    clearOtaTimer();
    setPage(6);
    setOta((prev) => ({
      ...prev,
      state: OtaState.STARTING,
      info: 'Starting SoftAP...',
      ip: '',
      progress: 0,
      wifiOn: true,
      active: true,
    }));
    otaApTimerRef.current = window.setTimeout(() => {
      otaApTimerRef.current = null;
      setOta((prev) => {
        if (!prev.active) return prev;
        return {
          ...prev,
          state: OtaState.AP_READY,
          info: 'AP Koleos-OBD-OTA - 192.168.4.1',
          ip: '192.168.4.1',
          progress: 0,
          wifiOn: true,
          active: true,
          timeSynced: true,
          timeSyncing: false,
          timeSyncSrc: TimeSyncSrc.AP,
        };
      });
    }, 550);
  }, [clearOtaTimer]);

  const handleOtaSourceChange = useCallback((src: OtaSource) => {
    setOtaSource(src);
    setOta((prev) => ({ ...prev, source: src }));
  }, []);

  const handleOtaCycleSource = useCallback(() => {
    setOtaSource((prevSrc) => {
      const next = otaSourceNext(prevSrc);
      setOta((prev) => ({ ...prev, source: next }));
      return next;
    });
  }, []);

  const handleOtaUrl = useCallback(() => {
    clearOtaTimer();
    setPage(6);
    const candidates = otaBuildCandidates(otaSource, otaUrl, DEFAULT_OTA_URL);
    if (!otaSsidValid(otaSsid) || candidates.length === 0) {
      setOta((prev) => ({
        ...prev,
        state: OtaState.ERROR,
        info: 'SET WIFI & URL IN AP',
        progress: 0,
        wifiOn: false,
        active: false,
      }));
      return;
    }
    setOta((prev) => ({
      ...prev,
      state: OtaState.CONNECTING,
      info: `Joining ${otaSsid}...`,
      ip: '',
      progress: 4,
      wifiOn: true,
      active: true,
    }));
    let pct = 4;
    let candIdx = 0;
    let failedOnce = false;
    otaTimerRef.current = window.setInterval(() => {
      const host = otaUrlHost(candidates[candIdx]) || 'mirror';
      if (pct < 20) {
        pct += 8;
        setOta((p) => ({
          ...p,
          state: OtaState.CONNECTING,
          info: `Joining ${otaSsid}...`,
          progress: pct,
          timeSyncing: pct >= 12,
        }));
        return;
      }
      if (otaSimFailFirst && !failedOnce) {
        failedOnce = true;
        if (candIdx + 1 < candidates.length) {
          const nextHost = otaUrlHost(candidates[candIdx + 1]) || 'mirror';
          candIdx += 1;
          pct = 24;
          setOta((p) => ({
            ...p,
            state: OtaState.DOWNLOADING,
            info: `${host} fail -> ${nextHost}`,
            ip: '192.168.1.45',
            progress: pct,
            timeSynced: true,
            timeSyncing: false,
            timeSyncSrc: TimeSyncSrc.NTP,
          }));
          return;
        }
        clearOtaTimer();
        setOta((p) => ({
          ...p,
          state: OtaState.ERROR,
          info: `${host}: ESP_ERR_HTTP_CONNECT`,
          ip: '',
          progress: 0,
          wifiOn: false,
          active: false,
          timeSyncing: false,
        }));
        return;
      }
      pct = Math.min(100, pct + 8);
      if (pct < 76) {
        const prefix = candidates.length > 1 ? `[${candIdx + 1}/${candidates.length}] ` : '';
        setOta((p) => ({
          ...p,
          state: OtaState.DOWNLOADING,
          info: `${prefix}${host}`,
          ip: '192.168.1.45',
          progress: pct,
          timeSynced: true,
          timeSyncing: false,
          timeSyncSrc: TimeSyncSrc.NTP,
        }));
      } else if (pct < 96) {
        setOta((p) => ({ ...p, state: OtaState.FLASHING, info: `Flash ${host}`, progress: pct }));
      } else if (pct < 100) {
        setOta((p) => ({ ...p, state: OtaState.REBOOTING, info: 'Marking slot valid...', progress: 98 }));
      } else {
        clearOtaTimer();
        setOta((p) => {
          const parts = p.version.replace(/^[vV]/, '').split('.').map((n) => parseInt(n, 10));
          let nextVer = p.version;
          if (parts.length >= 3 && parts.slice(0, 3).every((n) => !Number.isNaN(n))) {
            nextVer = `${parts[0]}.${parts[1]}.${parts[2] + 1}`;
          } else if (parts.length === 2 && parts.every((n) => !Number.isNaN(n))) {
            nextVer = `${parts[0]}.${parts[1] + 1}`;
          }
          return {
            ...p,
            state: OtaState.DONE,
            slot: p.slot === 'ota_0' ? 'ota_1' : 'ota_0',
            version: nextVer,
            info: `OK via ${host}`,
            ip: '',
            progress: 100,
            wifiOn: false,
            active: false,
          };
        });
      }
    }, 260);
  }, [clearOtaTimer, otaSimFailFirst, otaSource, otaSsid, otaUrl]);

  useEffect(() => () => clearOtaTimer(), [clearOtaTimer]);

  const handleSimModeChange = (m: SimMode) => {
    injectedHoldRef.current = false;
    setSimMode(m);
    const nowMs = Math.floor(performance.now() - startTimeRef.current);
    if (m === 'offline') {
      fsmRef.current.sawCan = true;
      fsmRef.current.lastCanMs = nowMs;
      fsmRef.current.state = FsmState.RUNNING;
    } else {
      fsmOnCan(fsmRef.current, nowMs);
    }
  };

  const handleManualChange = (patch: Partial<ManualState>) => {
    injectedHoldRef.current = false;
    setManual((prev) => ({ ...prev, ...patch }));
  };

  const handleGZero = () => {
    imuFilterTare(imuRef.current);
    imuFilterResetPeaks(imuRef.current);
    trailRef.current = [];
  };

  const handleResetTrip = () => {
    telemRef.current.maxCoolantValid = false;
    telemRef.current.maxCvtValid = false;
    telemRef.current.tripVoltageValid = false;
    imuFilterResetPeaks(imuRef.current);
  };

  const pushLog = (entry: Omit<FrameLogEntry, 'id' | 'ts'>) => {
    const now = new Date();
    const ts = now.toTimeString().slice(0, 8);
    setFrameLog((prev) => [{ ...entry, id: logIdRef.current++, ts }, ...prev].slice(0, 20));
  };

  const handleInjectPassive = (canId: number, hex: string) => {
    const bytes = parseHexBytes(hex);
    if (!bytes) {
      pushLog({
        source: 'PASSIVE',
        canIdHex: `0x${canId.toString(16).toUpperCase()}`,
        dataHex: hex,
        result: 'Invalid hex payload (need 1–8 bytes)',
        ok: false,
      });
      return;
    }
    injectedHoldRef.current = true;
    setSimMode('manual');
    const nowMs = Math.floor(performance.now() - startTimeRef.current);
    noteTelemetryRx(telemRef.current, nowMs * 1000);
    fsmOnCan(fsmRef.current, nowMs);
    const ok = decodePassive(telemRef.current, canId, bytes, bytes.length);
    if (canId === KOLEOS_ID_FUEL && telemRef.current.fuelRawL.valid) {
      fuelPush(fuelRef.current, nowMs, true, telemRef.current.fuelRawL.value);
    }
    if (ok) {
      if (canId === KOLEOS_ID_DRIVE_MODE) {
        setThemeOverride((prev) => ({ ...prev, driveMode: 'auto' }));
      } else if (canId === KOLEOS_ID_CLUSTER_R4 || canId === KOLEOS_ID_USER_PREF_R2) {
        setThemeOverride((prev) => ({ ...prev, skin: 'auto', dimmer: 'auto' }));
      } else if (canId === KOLEOS_ID_MM_MMI_R1) {
        setThemeOverride((prev) => ({ ...prev, ambi: 'auto' }));
      } else if (canId === KOLEOS_ID_BCM_STATUS_R1 || (canId === KOLEOS_ID_FUEL && bytes.length >= 6)) {
        setThemeOverride((prev) => ({ ...prev, light: 'auto' }));
      }
    }
    updateTripMax(telemRef.current);
    pushLog({
      source: 'PASSIVE',
      canIdHex: `0x${canId.toString(16).toUpperCase().padStart(3, '0')}`,
      dataHex: formatHexBytes(bytes),
      result: ok ? 'Decoded & applied to telemetry snapshot' : 'Rejected (DLC too short or unknown ID)',
      ok,
    });
  };

  const handleInjectUds = (rspId: number, expectedDid: number, hex: string) => {
    const bytes = parseHexBytes(hex);
    if (!bytes) {
      pushLog({
        source: 'UDS',
        canIdHex: `0x${rspId.toString(16).toUpperCase()}`,
        dataHex: hex,
        result: 'Invalid hex payload',
        ok: false,
      });
      return;
    }
    injectedHoldRef.current = true;
    setSimMode('manual');
    const nowMs = Math.floor(performance.now() - startTimeRef.current);
    noteTelemetryRx(telemRef.current, nowMs * 1000);
    fsmOnCan(fsmRef.current, nowMs);
    const parsed = udsParseReadResponse(bytes, bytes.length, expectedDid);
    if (parsed.status !== KoleosUdsStatus.OK || parsed.did === null) {
      pushLog({
        source: 'UDS',
        canIdHex: `0x${rspId.toString(16).toUpperCase()}`,
        dataHex: formatHexBytes(bytes),
        result: `UDS rejected: ${parsed.status}`,
        ok: false,
      });
      return;
    }
    const res = udsApplyPayload(telemRef.current, rspId, parsed.did, parsed.payload);
    pushLog({
      source: 'UDS',
      canIdHex: `0x${rspId.toString(16).toUpperCase()}`,
      dataHex: formatHexBytes(bytes),
      result: !res.applied
        ? 'DID payload rejected'
        : res.overriddenByPassive
          ? 'Valid UDS, ignored (passive sample <1s fresh)'
          : `Applied DID 0x${parsed.did.toString(16).toUpperCase()}`,
      ok: res.applied,
    });
  };

  const nowMs = Math.floor(performance.now() - startTimeRef.current);
  const canIdleSec = Math.max(0, (nowMs - fsmRef.current.lastCanMs) / 1000);
  const fv = fuelView(fuelRef.current);
  const status1 =
    (devBattPresent ? AXP2101_STATUS1_BAT_PRESENT : 0) |
    (devBattCharging ? AXP2101_STATUS1_VBUS_GOOD : 0);
  const rawStatus2 = devBattCharging ? AXP2101_CHG_CHARGING << 5 : 0;
  const rawBattery = axp2101DecodeBattery(status1, rawStatus2, devBattPct, true);
  const engineOff =
    fsmRef.current.state === FsmState.SUMMARY ||
    fsmRef.current.state === FsmState.FADE ||
    fsmRef.current.state === FsmState.SLEEP;
  const powerPolicy = axp2101ChoosePowerPolicy(
    rawBattery,
    engineOff,
    prevPowerPolicyRef.current,
  );
  useEffect(() => {
    prevPowerPolicyRef.current = powerPolicy;
  }, [powerPolicy]);
  const chgAllowed = axp2101PolicyAllowsCharging(powerPolicy);
  const effectiveStatus2 = chgAllowed ? rawStatus2 : 0;
  const boardBattery = axp2101DecodeBattery(status1, effectiveStatus2, devBattPct, true);
  const currentBrightnessPct =
    dispBriRef.current < 0
      ? computeTargetBrightness(telemRef.current, hourLocal).targetPct
      : dispBriRef.current;
  const bootElapsed = bootSkippedRef.current
    ? KOLEOS_BOOT_DURATION_MS
    : Math.max(0, performance.now() - bootStartRef.current);
  const bootAnim = evalBootAnim(bootElapsed);

  const handleBootSkip = () => {
    if (!lastBootDoneRef.current && soundRef.current) {
      playBootChime();
    }
    lastBootDoneRef.current = true;
    bootSkippedRef.current = true;
    setTick((n) => (n + 1) % 1000000);
  };

  const handleReplayBoot = () => {
    bootSkippedRef.current = false;
    bootStartRef.current = performance.now();
    lastBootDoneRef.current = false;
    setPage(0);
    setTick((n) => (n + 1) % 1000000);
  };

  const handleOrbInteract = (mode: FunMode) => {
    if (mode === 'buddy') {
      petCompanion(companionRef.current);
      if (soundRef.current) playPetChirp();
    } else {
      splashCompanion(companionRef.current);
    }
    setTick((n) => (n + 1) % 1000000);
  };

  useEffect(() => {
    return () => {
      if (tlCycleTimerRef.current !== null) {
        window.clearTimeout(tlCycleTimerRef.current);
      }
      if (blePairTimerRef.current !== null) {
        window.clearTimeout(blePairTimerRef.current);
      }
    };
  }, []);

  const clearTlCycleTimer = () => {
    if (tlCycleTimerRef.current !== null) {
      window.clearTimeout(tlCycleTimerRef.current);
      tlCycleTimerRef.current = null;
    }
  };

  const applyRemoteAction = (type: BleRemoteActionType, pageIdx = 0) => {
    if (!lastBootDoneRef.current || fsmRef.current.showSummary) return;
    setPage((prev) => {
      let next = prev;
      if (type === BleRemoteActionType.NEXT_PAGE) next = (prev + 1) % 8;
      else if (type === BleRemoteActionType.PREV_PAGE) next = (prev + 7) % 8;
      else if (type === BleRemoteActionType.HOME_P1) next = 0;
      else if (type === BleRemoteActionType.GOTO_PAGE) next = pageIdx % 8;
      if (next !== prev && soundRef.current) {
        playShiftBeep();
      }
      return next;
    });
  };

  const handleBleRemotePair = () => {
    if (blePairTimerRef.current !== null) {
      window.clearTimeout(blePairTimerRef.current);
    }
    setBleRemoteState(BleRemoteState.PAIRING);
    if (soundRef.current) playShiftBeep();
    blePairTimerRef.current = window.setTimeout(() => {
      setBleRemoteState(BleRemoteState.CONNECTING);
      blePairTimerRef.current = window.setTimeout(() => {
        setBleRemoteState(BleRemoteState.READY);
        blePairTimerRef.current = null;
      }, 450);
    }, 800);
  };

  const handleBleRemoteClear = () => {
    if (blePairTimerRef.current !== null) {
      window.clearTimeout(blePairTimerRef.current);
      blePairTimerRef.current = null;
    }
    setBleRemoteState(BleRemoteState.UNPAIRED);
    if (soundRef.current) playShiftBeep();
  };

  const handleTlSendRaw = (payload: string) => {
    const rcmd = parseBleRemoteCmd(payload);
    if (rcmd) {
      if (!bleConnectedRef.current) {
        setBleConnected(true);
        bleConnectedRef.current = true;
      }
      applyRemoteAction(rcmd.type, rcmd.pageIdx);
      return;
    }
    const pkt = parseTrafficLightPacket(payload);
    if (!pkt) return;
    if (!bleConnectedRef.current) {
      setBleConnected(true);
      bleConnectedRef.current = true;
    }
    clearTlCycleTimer();
    const tNow = Math.floor(performance.now() - startTimeRef.current);
    applyTrafficLightPacket(tlRef.current, pkt, tNow);
    setTick((n) => (n + 1) % 1000000);
  };

  const handleTlStartCycle = () => {
    if (!bleConnectedRef.current) {
      setBleConnected(true);
      bleConnectedRef.current = true;
    }
    clearTlCycleTimer();
    const tNow = Math.floor(performance.now() - startTimeRef.current);
    const redPkt = parseTrafficLightPacket('R:8');
    if (redPkt) applyTrafficLightPacket(tlRef.current, redPkt, tNow);
    tlCycleTimerRef.current = window.setTimeout(() => {
      const goPkt = parseTrafficLightPacket('G');
      if (goPkt) {
        const gNow = Math.floor(performance.now() - startTimeRef.current);
        applyTrafficLightPacket(tlRef.current, goPkt, gNow);
      }
      tlCycleTimerRef.current = null;
      setTick((n) => (n + 1) % 1000000);
    }, 8000);
    setTick((n) => (n + 1) % 1000000);
  };

  const handleTlDismiss = () => {
    clearTlCycleTimer();
    clearTrafficLightState(tlRef.current);
    setTick((n) => (n + 1) % 1000000);
  };

  const handleBleToggle = () => {
    setBleConnected((prev) => {
      const next = !prev;
      bleConnectedRef.current = next;
      if (!next) {
        clearTlCycleTimer();
        onTrafficLightDisconnect(tlRef.current);
      }
      return next;
    });
    setTick((n) => (n + 1) % 1000000);
  };

  const otaSuppressTlView =
    ota.state === OtaState.FLASHING || ota.state === OtaState.REBOOTING;
  const tlView = tickTrafficLight(tlRef.current, nowMs, otaSuppressTlView, bleConnected);

  const handleResetTodayStats = () => {
    resetTodayDrivingStats(statsRef.current, localYmd());
    setTick((n) => (n + 1) % 1000000);
  };

  return (
    <div className="min-h-screen w-full bg-[#05070A] text-white flex flex-col lg:h-dvh lg:overflow-hidden">
      {/* Compact top header */}
      <header className="shrink-0 border-b border-white/5 bg-[#070A0F]/80 backdrop-blur px-5 py-2.5 lg:py-3">
        <div className="mx-auto flex max-w-6xl items-center justify-between gap-4">
          <div className="flex items-center gap-3">
            <div className="h-2.5 w-2.5 rounded-full bg-[#38BDF8] shadow-[0_0_12px_#38BDF8]" />
            <div>
              <h1 className="font-sans text-[14px] font-bold tracking-wide text-white">
                Koleos II OBD-II Digital Gauge
              </h1>
              <p className="font-mono text-[10px] tracking-wider text-[#8E9299]">
                ESP32-S3-Touch-AMOLED-1.75 (466×466) · Firmware @ 4106a38
              </p>
            </div>
          </div>
          <div className="flex items-center gap-3 font-mono text-[10px] text-[#8E9299]">
            <span className="hidden sm:inline">Swipe or ←/→ keys</span>
            <span className="hidden sm:inline">·</span>
            <span className="hidden sm:inline">Double-tap → P1</span>
          </div>
        </div>
      </header>

      {/* Main layout: sticky gauge on narrow viewports, viewport-locked side-by-side on desktop */}
      <main className="mx-auto flex w-full max-w-6xl flex-1 flex-col items-center lg:flex-row lg:items-center lg:justify-center lg:gap-10 lg:px-6 lg:py-4 lg:min-h-0 lg:overflow-hidden">
        <div className="sticky top-0 z-20 flex w-full shrink-0 justify-center border-b border-white/10 bg-[#05070A]/95 px-4 py-2.5 backdrop-blur-md lg:static lg:w-auto lg:border-b-0 lg:bg-transparent lg:p-0 lg:backdrop-blur-none">
          <GaugeDisplay
            page={page}
            onPageChange={setPage}
            telemetry={telemRef.current}
            fuel={fv}
            fsm={fsmRef.current}
            ota={ota}
            boardBattery={boardBattery}
            isDemoMode={simMode === 'demo'}
            canAlive={simMode !== 'offline'}
            hourLocal={hourLocal}
            brightnessPct={currentBrightnessPct}
            trail={trailRef.current}
            onGZero={handleGZero}
            onOtaAp={handleOtaAp}
            onOtaUrl={handleOtaUrl}
            onOtaStop={handleOtaStop}
            onOtaCycleSource={handleOtaCycleSource}
            companion={companionRef.current}
            onOrbInteract={handleOrbInteract}
            bootAnim={bootAnim}
            onBootSkip={handleBootSkip}
            drivingStats={statsRef.current}
            onResetTodayStats={handleResetTodayStats}
            trafficLight={tlView}
            onTrafficLightDismiss={handleTlDismiss}
            bleRemoteState={bleRemoteState}
            onBleRemotePair={handleBleRemotePair}
            onBleRemoteClear={handleBleRemoteClear}
          />
        </div>

        <div className="flex w-full justify-center px-4 py-4 lg:h-full lg:max-h-[700px] lg:w-auto lg:min-h-0 lg:px-0 lg:py-0">
          <BenchPanel
          simMode={simMode}
          onSimModeChange={handleSimModeChange}
          manual={manual}
          onManualChange={handleManualChange}
          telemetry={telemRef.current}
          fuel={fv}
          fsm={fsmRef.current}
          canIdleSec={canIdleSec}
          hourLocal={hourLocal}
          onHourChange={setHourLocal}
          soundEnabled={soundEnabled}
          onToggleSound={() => setSoundEnabled((s) => !s)}
          onWakeCan={() => handleSimModeChange('manual')}
          onInjectPassive={handleInjectPassive}
          onInjectUds={handleInjectUds}
          frameLog={frameLog}
          ota={ota}
          otaSsid={otaSsid}
          otaPass={otaPass}
          otaUrl={otaUrl}
          otaSource={otaSource}
          otaSimFailFirst={otaSimFailFirst}
          onOtaConfigChange={(ssid, pass, url) => {
            setOtaSsid(ssid);
            setOtaPass(pass);
            setOtaUrl(url);
          }}
          onOtaSourceChange={handleOtaSourceChange}
          onOtaSimFailFirstChange={setOtaSimFailFirst}
          onOtaAp={handleOtaAp}
          onOtaUrl={handleOtaUrl}
          onOtaStop={handleOtaStop}
          onResetTrip={handleResetTrip}
          devBattPresent={devBattPresent}
          devBattCharging={devBattCharging}
          devBattPct={devBattPct}
          powerPolicy={powerPolicy}
          onDevBattChange={(patch) => {
            if (patch.present !== undefined) setDevBattPresent(patch.present);
            if (patch.charging !== undefined) setDevBattCharging(patch.charging);
            if (patch.pct !== undefined) setDevBattPct(patch.pct);
          }}
          themeOverride={themeOverride}
          onThemeOverrideChange={(patch) => setThemeOverride((prev) => ({ ...prev, ...patch }))}
          brightnessPct={currentBrightnessPct}
          onReplayBoot={handleReplayBoot}
          trafficLight={tlView}
          bleConnected={bleConnected}
          onBleToggle={handleBleToggle}
          onTlSendRaw={handleTlSendRaw}
          onTlStartCycle={handleTlStartCycle}
          onTlDismiss={handleTlDismiss}
          bleRemoteState={bleRemoteState}
          onBleRemotePair={handleBleRemotePair}
          onBleRemoteClear={handleBleRemoteClear}
          onBleRemoteAction={(act) => applyRemoteAction(act)}
        />
        </div>
      </main>
    </div>
  );
}

export default App;
