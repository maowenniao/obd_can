import { useState } from 'react';
import {
  Activity,
  Bluetooth,
  Car,
  Radio,
  RotateCcw,
  ShieldCheck,
  Sparkles,
  Terminal,
  Volume2,
  VolumeX,
  Wifi,
} from 'lucide-react';
import {
  axp2101PolicyAllowsCharging,
  Axp2101PowerPolicy,
  axp2101PowerPolicyLabel,
} from '../firmware/axp2101';
import { FsmState, KoleosFsm } from '../firmware/fsm';
import { FuelView, KOLEOS_TANK_CAPACITY_L } from '../firmware/fuel';
import {
  DEFAULT_OTA_URL,
  OTA_SOURCE_ORDER,
  OtaScanAp,
  OtaSource,
  otaBuildCandidates,
  otaScanJson,
  otaSourceDisplay,
  otaSsidValid,
  otaStaPasswordValid,
  otaStateInhibitsSleep,
  otaUrlHost,
  otaUrlIsHttps,
  otaUrlValid,
  OtaSnapshot,
} from '../firmware/ota';
import {
  gearLabel,
  KoleosClusterSkin,
  KoleosGear,
  KOLEOS_ID_BATT_VOLT,
  KOLEOS_ID_BCM_STATUS_R1,
  KOLEOS_ID_CLUSTER_R4,
  KOLEOS_ID_COOLANT,
  KOLEOS_ID_CVT_OIL,
  KOLEOS_ID_DRIVE_MODE,
  KOLEOS_ID_ENGINE,
  KOLEOS_ID_FUEL,
  KOLEOS_ID_GEAR_DISPLAY,
  KOLEOS_ID_MM_MMI_R1,
  KOLEOS_ID_ODOMETER,
  KOLEOS_ID_SOC,
  KOLEOS_ID_STEERING,
  KOLEOS_ID_TPMS,
  KOLEOS_ID_USER_PREF_R2,
  KOLEOS_ID_WHEEL_FRONT,
  KOLEOS_UDS_BCM_RSP,
  KOLEOS_UDS_ECM_RSP,
  KOLEOS_UDS_JOBS,
  KOLEOS_UDS_TCM_RSP,
  KOLEOS_UDS_USM_RSP,
  VehicleTelemetry,
} from '../firmware/protocol';
import {
  AMBI_COLORS,
  computeTargetBrightness,
  DRIVE_MODES,
  resolveTheme,
  SKIN_THEMES,
} from '../firmware/theme';
import {
  BleRemoteActionType,
  BleRemoteState,
  KOLEOS_BLE_DEVICE_NAME,
  KOLEOS_BLE_RX_CHAR_UUID,
  KOLEOS_BLE_SERVICE_UUID,
  KOLEOS_BLE_TX_CHAR_UUID,
  parseBleRemoteCmd,
  parseTrafficLightPacket,
  TrafficLightPhase,
  trafficLightPhaseLabel,
  TrafficLightView,
} from '../firmware/trafficLight';

export interface ThemeOverrideState {
  driveMode: 'auto' | 1 | 2 | 3 | 4 | 5;
  skin: 'auto' | KoleosClusterSkin;
  ambi: 'auto' | number; // 0 = style default, 1..5 = R-Link 2 colors
  light: 'auto' | 'day' | 'night';
  dimmer: 'auto' | number; // 0..100
}

export type SimMode = 'demo' | 'manual' | 'offline';

export interface ManualState {
  rpm: number;
  speedKmh: number;
  gear: KoleosGear;
  coolantC: number;
  cvtOilC: number;
  fuelL: number;
  dropFuelFrame: boolean;
  voltageV: number;
  socPct: number;
  steerDeg: number;
  odometerKm: number;
  rlOffline: boolean;
  tpmsPressBar: number;
  tpmsTempC: number;
  latG: number;
  lonG: number;
  brakePressed: boolean;
  seatbeltUnfastened: boolean;
  epbApplied: boolean;
  turnLeftOn: boolean;
  turnRightOn: boolean;
  cruiseMode: 0 | 1 | 2;
  startStopOff: boolean;
}

export interface FrameLogEntry {
  id: number;
  ts: string;
  source: 'PASSIVE' | 'UDS';
  canIdHex: string;
  dataHex: string;
  result: string;
  ok: boolean;
}

const PASSIVE_PRESETS: { id: number; label: string; hex: string }[] = [
  { id: KOLEOS_ID_ENGINE, label: '0x15C Engine (RPM/Trq/Acc)', hex: '46 50 3E 80 00 1E 00 00' },
  { id: KOLEOS_ID_WHEEL_FRONT, label: '0x29A Front Wheels & Speed', hex: '06 40 06 40 27 10 00 00' },
  { id: KOLEOS_ID_GEAR_DISPLAY, label: '0x41F Gear Display (D=4)', hex: '20 00 00 00 00 00 00 00' },
  { id: KOLEOS_ID_GEAR_DISPLAY, label: '0x41F Gear Display (M2=17)', hex: '88 00 00 00 00 00 00 00' },
  { id: KOLEOS_ID_COOLANT, label: '0x411 Coolant (92°C) + A-Stop ON', hex: '84 00 00 00 00 00 00 00' },
  { id: KOLEOS_ID_COOLANT, label: '0x411 Coolant (92°C) + A-Stop OFF (0x80)', hex: '84 00 00 00 80 00 00 00' },
  { id: 0x412, label: '0x412 Cruise ON (0x58)', hex: '00 00 FE 58 00 00 00 00' },
  { id: 0x412, label: '0x412 Speed Limiter Standby (0x28)', hex: '4B 40 FE 28 75 30 08 00' },
  { id: 0x412, label: '0x412 Limiter Active 30 km/h (0x1E/18)', hex: '5C 40 1E 18 75 30 08 00' },
  { id: 0x412, label: '0x412 Limiter Active 32 km/h (0x20/18)', hex: '62 40 20 18 75 30 08 00' },
  { id: 0x412, label: '0x412 Limiter Active 34 km/h (0x22/18)', hex: '68 40 22 18 75 30 08 00' },
  { id: KOLEOS_ID_CVT_OIL, label: '0x3A8 CVT Oil (112°C)', hex: '98 00 00 00 00 00 00 00' },
  { id: KOLEOS_ID_FUEL, label: '0x44E Fuel 42L + Night', hex: '00 00 00 00 2A 02 00' },
  { id: KOLEOS_ID_DRIVE_MODE, label: '0x45A DriveMode NEUTRAL (0x3B)', hex: '00 00 3B 00 00' },
  { id: KOLEOS_ID_CLUSTER_R4, label: '0x2BE Skin DYNAMIC + Dim 75%', hex: '00 3C 00' },
  { id: KOLEOS_ID_USER_PREF_R2, label: '0x503 SkinReq COMFORT + Dim 40%', hex: '20 00 00 00 00 08 00' },
  { id: KOLEOS_ID_MM_MMI_R1, label: '0x529 Ambi #5 Gold + Int 70%', hex: '00 00 00 2B 80' },
  { id: KOLEOS_ID_BCM_STATUS_R1, label: '0x459 BCM DayNightSynth = NIGHT', hex: '00 00 00 00 00 00 00 40' },
  { id: KOLEOS_ID_BCM_STATUS_R1, label: '0x459 ECO Active (B2=0x50)', hex: '38 29 50 70 00 00 09 40' },
  { id: KOLEOS_ID_BCM_STATUS_R1, label: '0x459 ECO Re-press Pulse (B2=0x60)', hex: '38 29 60 70 00 00 09 40' },
  { id: KOLEOS_ID_TPMS, label: '0x549 TPMS (RL offline)', hex: '01 00 4D 4E FF 50 00 00' },
  { id: KOLEOS_ID_BATT_VOLT, label: '0x450 Battery Volt (14.1V)', hex: '00 87 00 00 00 00 00 00' },
  { id: KOLEOS_ID_SOC, label: '0x224 Battery SOC (84%)', hex: '00 00 1E 00 00 00 00 00' },
  { id: KOLEOS_ID_STEERING, label: '0x0E1 Steering (+25.0°)', hex: '80 F9 7F FF 00 00 00 00' },
  { id: KOLEOS_ID_ODOMETER, label: '0x36F Odometer (51200 km)', hex: '00 C8 00 00 00 00 00 00' },
];

const UDS_PRESETS: { rspId: number; did: number; label: string; hex: string }[] = [
  { rspId: KOLEOS_UDS_TCM_RSP, did: 0x110c, label: 'TCM 0x7E9 DID 110C CVT 96°C', hex: '04 62 11 0C 88 00 00 00' },
  { rspId: KOLEOS_UDS_ECM_RSP, did: 0x1201, label: 'ECM 0x7E8 DID 1201 RPM 2500', hex: '05 62 12 01 00 C8 00 00' },
  { rspId: KOLEOS_UDS_USM_RSP, did: 0x6005, label: 'USM 0x76D DID 6005 Volt 14.2V', hex: '05 62 60 05 37 78 00 00' },
  { rspId: KOLEOS_UDS_BCM_RSP, did: 0x800a, label: 'BCM 0x765 DID 800A Slot0 2.4bar', hex: '05 62 80 0A 01 40 00 00' },
  { rspId: KOLEOS_UDS_BCM_RSP, did: 0x800b, label: 'BCM 0x765 DID 800B Slot0 31°C', hex: '04 62 80 0B 3D 00 00 00' },
  { rspId: KOLEOS_UDS_ECM_RSP, did: 0x1101, label: 'ECM 0x7E8 DID 1101 Neg Resp', hex: '03 7F 22 31 00 00 00 00' },
];

const SAMPLE_SCAN_APS: OtaScanAp[] = [
  { ssid: 'Garage-WiFi', rssi: -64, auth: true },
  { ssid: 'Garage-WiFi', rssi: -48, auth: true },
  { ssid: 'iPhone-Hotspot', rssi: -52, auth: true },
  { ssid: '', rssi: -70, auth: false },
  { ssid: 'Neighbor-5G', rssi: -81, auth: true },
  { ssid: 'OpenBench', rssi: -60, auth: false },
];

interface BenchPanelProps {
  simMode: SimMode;
  onSimModeChange: (m: SimMode) => void;
  manual: ManualState;
  onManualChange: (patch: Partial<ManualState>) => void;
  telemetry: VehicleTelemetry;
  fuel: FuelView;
  fsm: KoleosFsm;
  canIdleSec: number;
  hourLocal: number;
  onHourChange: (h: number) => void;
  soundEnabled: boolean;
  onToggleSound: () => void;
  onWakeCan: () => void;
  onInjectPassive: (canId: number, hex: string) => void;
  onInjectUds: (rspId: number, expectedDid: number, hex: string) => void;
  frameLog: FrameLogEntry[];
  ota: OtaSnapshot;
  otaSsid: string;
  otaPass: string;
  otaUrl: string;
  otaSource: OtaSource;
  otaSimFailFirst: boolean;
  onOtaConfigChange: (ssid: string, pass: string, url: string) => void;
  onOtaSourceChange: (src: OtaSource) => void;
  onOtaSimFailFirstChange: (val: boolean) => void;
  onOtaAp: () => void;
  onOtaUrl: () => void;
  onOtaStop: () => void;
  onResetTrip: () => void;
  devBattPresent: boolean;
  devBattCharging: boolean;
  devBattPct: number;
  powerPolicy: Axp2101PowerPolicy;
  onDevBattChange: (patch: { present?: boolean; charging?: boolean; pct?: number }) => void;
  themeOverride: ThemeOverrideState;
  onThemeOverrideChange: (patch: Partial<ThemeOverrideState>) => void;
  brightnessPct: number;
  onReplayBoot: () => void;
  trafficLight: TrafficLightView;
  bleConnected: boolean;
  onBleToggle: () => void;
  onTlSendRaw: (payload: string) => void;
  onTlStartCycle: () => void;
  onTlDismiss: () => void;
  bleRemoteState: BleRemoteState;
  onBleRemotePair: () => void;
  onBleRemoteClear: () => void;
  onBleRemoteAction: (action: BleRemoteActionType) => void;
}

export function BenchPanel({
  simMode,
  onSimModeChange,
  manual,
  onManualChange,
  telemetry,
  fuel,
  fsm,
  canIdleSec,
  hourLocal,
  onHourChange,
  soundEnabled,
  onToggleSound,
  onWakeCan,
  onInjectPassive,
  onInjectUds,
  frameLog,
  ota,
  otaSsid,
  otaPass,
  otaUrl,
  otaSource,
  otaSimFailFirst,
  onOtaConfigChange,
  onOtaSourceChange,
  onOtaSimFailFirstChange,
  onOtaAp,
  onOtaUrl,
  onOtaStop,
  onResetTrip,
  devBattPresent,
  devBattCharging,
  devBattPct,
  powerPolicy,
  onDevBattChange,
  themeOverride,
  onThemeOverrideChange,
  brightnessPct,
  onReplayBoot,
  trafficLight,
  bleConnected,
  onBleToggle,
  onTlSendRaw,
  onTlStartCycle,
  onTlDismiss,
  bleRemoteState,
  onBleRemotePair,
  onBleRemoteClear,
  onBleRemoteAction,
}: BenchPanelProps) {
  const [tab, setTab] = useState<'bench' | 'can' | 'ota' | 'ble'>('bench');
  const [canKind, setCanKind] = useState<'passive' | 'uds'>('passive');
  const [selectedPassiveId, setSelectedPassiveId] = useState<number>(KOLEOS_ID_ENGINE);
  const [selectedUdsIdx, setSelectedUdsIdx] = useState<number>(0);
  const [hexPayload, setHexPayload] = useState<string>(PASSIVE_PRESETS[0].hex);
  const [showScanJson, setShowScanJson] = useState(false);
  const [tlRaw, setTlRaw] = useState<string>('R:5');
  const [tlStatusMsg, setTlStatusMsg] = useState<string>('');

  const ssidOk = otaSsidValid(otaSsid);
  const passOk = otaStaPasswordValid(otaPass);
  const urlOk = otaUrlValid(otaUrl);
  const httpsOk = otaUrlIsHttps(otaUrl);
  const otaCandidates = otaBuildCandidates(otaSource, otaUrl, DEFAULT_OTA_URL);
  const urlReady = ssidOk && otaCandidates.length > 0;
  const sleepInhibited = otaStateInhibitsSleep(ota.state);

  return (
    <div className="flex w-full max-w-[480px] lg:h-full lg:w-[440px] lg:min-h-0 flex-col rounded-2xl border border-white/10 bg-[#0D1117]/95 shadow-2xl overflow-hidden">
      {/* Header & Mode Switcher */}
      <div className="shrink-0 border-b border-white/10 px-4 py-3">
        <div className="flex items-center justify-between gap-2">
          <div className="flex items-center gap-2">
            <Car className="h-4 w-4 text-[#38BDF8]" />
            <span className="font-mono text-[12px] font-bold tracking-wider text-white">
              BENCH WORKBENCH
            </span>
          </div>
          <div className="flex items-center gap-1.5">
            <button
              type="button"
              onClick={onReplayBoot}
              title="Replay 3.0s Renault Nouvel'R boot animation"
              className="rounded-md bg-white/5 p-1.5 text-[#8E9299] hover:text-white transition cursor-pointer"
            >
              <Sparkles className="h-3.5 w-3.5" />
            </button>
            <button
              type="button"
              onClick={onToggleSound}
              title={soundEnabled ? 'Mute 880 Hz CVT chime' : 'Enable 880 Hz CVT chime'}
              className={`rounded-md p-1.5 transition cursor-pointer ${
                soundEnabled ? 'bg-[#38BDF8]/15 text-[#38BDF8]' : 'bg-white/5 text-[#8E9299] hover:text-white'
              }`}
            >
              {soundEnabled ? <Volume2 className="h-3.5 w-3.5" /> : <VolumeX className="h-3.5 w-3.5" />}
            </button>
            <button
              type="button"
              onClick={onResetTrip}
              title="Reset trip max values"
              className="rounded-md bg-white/5 p-1.5 text-[#8E9299] hover:text-white transition cursor-pointer"
            >
              <RotateCcw className="h-3.5 w-3.5" />
            </button>
          </div>
        </div>

        {/* Source mode buttons */}
        <div className="mt-3 grid grid-cols-3 gap-1.5 rounded-lg bg-black/50 p-1">
          {(
            [
              { id: 'demo', label: 'Demo Bench' },
              { id: 'manual', label: 'Manual' },
              { id: 'offline', label: 'CAN Off' },
            ] as const
          ).map((m) => (
            <button
              key={m.id}
              type="button"
              onClick={() => onSimModeChange(m.id)}
              className={`rounded-md py-1.5 font-mono text-[11px] font-semibold transition cursor-pointer ${
                simMode === m.id
                  ? m.id === 'offline'
                    ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-1 ring-[#FF3B30]/50'
                    : m.id === 'demo'
                      ? 'bg-[#F59E0B]/20 text-[#F59E0B] ring-1 ring-[#F59E0B]/50'
                      : 'bg-[#18D97A]/20 text-[#18D97A] ring-1 ring-[#18D97A]/50'
                  : 'text-[#8E9299] hover:text-white'
              }`}
            >
              {m.label}
            </button>
          ))}
        </div>
      </div>

      {/* Tabs */}
      <div className="shrink-0 grid grid-cols-4 border-b border-white/10 bg-black/30">
        {[
          { id: 'bench', label: 'Controls', icon: Activity },
          { id: 'can', label: 'CAN / UDS', icon: Terminal },
          { id: 'ota', label: 'OTA', icon: Wifi },
          { id: 'ble', label: 'BLE TL', icon: Bluetooth },
        ].map((item) => {
          const Icon = item.icon;
          const active = tab === item.id;
          return (
            <button
              key={item.id}
              type="button"
              onClick={() => setTab(item.id as 'bench' | 'can' | 'ota' | 'ble')}
              className={`flex items-center justify-center gap-1 py-2.5 font-mono text-[11px] font-semibold border-b-2 transition cursor-pointer ${
                active
                  ? 'border-[#38BDF8] text-[#38BDF8] bg-[#38BDF8]/5'
                  : 'border-transparent text-[#8E9299] hover:text-white'
              }`}
            >
              <Icon className="h-3.5 w-3.5" />
              {item.label}
            </button>
          );
        })}
      </div>

      {/* Tab Body (single page scroll on narrow viewports; internal scroll on desktop) */}
      <div className="p-4 space-y-3 lg:flex-1 lg:min-h-0 lg:overflow-y-auto">
        {/* ================= TAB 1: BENCH CONTROLS ================= */}
        {tab === 'bench' && (
          <>
            {/* FSM & Sleep state strip */}
            <div className="rounded-xl border border-white/10 bg-black/40 p-3">
              <div className="flex items-center justify-between">
                <span className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                  IGNITION / SLEEP FSM
                </span>
                <span
                  className={`font-mono text-[11px] font-bold uppercase ${
                    fsm.state === FsmState.RUNNING
                      ? 'text-[#18D97A]'
                      : fsm.state === FsmState.SUMMARY
                        ? 'text-[#F59E0B]'
                        : 'text-[#FF3B30]'
                  }`}
                >
                  {fsm.state}
                </span>
              </div>
              <div className="mt-2 flex items-center justify-between gap-2 text-[11px] font-mono text-[#8E9299]">
                <span>
                  {fsm.demoHold
                    ? 'Demo hold active'
                    : fsm.sleepHold
                      ? 'Held awake by OTA'
                      : `No CAN: ${canIdleSec.toFixed(1)}s / 10.0s`}
                </span>
                {simMode === 'offline' && (
                  <button
                    type="button"
                    onClick={onWakeCan}
                    className="rounded bg-[#18D97A]/15 px-2 py-0.5 text-[#18D97A] hover:bg-[#18D97A]/25 transition cursor-pointer"
                  >
                    Wake CAN
                  </button>
                )}
              </div>
            </div>

            {/* ClusterSkin + AmbiLightColor + Stepless Light Sensor & Dimmer */}
            {(() => {
              const resolved = resolveTheme(telemetry);
              const briInfo = computeTargetBrightness(telemetry, hourLocal);
              const dimmerVal =
                themeOverride.dimmer === 'auto'
                  ? briInfo.hasDimmer
                    ? briInfo.dimmerPct
                    : 80
                  : themeOverride.dimmer;
              return (
                <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2.5">
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                      MODE · SKIN · AMBIENT · BRIGHTNESS
                    </span>
                    <span
                      className="font-mono text-[10px] font-bold tabular-nums"
                      style={{ color: resolved.accent }}
                    >
                      {resolved.modeLabel} · {resolved.label} · {briInfo.isNight ? 'NIGHT' : 'DAY'} {Math.round(brightnessPct)}%
                    </span>
                  </div>

                  {/* Multi-Sense Drive Mode (0x45A) */}
                  <div className="grid grid-cols-6 gap-1">
                    <button
                      type="button"
                      onClick={() => onThemeOverrideChange({ driveMode: 'auto' })}
                      className={`rounded py-1 font-mono text-[9px] font-semibold cursor-pointer ${
                        themeOverride.driveMode === 'auto'
                          ? 'bg-white/20 text-white'
                          : 'bg-white/5 text-[#8E9299] hover:text-white'
                      }`}
                    >
                      AUTO
                    </button>
                    {DRIVE_MODES.map((dm) => {
                      const active =
                        themeOverride.driveMode === dm.mode ||
                        (themeOverride.driveMode === 'auto' && resolved.driveMode === dm.mode);
                      const col = AMBI_COLORS[dm.defaultColor - 1].hex;
                      return (
                        <button
                          key={dm.mode}
                          type="button"
                          onClick={() => onThemeOverrideChange({ driveMode: dm.mode })}
                          title={`${dm.label} (0x45A=${dm.mode})`}
                          className={`rounded py-1 font-mono text-[9px] font-bold transition cursor-pointer ${
                            active ? 'text-white ring-1' : 'bg-white/5 text-[#8E9299] hover:text-white'
                          }`}
                          style={
                            active
                              ? { backgroundColor: `${col}28`, borderColor: col, boxShadow: `0 0 0 1px ${col}99` }
                              : undefined
                          }
                        >
                          {dm.short}
                        </button>
                      );
                    })}
                  </div>

                  {/* ClusterSkin (0x2BE / 0x503) */}
                  <div className="grid grid-cols-5 gap-1">
                    <button
                      type="button"
                      onClick={() => onThemeOverrideChange({ skin: 'auto' })}
                      className={`rounded py-1 font-mono text-[10px] font-semibold cursor-pointer ${
                        themeOverride.skin === 'auto'
                          ? 'bg-white/20 text-white'
                          : 'bg-white/5 text-[#8E9299] hover:text-white'
                      }`}
                    >
                      AUTO
                    </button>
                    {([
                      KoleosClusterSkin.ECO,
                      KoleosClusterSkin.COMFORT,
                      KoleosClusterSkin.NORMAL,
                      KoleosClusterSkin.DYNAMIC,
                    ] as const).map((sk) => {
                      const info = SKIN_THEMES[sk];
                      const active = themeOverride.skin === sk || (themeOverride.skin === 'auto' && resolved.skin === sk);
                      return (
                        <button
                          key={sk}
                          type="button"
                          onClick={() => onThemeOverrideChange({ skin: sk })}
                          className={`rounded py-1 font-mono text-[9px] font-bold transition cursor-pointer ${
                            active ? 'text-white ring-1' : 'bg-white/5 text-[#8E9299] hover:text-white'
                          }`}
                          style={
                            active
                              ? { backgroundColor: `${resolved.accent}28`, borderColor: resolved.accent, boxShadow: `0 0 0 1px ${resolved.accent}99` }
                              : undefined
                          }
                        >
                          {info.label}
                        </button>
                      );
                    })}
                  </div>

                  {/* AmbiLightColorStatus (0x529, 5 Koleos II R-Link 2 colors) */}
                  <div className="space-y-1.5">
                    <div className="flex items-center justify-between font-mono text-[10px]">
                      <span className="text-[#8E9299]">Color (0x529 · 5 presets)</span>
                      <span className="text-white/80">
                        #{resolved.ambiIndex} {AMBI_COLORS[resolved.ambiIndex - 1].name}
                        {resolved.accentSource === 'driveMode'
                          ? ' (mode)'
                          : resolved.accentSource === 'skin'
                            ? ' (style)'
                            : ''}
                      </span>
                    </div>
                    <div className="flex items-center gap-1.5">
                      <button
                        type="button"
                        onClick={() => onThemeOverrideChange({ ambi: 'auto' })}
                        className={`h-6 rounded px-2 font-mono text-[9px] font-semibold cursor-pointer ${
                          themeOverride.ambi === 'auto'
                            ? 'bg-white/20 text-white'
                            : 'bg-white/5 text-[#8E9299] hover:text-white'
                        }`}
                      >
                        AUTO
                      </button>
                      <button
                        type="button"
                        onClick={() => onThemeOverrideChange({ ambi: 0 })}
                        className={`h-6 rounded px-2 font-mono text-[9px] font-semibold cursor-pointer ${
                          themeOverride.ambi === 0
                            ? 'bg-white/20 text-white'
                            : 'bg-white/5 text-[#8E9299] hover:text-white'
                        }`}
                      >
                        DEF
                      </button>
                      {AMBI_COLORS.map((c) => {
                        const selected =
                          themeOverride.ambi === c.index ||
                          (themeOverride.ambi === 'auto' && resolved.ambiIndex === c.index);
                        return (
                          <button
                            key={c.index}
                            type="button"
                            onClick={() => onThemeOverrideChange({ ambi: c.index })}
                            title={`#${c.index} ${c.name}`}
                            className={`h-6 flex-1 rounded-md transition cursor-pointer ${
                              selected ? 'ring-2 ring-white ring-offset-1 ring-offset-black' : 'opacity-75 hover:opacity-100'
                            }`}
                            style={{ backgroundColor: c.hex }}
                          />
                        );
                      })}
                    </div>
                  </div>

                  {/* Light Sensor + Dimmer Dial + RTC fallback */}
                  <div className="space-y-1.5 pt-0.5">
                    <div className="flex items-center justify-between gap-2">
                      <span className="font-mono text-[10px] text-[#8E9299]">Light Sensor (0x44E/0x459)</span>
                      <div className="flex gap-1">
                        {(['auto', 'day', 'night'] as const).map((m) => (
                          <button
                            key={m}
                            type="button"
                            onClick={() => onThemeOverrideChange({ light: m })}
                            className={`rounded px-2 py-0.5 font-mono text-[9px] font-bold uppercase cursor-pointer ${
                              themeOverride.light === m
                                ? m === 'night'
                                  ? 'bg-[#F59E0B]/25 text-[#F59E0B]'
                                  : 'bg-[#38BDF8]/25 text-[#38BDF8]'
                                : 'bg-white/5 text-[#8E9299] hover:text-white'
                            }`}
                          >
                            {m}
                          </button>
                        ))}
                      </div>
                    </div>
                    <div className="grid grid-cols-1 gap-2 sm:grid-cols-2">
                      <div className="space-y-1">
                        <div className="flex items-center justify-between font-mono text-[10px]">
                          <span className="text-[#8E9299]">Dimmer (0x2BE)</span>
                          <span className="flex items-center gap-1 text-white tabular-nums">
                            {themeOverride.dimmer === 'auto' ? `AUTO ${dimmerVal}%` : `${dimmerVal}%`}
                            {themeOverride.dimmer !== 'auto' && (
                              <button
                                type="button"
                                onClick={() => onThemeOverrideChange({ dimmer: 'auto' })}
                                className="text-[9px] text-[#38BDF8] hover:underline cursor-pointer"
                              >
                                auto
                              </button>
                            )}
                          </span>
                        </div>
                        <input
                          type="range"
                          min={0}
                          max={100}
                          step={5}
                          value={dimmerVal}
                          onChange={(e) => onThemeOverrideChange({ dimmer: Number(e.target.value) })}
                          className="gauge-slider w-full"
                        />
                      </div>
                      <SliderRow
                        label="RTC Hour (fallback)"
                        value={`${String(hourLocal).padStart(2, '0')}:00`}
                        min={0}
                        max={23}
                        valueNum={hourLocal}
                        onChange={onHourChange}
                      />
                    </div>
                  </div>
                </div>
              );
            })()}

            {/* Onboard AXP2101 Li-Po Battery (PR #15) */}
            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2">
              <div className="flex items-center justify-between gap-2">
                <span className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                  AXP2101 LI-PO (P1 / P3)
                </span>
                <div className="flex gap-1">
                  <button
                    type="button"
                    onClick={() => onDevBattChange({ present: !devBattPresent })}
                    className={`rounded px-2 py-0.5 font-mono text-[10px] font-semibold cursor-pointer ${
                      devBattPresent
                        ? 'bg-[#18D97A]/20 text-[#18D97A]'
                        : 'bg-white/10 text-[#8E9299]'
                    }`}
                  >
                    {devBattPresent ? 'Present' : 'Absent (--)'}
                  </button>
                  <button
                    type="button"
                    disabled={!devBattPresent}
                    onClick={() => onDevBattChange({ charging: !devBattCharging })}
                    className={`rounded px-2 py-0.5 font-mono text-[10px] font-semibold disabled:opacity-40 cursor-pointer ${
                      devBattCharging && devBattPresent
                        ? 'bg-[#38BDF8]/20 text-[#38BDF8]'
                        : 'bg-white/10 text-[#8E9299]'
                    }`}
                  >
                    {devBattCharging ? 'CHG' : 'Dischg'}
                  </button>
                </div>
              </div>
              <SliderRow
                label="Onboard Battery %"
                value={
                  !devBattPresent
                    ? '--%'
                    : devBattCharging && axp2101PolicyAllowsCharging(powerPolicy)
                      ? `${devBattPct}%+ (CHG)`
                      : devBattCharging
                        ? `${devBattPct}% (CHG PAUSED)`
                        : `${devBattPct}%`
                }
                min={0}
                max={100}
                valueNum={devBattPct}
                onChange={(v) => onDevBattChange({ pct: v, present: true })}
              />
              <div className="flex items-center justify-between gap-2 border-t border-white/5 pt-2 font-mono text-[10px]">
                <span className="text-[#8E9299]">Off-Engine Policy</span>
                <span
                  className={
                    powerPolicy === Axp2101PowerPolicy.PREFER_BATTERY
                      ? 'font-bold text-[#18D97A]'
                      : powerPolicy === Axp2101PowerPolicy.ALLOW_CHARGE
                        ? 'text-[#38BDF8]'
                        : 'font-semibold text-[#F59E0B]'
                  }
                >
                  {axp2101PowerPolicyLabel(powerPolicy)}
                </span>
              </div>
              <p className="text-[10px] leading-snug text-[#8E9299]">
                Driving allows unrestricted charging. Engine-off charges when Li-Po &lt; 20% until &gt; 50%, then pauses <span className="font-mono text-white/80">REG 0x18[1]</span> charging (10 s deep sleep stays as safeguard).
              </p>
            </div>

            {simMode !== 'manual' ? (
              <div className="rounded-xl border border-white/10 bg-black/30 p-3 space-y-2 text-[12px] text-[#8E9299]">
                {simMode === 'demo' ? (
                  <p>
                    Running <span className="font-mono text-[#F59E0B]">koleos_demo_fill</span>: sine-wave RPM/speed,
                    rear-left TPMS offline toggle every 8 s, CVT 124 °C alert every 10 s, and smooth G-meter trajectory.
                  </p>
                ) : (
                  <p>
                    CAN bus silence simulated. After 10 s, <span className="font-mono text-white">koleos_fsm</span> displays
                    the 2.5 s Shutdown Summary, fades out over 1.0 s, and enters deep sleep (unless held awake by OTA on P5).
                  </p>
                )}
                <div className="flex items-center justify-between pt-1 font-mono text-[11px] text-[#8E9299]">
                  <span>Fuel Filter (3s MA):</span>
                  <span className={fuel.showDashes ? 'text-[#FF3B30]' : fuel.red ? 'text-[#FF3B30]' : fuel.amber ? 'text-[#F59E0B]' : 'text-[#18D97A]'}>
                    {fuel.showDashes ? '-- (stale)' : `${fuel.liters.toFixed(1)} L (${fuel.percent.toFixed(0)}%)`}
                  </span>
                </div>
                <button
                  type="button"
                  onClick={() => onSimModeChange('manual')}
                  className="w-full rounded-lg bg-[#38BDF8]/15 py-1.5 font-mono text-[11px] font-semibold text-[#38BDF8] hover:bg-[#38BDF8]/25 transition cursor-pointer"
                >
                  Switch to Manual Sliders
                </button>
              </div>
            ) : (
              <div className="space-y-3">
                <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                  <SliderRow
                    label="Speed"
                    value={`${Math.round(manual.speedKmh)} km/h`}
                    min={0}
                    max={200}
                    valueNum={manual.speedKmh}
                    onChange={(v) => onManualChange({ speedKmh: v })}
                  />
                  <SliderRow
                    label="Engine RPM"
                    value={`${Math.round(manual.rpm)} rpm`}
                    min={0}
                    max={6500}
                    step={50}
                    valueNum={manual.rpm}
                    onChange={(v) => onManualChange({ rpm: v })}
                  />
                </div>
                <div className="space-y-1.5">
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-mono text-[11px] text-[#8E9299]">Gear / Ign</span>
                    <div className="flex flex-wrap gap-1">
                      {[
                        KoleosGear.P,
                        KoleosGear.R,
                        KoleosGear.N,
                        KoleosGear.D,
                        KoleosGear.S,
                      ].map((g) => (
                        <button
                          key={g}
                          type="button"
                          onClick={() => onManualChange({ gear: g })}
                          className={`h-7 min-w-[30px] rounded px-1.5 font-mono text-[11px] font-bold cursor-pointer ${
                            manual.gear === g
                              ? 'bg-[#38BDF8]/25 text-[#38BDF8] ring-1 ring-[#38BDF8]/60'
                              : 'bg-white/5 text-[#8E9299] hover:text-white'
                          }`}
                        >
                          {gearLabel(g)}
                        </button>
                      ))}
                      <button
                        type="button"
                        onClick={() =>
                          onManualChange(
                            manual.rpm < 200
                              ? { rpm: 850, speedKmh: 0, gear: KoleosGear.D }
                              : { rpm: 0, speedKmh: 0, gear: KoleosGear.P },
                          )
                        }
                        className={`h-7 rounded px-2 font-mono text-[11px] font-bold cursor-pointer ring-1 transition ${
                          manual.rpm < 200
                            ? 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                            : 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        }`}
                        title="Toggle engine shutdown (RPM 0 + P -> P6) or restart (RPM 850 + D -> P1)"
                      >
                        {manual.rpm < 200 ? '点火 Start' : '熄火 Stop'}
                      </button>
                    </div>
                  </div>
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-mono text-[11px] text-[#8E9299]">Manual (P8)</span>
                    <div className="flex flex-wrap gap-1">
                      {[
                        KoleosGear.M1,
                        KoleosGear.M2,
                        KoleosGear.M3,
                        KoleosGear.M4,
                        KoleosGear.M5,
                        KoleosGear.M6,
                        KoleosGear.M7,
                      ].map((g) => (
                        <button
                          key={g}
                          type="button"
                          onClick={() => onManualChange({ gear: g })}
                          className={`h-7 min-w-[30px] rounded px-1.5 font-mono text-[11px] font-bold cursor-pointer ${
                            manual.gear === g
                              ? 'bg-[#F59E0B]/25 text-[#F59E0B] ring-1 ring-[#F59E0B]/60'
                              : 'bg-white/5 text-[#8E9299] hover:text-white'
                          }`}
                        >
                          {gearLabel(g)}
                        </button>
                      ))}
                    </div>
                  </div>
                </div>
                <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                  <SliderRow
                    label="Coolant Temp"
                    value={`${manual.coolantC}°C`}
                    min={50}
                    max={120}
                    valueNum={manual.coolantC}
                    onChange={(v) => onManualChange({ coolantC: v })}
                  />
                  <SliderRow
                    label="CVT Oil Temp"
                    value={`${manual.cvtOilC}°C`}
                    min={40}
                    max={135}
                    valueNum={manual.cvtOilC}
                    onChange={(v) => onManualChange({ cvtOilC: v })}
                  />
                </div>
                <SliderRow
                  label={`Fuel Level (${KOLEOS_TANK_CAPACITY_L} L tank)`}
                  value={manual.dropFuelFrame ? 'DROPPED' : `${manual.fuelL.toFixed(0)} L (${Math.round((manual.fuelL / KOLEOS_TANK_CAPACITY_L) * 100)}%)`}
                  min={0}
                  max={KOLEOS_TANK_CAPACITY_L}
                  valueNum={Math.min(manual.fuelL, KOLEOS_TANK_CAPACITY_L)}
                  onChange={(v) => onManualChange({ fuelL: v, dropFuelFrame: false })}
                />
                <div className="flex gap-2">
                  <button
                    type="button"
                    onClick={() => onManualChange({ dropFuelFrame: !manual.dropFuelFrame })}
                    className={`flex-1 rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.dropFuelFrame
                        ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.dropFuelFrame ? 'Resume 0x44E Fuel' : 'Drop 0x44E (test --)'}
                  </button>
                  <button
                    type="button"
                    onClick={() => onManualChange({ rlOffline: !manual.rlOffline })}
                    className={`flex-1 rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.rlOffline
                        ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.rlOffline ? 'RL TPMS Offline' : 'Set RL Offline'}
                  </button>
                </div>
                <div className="grid grid-cols-3 gap-2">
                  <button
                    type="button"
                    onClick={() => onManualChange({ brakePressed: !manual.brakePressed })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.brakePressed
                        ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.brakePressed ? 'Brake ON' : 'Brake'}
                  </button>
                  <button
                    type="button"
                    onClick={() => onManualChange({ seatbeltUnfastened: !manual.seatbeltUnfastened })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.seatbeltUnfastened
                        ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.seatbeltUnfastened ? 'Belt OFF' : 'Seatbelt'}
                  </button>
                  <button
                    type="button"
                    onClick={() => onManualChange({ epbApplied: !manual.epbApplied })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.epbApplied
                        ? 'bg-[#FF3B30]/20 text-[#FF3B30] ring-[#FF3B30]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.epbApplied ? 'EPB ON' : 'EPB'}
                  </button>
                </div>
                <div className="grid grid-cols-2 gap-2">
                  <button
                    type="button"
                    onClick={() => onManualChange({ turnLeftOn: !manual.turnLeftOn })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.turnLeftOn
                        ? 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.turnLeftOn ? '<- Left ON' : '<- Left Turn'}
                  </button>
                  <button
                    type="button"
                    onClick={() => onManualChange({ turnRightOn: !manual.turnRightOn })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.turnRightOn
                        ? 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                        : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                    }`}
                  >
                    {manual.turnRightOn ? 'Right ON ->' : 'Right Turn ->'}
                  </button>
                </div>
                <div className="grid grid-cols-4 gap-2">
                  {([
                    { mode: 0 as const, label: 'Cruise OFF' },
                    { mode: 1 as const, label: 'Cruise ON' },
                    { mode: 2 as const, label: 'Limiter' },
                  ]).map((opt) => (
                    <button
                      key={opt.mode}
                      type="button"
                      onClick={() => onManualChange({ cruiseMode: opt.mode })}
                      className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                        manual.cruiseMode === opt.mode
                          ? opt.mode === 1
                            ? 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                            : opt.mode === 2
                              ? 'bg-[#F59E0B]/20 text-[#F59E0B] ring-[#F59E0B]/50'
                              : 'bg-white/15 text-white ring-white/30'
                          : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                      }`}
                    >
                      {opt.label}
                    </button>
                  ))}
                  <button
                    type="button"
                    onClick={() => onManualChange({ startStopOff: !manual.startStopOff })}
                    className={`rounded-lg py-1.5 font-mono text-[11px] font-semibold ring-1 transition cursor-pointer ${
                      manual.startStopOff
                        ? 'bg-[#F59E0B]/20 text-[#F59E0B] ring-[#F59E0B]/50'
                        : 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                    }`}
                  >
                    {manual.startStopOff ? 'A-Stop OFF' : 'A-Stop ON'}
                  </button>
                </div>
                <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                  <SliderRow
                    label="Battery Voltage"
                    value={`${manual.voltageV.toFixed(1)} V`}
                    min={11.0}
                    max={15.2}
                    step={0.1}
                    valueNum={manual.voltageV}
                    onChange={(v) => onManualChange({ voltageV: v })}
                  />
                  <SliderRow
                    label="Steering Angle"
                    value={`${manual.steerDeg >= 0 ? '+' : ''}${manual.steerDeg}°`}
                    min={-45}
                    max={45}
                    valueNum={manual.steerDeg}
                    onChange={(v) => onManualChange({ steerDeg: v })}
                  />
                  <SliderRow
                    label="Lateral G (P4)"
                    value={`${manual.latG >= 0 ? '+' : ''}${manual.latG.toFixed(2)} g`}
                    min={-1.5}
                    max={1.5}
                    step={0.05}
                    valueNum={manual.latG}
                    onChange={(v) => onManualChange({ latG: v })}
                  />
                  <SliderRow
                    label="Longitudinal G (P4)"
                    value={`${manual.lonG >= 0 ? '+' : ''}${manual.lonG.toFixed(2)} g`}
                    min={-1.5}
                    max={1.5}
                    step={0.05}
                    valueNum={manual.lonG}
                    onChange={(v) => onManualChange({ lonG: v })}
                  />
                </div>
              </div>
            )}
          </>
        )}

        {/* ================= TAB 2: CAN / UDS INJECTOR ================= */}
        {tab === 'can' && (
          <div className="space-y-3">
            <div className="grid grid-cols-2 gap-1.5 rounded-lg bg-black/50 p-1">
              <button
                type="button"
                onClick={() => {
                  setCanKind('passive');
                  const preset = PASSIVE_PRESETS.find((p) => p.id === selectedPassiveId) ?? PASSIVE_PRESETS[0];
                  setHexPayload(preset.hex);
                }}
                className={`rounded-md py-1.5 font-mono text-[11px] font-semibold cursor-pointer ${
                  canKind === 'passive' ? 'bg-[#38BDF8]/20 text-[#38BDF8]' : 'text-[#8E9299]'
                }`}
              >
                Passive Frame
              </button>
              <button
                type="button"
                onClick={() => {
                  setCanKind('uds');
                  setHexPayload(UDS_PRESETS[selectedUdsIdx].hex);
                }}
                className={`rounded-md py-1.5 font-mono text-[11px] font-semibold cursor-pointer ${
                  canKind === 'uds' ? 'bg-[#F59E0B]/20 text-[#F59E0B]' : 'text-[#8E9299]'
                }`}
              >
                UDS 0x22 Resp
              </button>
            </div>

            {canKind === 'passive' ? (
              <select
                value={selectedPassiveId}
                onChange={(e) => {
                  const id = Number(e.target.value);
                  setSelectedPassiveId(id);
                  const found = PASSIVE_PRESETS.find((p) => p.id === id);
                  if (found) setHexPayload(found.hex);
                }}
                className="w-full rounded-lg border border-white/10 bg-black/60 px-3 py-2 font-mono text-[12px] text-white outline-none focus:border-[#38BDF8]"
              >
                {PASSIVE_PRESETS.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.label}
                  </option>
                ))}
              </select>
            ) : (
              <select
                value={selectedUdsIdx}
                onChange={(e) => {
                  const idx = Number(e.target.value);
                  setSelectedUdsIdx(idx);
                  setHexPayload(UDS_PRESETS[idx].hex);
                }}
                className="w-full rounded-lg border border-white/10 bg-black/60 px-3 py-2 font-mono text-[12px] text-white outline-none focus:border-[#F59E0B]"
              >
                {UDS_PRESETS.map((u, i) => (
                  <option key={i} value={i}>
                    {u.label}
                  </option>
                ))}
              </select>
            )}

            <div>
              <label className="mb-1 block font-mono text-[10px] tracking-wider text-[#8E9299]">
                8-BYTE HEX PAYLOAD (BIG-ENDIAN)
              </label>
              <div className="flex gap-2">
                <input
                  type="text"
                  value={hexPayload}
                  onChange={(e) => setHexPayload(e.target.value)}
                  className="flex-1 rounded-lg border border-white/10 bg-black/60 px-3 py-2 font-mono text-[12px] text-[#38BDF8] uppercase outline-none focus:border-[#38BDF8]"
                />
                <button
                  type="button"
                  onClick={() => {
                    if (canKind === 'passive') {
                      onInjectPassive(selectedPassiveId, hexPayload);
                    } else {
                      const u = UDS_PRESETS[selectedUdsIdx];
                      onInjectUds(u.rspId, u.did, hexPayload);
                    }
                  }}
                  className="rounded-lg bg-[#38BDF8] px-3 py-2 font-mono text-[11px] font-bold text-black hover:bg-[#7DD3FC] transition cursor-pointer"
                >
                  Inject
                </button>
              </div>
              <p className="mt-1.5 text-[11px] text-[#8E9299]">
                Injecting switches to Manual mode so frames are not overwritten. Passive samples hold priority over UDS fallback for 1.0 s.
              </p>
            </div>

            {/* Decoded log */}
            <div className="rounded-xl border border-white/10 bg-black/50 p-2.5">
              <div className="mb-2 flex items-center justify-between">
                <span className="flex items-center gap-1.5 font-mono text-[10px] tracking-wider text-[#8E9299]">
                  <Radio className="h-3 w-3 text-[#18D97A]" />
                  DECODE LOG ({telemetry.frameCount} RX)
                </span>
                <span className="font-mono text-[10px] text-[#8E9299]">
                  {KOLEOS_UDS_JOBS.length} UDS JOBS
                </span>
              </div>
              {frameLog.length === 0 ? (
                <div className="py-4 text-center font-mono text-[11px] text-[#8E9299]">
                  Send a CAN or UDS frame above to inspect decoding.
                </div>
              ) : (
                <div className="space-y-1.5 max-h-[160px] overflow-y-auto">
                  {frameLog.map((e) => (
                    <div
                      key={e.id}
                      className="rounded-md bg-[#0D1117] px-2 py-1.5 font-mono text-[10px] leading-relaxed"
                    >
                      <div className="flex items-center justify-between">
                        <span className={e.source === 'PASSIVE' ? 'text-[#38BDF8]' : 'text-[#F59E0B]'}>
                          {e.source} {e.canIdHex}
                        </span>
                        <span className="text-[#8E9299]">{e.ts}</span>
                      </div>
                      <div className="text-white/70">{e.dataHex}</div>
                      <div className={e.ok ? 'text-[#18D97A]' : 'text-[#FF3B30]'}>{e.result}</div>
                    </div>
                  ))}
                </div>
              )}
            </div>
          </div>
        )}

        {/* ================= TAB 3: OTA VALIDATOR ================= */}
        {tab === 'ota' && (
          <div className="space-y-3">
            <div className="flex items-center justify-between rounded-lg border border-white/10 bg-black/40 px-3 py-2 font-mono text-[11px]">
              <span className="flex items-center gap-1.5 text-[#8E9299]">
                <ShieldCheck className="h-3.5 w-3.5 text-[#38BDF8]" />
                Sleep Inhibit
              </span>
              <span className={sleepInhibited ? 'font-bold text-[#F59E0B]' : 'text-[#8E9299]'}>
                {sleepInhibited ? 'ACTIVE (OTA running)' : 'OFF'}
              </span>
            </div>

            <div className="space-y-2">
              <ValidatedInput
                label="Station SSID (1-32 ASCII)"
                value={otaSsid}
                onChange={(v) => onOtaConfigChange(v, otaPass, otaUrl)}
                valid={ssidOk}
                hint={ssidOk ? 'Valid SSID' : 'Empty or >32 chars / non-ASCII'}
              />
              <ValidatedInput
                label="Wi-Fi Password (open or 8-63 ASCII)"
                value={otaPass}
                onChange={(v) => onOtaConfigChange(otaSsid, v, otaUrl)}
                valid={passOk}
                hint={otaPass.length === 0 ? 'Open network allowed' : passOk ? 'Valid WPA2 key' : 'Must be 0 or 8-63 chars'}
              />
              <div className="space-y-1">
                <label className="block font-mono text-[10px] tracking-wider text-[#8E9299]">
                  Download Source / Mirror
                </label>
                <select
                  value={otaSource}
                  disabled={ota.active}
                  onChange={(e) => onOtaSourceChange(Number(e.target.value) as OtaSource)}
                  className="w-full rounded-lg border border-white/15 bg-black/60 px-2.5 py-2 font-mono text-[11px] text-white outline-none focus:border-[#38BDF8] disabled:opacity-50"
                >
                  {OTA_SOURCE_ORDER.map((src) => (
                    <option key={src} value={src}>
                      {otaSourceDisplay(src)}
                    </option>
                  ))}
                </select>
                <div className="space-y-1 rounded-lg border border-white/10 bg-black/40 p-2 font-mono text-[10px]">
                  <div className="flex items-center justify-between text-[#8E9299]">
                    <span>ACTIVE URL ORDER ({otaCandidates.length})</span>
                    <label className="flex items-center gap-1.5 text-[#F59E0B] cursor-pointer">
                      <input
                        type="checkbox"
                        checked={otaSimFailFirst}
                        onChange={(e) => onOtaSimFailFirstChange(e.target.checked)}
                        className="accent-[#F59E0B]"
                      />
                      Sim 1st fail
                    </label>
                  </div>
                  {otaCandidates.map((u, idx) => (
                    <div key={u} className="truncate text-white/75" title={u}>
                      <span className="text-[#38BDF8]">{idx + 1}.</span> {otaUrlHost(u)}
                    </div>
                  ))}
                </div>
              </div>
              <ValidatedInput
                label="Custom / Default Firmware URL"
                value={otaUrl}
                onChange={(v) => onOtaConfigChange(otaSsid, otaPass, v)}
                valid={urlOk}
                hint={
                  !urlOk
                    ? 'Invalid http(s):// URL'
                    : httpsOk
                      ? 'Valid HTTPS OTA URL (used first in AUTO if custom)'
                      : 'Valid HTTP (non-TLS) URL'
                }
                placeholder={DEFAULT_OTA_URL}
              />
            </div>

            <div className="grid grid-cols-3 gap-2">
              <button
                type="button"
                onClick={onOtaAp}
                className="rounded-lg bg-[#38BDF8]/15 py-2 font-mono text-[11px] font-bold text-[#38BDF8] ring-1 ring-[#38BDF8]/40 hover:bg-[#38BDF8]/25 cursor-pointer"
              >
                Start AP
              </button>
              <button
                type="button"
                onClick={onOtaUrl}
                className="rounded-lg bg-[#F59E0B]/15 py-2 font-mono text-[11px] font-bold text-[#F59E0B] ring-1 ring-[#F59E0B]/40 hover:bg-[#F59E0B]/25 cursor-pointer"
              >
                URL OTA
              </button>
              <button
                type="button"
                disabled={!ota.active}
                onClick={onOtaStop}
                className="rounded-lg bg-[#FF3B30]/15 py-2 font-mono text-[11px] font-bold text-[#FF3B30] ring-1 ring-[#FF3B30]/40 hover:bg-[#FF3B30]/25 disabled:opacity-35 disabled:cursor-not-allowed cursor-pointer"
              >
                Stop
              </button>
            </div>

            <div className="rounded-lg border border-white/10 bg-black/40 p-2.5">
              <div className="flex items-center justify-between">
                <span className="font-mono text-[10px] tracking-wider text-[#8E9299]">
                  URL OTA READY: {urlReady ? 'YES' : 'NO'}
                </span>
                <button
                  type="button"
                  onClick={() => setShowScanJson((s) => !s)}
                  className="font-mono text-[10px] text-[#38BDF8] hover:underline cursor-pointer"
                >
                  {showScanJson ? 'Hide scan JSON' : 'Test AP scan dedup/sort'}
                </button>
              </div>
              {showScanJson && (
                <pre className="mt-2 overflow-x-auto rounded bg-black/70 p-2 font-mono text-[10px] text-[#18D97A]">
                  {otaScanJson(SAMPLE_SCAN_APS)}
                </pre>
              )}
            </div>
          </div>
        )}

        {/* ================= TAB 4: BLE TRAFFIC LIGHT ================= */}
        {tab === 'ble' && (
          <div className="space-y-3">
            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2.5">
              <div className="flex items-center justify-between">
                <span className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                  BLE PHONE LINK (ESP32-S3 NIMBLE)
                </span>
                <button
                  type="button"
                  onClick={onBleToggle}
                  className={`rounded-md px-2.5 py-1 font-mono text-[10px] font-bold transition cursor-pointer ring-1 ${
                    bleConnected
                      ? 'bg-[#18D97A]/20 text-[#18D97A] ring-[#18D97A]/50'
                      : 'bg-white/5 text-[#8E9299] ring-white/10 hover:text-white'
                  }`}
                >
                  {bleConnected ? 'CONNECTED' : 'DISCONNECTED'}
                </button>
              </div>
              <div className="grid grid-cols-2 gap-2 font-mono text-[11px]">
                <div className="rounded-lg bg-black/60 p-2 border border-white/5">
                  <div className="text-[9px] text-[#8E9299]">PHASE</div>
                  <div
                    className={`mt-0.5 font-bold ${
                      trafficLight.phase === TrafficLightPhase.PREEMPT_RED
                        ? 'text-[#FF3B30]'
                        : trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                          ? 'text-[#18D97A]'
                          : trafficLight.phase === TrafficLightPhase.WAIT
                            ? 'text-[#F59E0B]'
                            : 'text-white'
                    }`}
                  >
                    {trafficLightPhaseLabel(trafficLight.phase)}
                  </div>
                </div>
                <div className="rounded-lg bg-black/60 p-2 border border-white/5">
                  <div className="text-[9px] text-[#8E9299]">PREEMPT / COUNTDOWN</div>
                  <div className="mt-0.5 font-bold text-white tabular-nums">
                    {trafficLight.preempt ? 'ACTIVE' : 'OFF'}
                    {trafficLight.phase === TrafficLightPhase.PREEMPT_GREEN
                      ? ` - ${trafficLight.greenHoldLeftMs}ms`
                      : trafficLight.remainingSec > 0
                        ? ` - ${trafficLight.remainingSec}s`
                        : ''}
                  </div>
                </div>
              </div>
              <p className="font-mono text-[10px] leading-relaxed text-[#8E9299]">
                ESP32-S3 has built-in BLE 5.0 (NimBLE). ESP32-S2 has no Bluetooth hardware.
                Preempts all pages when red countdown is 5s or less; holds green GO for 1.0s.
              </p>
            </div>

            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2">
              <div className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                QUICK PUSH ACTIONS
              </div>
              <button
                type="button"
                onClick={() => {
                  onTlStartCycle();
                  setTlStatusMsg('Started 8s red -> 5s flash -> 1s GO demo');
                }}
                className="w-full rounded-lg bg-[#38BDF8]/20 py-2 font-mono text-[11px] font-bold text-[#38BDF8] ring-1 ring-[#38BDF8]/50 hover:bg-[#38BDF8]/30 transition cursor-pointer"
              >
                Cycle 8s Red -&gt; 5s Flash -&gt; 1s GO
              </button>
              <div className="grid grid-cols-2 gap-1.5">
                <button
                  type="button"
                  onClick={() => {
                    onTlSendRaw('R:12');
                    setTlStatusMsg('Sent R:12 (wait pill)');
                  }}
                  className="rounded-lg bg-[#F59E0B]/15 py-1.5 font-mono text-[11px] font-semibold text-[#F59E0B] ring-1 ring-[#F59E0B]/40 hover:bg-[#F59E0B]/25 transition cursor-pointer"
                >
                  Red 12s (Wait)
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onTlSendRaw('R:5');
                    setTlStatusMsg('Sent R:5 (preempt red flash)');
                  }}
                  className="rounded-lg bg-[#FF3B30]/20 py-1.5 font-mono text-[11px] font-semibold text-[#FF3B30] ring-1 ring-[#FF3B30]/50 hover:bg-[#FF3B30]/30 transition cursor-pointer"
                >
                  Red 5s (Preempt)
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onTlSendRaw('G');
                    setTlStatusMsg('Sent G (1s green GO hold)');
                  }}
                  className="rounded-lg bg-[#18D97A]/20 py-1.5 font-mono text-[11px] font-semibold text-[#18D97A] ring-1 ring-[#18D97A]/50 hover:bg-[#18D97A]/30 transition cursor-pointer"
                >
                  Green Now (1s GO)
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onTlDismiss();
                    setTlStatusMsg('Cleared traffic-light alert');
                  }}
                  className="rounded-lg bg-white/5 py-1.5 font-mono text-[11px] font-semibold text-[#8E9299] ring-1 ring-white/10 hover:text-white transition cursor-pointer"
                >
                  Cancel / Clear
                </button>
              </div>
            </div>

            {/* BLE 5.3 HID Remote Simulator (Central 0x1812) */}
            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2">
              <div className="flex items-center justify-between">
                <span className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                  BLE 5.3 HID REMOTE (0x1812)
                </span>
                <span
                  className={`font-mono text-[10px] font-bold ${
                    bleRemoteState === BleRemoteState.READY
                      ? 'text-[#18D97A]'
                      : bleRemoteState === BleRemoteState.UNPAIRED
                        ? 'text-[#8E9299]'
                        : 'text-[#F59E0B]'
                  }`}
                >
                  {bleRemoteState === BleRemoteState.READY
                    ? 'PAIRED READY'
                    : bleRemoteState === BleRemoteState.PAIRING
                      ? 'PAIRING SCAN...'
                      : bleRemoteState === BleRemoteState.SEARCHING
                        ? 'SEARCHING BOND'
                        : bleRemoteState === BleRemoteState.CONNECTING
                          ? 'CONNECTING'
                          : 'UNPAIRED'}
                </span>
              </div>
              <div className="grid grid-cols-2 gap-1.5">
                <button
                  type="button"
                  onClick={onBleRemotePair}
                  className="rounded-lg bg-[#38BDF8]/15 py-1.5 font-mono text-[11px] font-semibold text-[#38BDF8] ring-1 ring-[#38BDF8]/40 hover:bg-[#38BDF8]/25 transition cursor-pointer"
                >
                  Pair Remote (60s)
                </button>
                <button
                  type="button"
                  disabled={bleRemoteState === BleRemoteState.UNPAIRED}
                  onClick={onBleRemoteClear}
                  className="rounded-lg bg-white/5 py-1.5 font-mono text-[11px] font-semibold text-[#8E9299] ring-1 ring-white/10 hover:text-white disabled:opacity-40 transition cursor-pointer"
                >
                  Forget Bond
                </button>
              </div>
              <div className="grid grid-cols-3 gap-1.5">
                <button
                  type="button"
                  onClick={() => onBleRemoteAction(BleRemoteActionType.PREV_PAGE)}
                  className="rounded-lg bg-white/10 py-1.5 font-mono text-[11px] font-bold text-white hover:bg-white/20 transition cursor-pointer"
                >
                  ◀ Prev
                </button>
                <button
                  type="button"
                  onClick={() => onBleRemoteAction(BleRemoteActionType.HOME_P1)}
                  className="rounded-lg bg-[#F59E0B]/15 py-1.5 font-mono text-[11px] font-bold text-[#F59E0B] ring-1 ring-[#F59E0B]/40 hover:bg-[#F59E0B]/25 transition cursor-pointer"
                >
                  Home P1
                </button>
                <button
                  type="button"
                  onClick={() => onBleRemoteAction(BleRemoteActionType.NEXT_PAGE)}
                  className="rounded-lg bg-white/10 py-1.5 font-mono text-[11px] font-bold text-white hover:bg-white/20 transition cursor-pointer"
                >
                  Next ▶
                </button>
              </div>
              <div className="font-mono text-[10px] leading-snug text-[#8E9299]">
                Supports standard BLE 5.3 HID remotes (Next/Prev/Vol+/Vol-/Play/Arrows/Swipe) + GATT RX (<span className="text-white">NEXT</span>, <span className="text-white">PREV</span>, <span className="text-white">HOME</span>, <span className="text-white">P1..P8</span>).
              </div>
            </div>

            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-2">
              <div className="font-mono text-[10px] tracking-widest text-[#8E9299]">
                RAW BLE RX PAYLOAD
              </div>
              <div className="flex gap-1.5">
                <input
                  type="text"
                  value={tlRaw}
                  onChange={(e) => setTlRaw(e.target.value)}
                  placeholder='R:5, NEXT, PREV, P3, {"page":"next"}'
                  className="flex-1 rounded-lg border border-white/10 bg-black/60 px-2.5 py-1.5 font-mono text-[11px] text-white outline-none focus:border-[#38BDF8]"
                />
                <button
                  type="button"
                  onClick={() => {
                    const rcmd = parseBleRemoteCmd(tlRaw);
                    const parsed = parseTrafficLightPacket(tlRaw);
                    if (!rcmd && !parsed) {
                      setTlStatusMsg('Invalid payload (try R:5, G, NEXT, PREV, HOME, P1..P8)');
                      return;
                    }
                    onTlSendRaw(tlRaw);
                    setTlStatusMsg(`Sent: ${tlRaw.trim()}`);
                  }}
                  className="rounded-lg bg-[#38BDF8] px-3 py-1.5 font-mono text-[11px] font-bold text-black hover:bg-[#7DD3FC] transition cursor-pointer"
                >
                  Send
                </button>
              </div>
              {tlStatusMsg && (
                <div className="font-mono text-[10px] text-[#38BDF8]">{tlStatusMsg}</div>
              )}
              <div className="font-mono text-[10px] text-[#8E9299]">
                Supports TL (<span className="text-white">R:5</span>,{' '}
                <span className="text-white">G</span>, <span className="text-white">C</span>) &amp;
                Page (<span className="text-white">NEXT</span>, <span className="text-white">PREV</span>,{' '}
                <span className="text-white">HOME</span>, <span className="text-white">P1..P8</span>).
              </div>
            </div>

            <div className="rounded-xl border border-white/10 bg-black/40 p-3 space-y-1.5 font-mono text-[10px]">
              <div className="tracking-widest text-[#8E9299]">GATT PROFILE</div>
              <div className="flex justify-between gap-2">
                <span className="text-[#8E9299]">Name</span>
                <span className="text-white select-all">{KOLEOS_BLE_DEVICE_NAME}</span>
              </div>
              <div className="space-y-0.5 pt-1">
                <div className="text-[#8E9299]">Service UUID</div>
                <div className="break-all text-white/90 select-all">{KOLEOS_BLE_SERVICE_UUID}</div>
              </div>
              <div className="space-y-0.5">
                <div className="text-[#8E9299]">RX Write UUID</div>
                <div className="break-all text-[#38BDF8] select-all">{KOLEOS_BLE_RX_CHAR_UUID}</div>
              </div>
              <div className="space-y-0.5">
                <div className="text-[#8E9299]">TX Notify UUID</div>
                <div className="break-all text-[#18D97A] select-all">{KOLEOS_BLE_TX_CHAR_UUID}</div>
              </div>
            </div>
          </div>
        )}
      </div>
    </div>
  );
}

function SliderRow({
  label,
  value,
  min,
  max,
  step = 1,
  valueNum,
  onChange,
}: {
  label: string;
  value: string;
  min: number;
  max: number;
  step?: number;
  valueNum: number;
  onChange: (v: number) => void;
}) {
  return (
    <div className="space-y-1">
      <div className="flex items-center justify-between font-mono text-[11px]">
        <span className="text-[#8E9299]">{label}</span>
        <span className="text-white tabular-nums">{value}</span>
      </div>
      <input
        type="range"
        min={min}
        max={max}
        step={step}
        value={valueNum}
        onChange={(e) => onChange(Number(e.target.value))}
        className="gauge-slider w-full"
      />
    </div>
  );
}

function ValidatedInput({
  label,
  value,
  onChange,
  valid,
  hint,
  placeholder,
}: {
  label: string;
  value: string;
  onChange: (v: string) => void;
  valid: boolean;
  hint: string;
  placeholder?: string;
}) {
  return (
    <div>
      <div className="mb-1 flex items-center justify-between font-mono text-[10px]">
        <span className="text-[#8E9299]">{label}</span>
        <span className={valid ? 'text-[#18D97A]' : 'text-[#FF3B30]'}>{hint}</span>
      </div>
      <input
        type="text"
        value={value}
        placeholder={placeholder}
        onChange={(e) => onChange(e.target.value)}
        className={`w-full rounded-lg border bg-black/60 px-2.5 py-1.5 font-mono text-[11px] text-white outline-none transition ${
          valid ? 'border-white/10 focus:border-[#38BDF8]' : 'border-[#FF3B30]/60'
        }`}
      />
    </div>
  );
}
