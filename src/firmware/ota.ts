// Faithful TypeScript port of firmware/components/koleos_ota/koleos_ota_logic.c

export const KOLEOS_OTA_SSID_MAX = 32;
export const KOLEOS_OTA_PASS_MAX = 64;
export const KOLEOS_OTA_URL_MAX = 256;
export const KOLEOS_OTA_SCAN_KEEP_MAX = 20;
export const DEFAULT_OTA_URL =
  'https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin';
export const OTA_URL_EO_COM =
  'https://edgeone.gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_HK_COM =
  'https://hk.gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_MONLOR =
  'https://gh.monlor.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_J8 =
  'https://gh.j8.work/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_CDN_ORG =
  'https://cdn.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_WGETLA =
  'https://wget.la/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_NXNOW =
  'https://gh.nxnow.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_FASTGIT =
  'https://fastgit.cc/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_DPIK =
  'https://gh.dpik.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_EDGEONE =
  'https://edgeone.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_GHORG =
  'https://gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_GHFAST =
  'https://ghfast.top/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_GHPROXY =
  'https://gh-proxy.com/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_GHNET =
  'https://ghproxy.net/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_HKGH =
  'https://hk.gh-proxy.org/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_AKAMS =
  'https://github.akams.cn/https://github.com/maowenniao/obd_can/releases/download/firmware-latest/koleos_obd_gauge.bin';
export const OTA_URL_GITHUB = DEFAULT_OTA_URL;

export enum OtaState {
  IDLE = 'IDLE',
  STARTING = 'STARTING',
  AP_READY = 'AP_READY',
  CONNECTING = 'CONNECTING',
  DOWNLOADING = 'DOWNLOADING',
  FLASHING = 'FLASHING',
  REBOOTING = 'REBOOTING',
  DONE = 'DONE',
  ERROR = 'ERROR',
}

export enum OtaSource {
  AUTO = 0,
  GHFAST = 1,
  GHPROXY = 2,
  GITHUB = 3,
  CUSTOM = 4,
  EDGEONE = 5,
  GHORG = 6,
  GHNET = 7,
  HKGH = 8,
  AKAMS = 9,
  EO_COM = 10,
  HK_COM = 11,
  MONLOR = 12,
  J8 = 13,
  CDN_ORG = 14,
  WGETLA = 15,
  NXNOW = 16,
  FASTGIT = 17,
  DPIK = 18,
}

export const OTA_SOURCE_ORDER: OtaSource[] = [
  OtaSource.AUTO,
  OtaSource.GHFAST,
  OtaSource.GHPROXY,
  OtaSource.GITHUB,
  OtaSource.CUSTOM,
  OtaSource.EDGEONE,
  OtaSource.GHORG,
  OtaSource.GHNET,
  OtaSource.HKGH,
  OtaSource.AKAMS,
  OtaSource.EO_COM,
  OtaSource.HK_COM,
  OtaSource.MONLOR,
  OtaSource.J8,
  OtaSource.CDN_ORG,
  OtaSource.WGETLA,
  OtaSource.NXNOW,
  OtaSource.FASTGIT,
  OtaSource.DPIK,
];

export enum TimeSyncSrc {
  NONE = 0,
  NTP = 1,
  AP = 2,
}

export enum TimeSyncState {
  NOT_SYNCED = 0,
  SYNCING = 1,
  SYNCED_RTC = 2,
  SYNCED_NTP = 3,
  SYNCED_AP = 4,
}

export interface OtaSnapshot {
  state: OtaState;
  source: OtaSource;
  version: string;
  slot: 'ota_0' | 'ota_1';
  info: string;
  ip?: string;
  progress: number;
  wifiOn: boolean;
  active: boolean;
  timeSynced?: boolean;
  timeSyncing?: boolean;
  timeSyncSrc?: TimeSyncSrc;
}

export interface OtaScanAp {
  ssid: string;
  rssi: number;
  auth: boolean;
}

function isPrintableAscii(code: number): boolean {
  return code >= 0x20 && code <= 0x7e;
}

function hasSpaceOrCtrl(s: string): boolean {
  for (let i = 0; i < s.length; i++) {
    const c = s.charCodeAt(i);
    if (c <= 0x20 || c === 0x7f) return true;
  }
  return false;
}

export function otaSsidValid(ssid: string): boolean {
  if (!ssid || ssid.length === 0 || ssid.length > KOLEOS_OTA_SSID_MAX) return false;
  for (let i = 0; i < ssid.length; i++) {
    if (!isPrintableAscii(ssid.charCodeAt(i))) return false;
  }
  return true;
}

export function otaStaPasswordValid(password: string): boolean {
  if (password.length === 0) return true; // open network
  if (password.length < 8 || password.length > 63) return false;
  for (let i = 0; i < password.length; i++) {
    if (!isPrintableAscii(password.charCodeAt(i))) return false;
  }
  return true;
}

export function otaUrlValid(url: string): boolean {
  if (!url || url.length < 10 || url.length > KOLEOS_OTA_URL_MAX) return false;
  let host = '';
  if (url.startsWith('https://')) host = url.slice(8);
  else if (url.startsWith('http://')) host = url.slice(7);
  else return false;
  if (!host || host[0] === '/' || host[0] === ':') return false;
  if (hasSpaceOrCtrl(url)) return false;
  return true;
}

export function otaUrlIsHttps(url: string): boolean {
  return url.startsWith('https://');
}

export function otaClampProgress(percent: number): number {
  return Math.max(0, Math.min(100, Math.round(percent)));
}

export function otaStateInhibitsSleep(state: OtaState): boolean {
  switch (state) {
    case OtaState.STARTING:
    case OtaState.AP_READY:
    case OtaState.CONNECTING:
    case OtaState.DOWNLOADING:
    case OtaState.FLASHING:
    case OtaState.REBOOTING:
      return true;
    default:
      return false;
  }
}

export function otaTransitionOk(from: OtaState, to: OtaState): boolean {
  if (from === to) return true;
  if (to === OtaState.ERROR) return from !== OtaState.REBOOTING;
  if (to === OtaState.IDLE) return from !== OtaState.FLASHING && from !== OtaState.REBOOTING;
  switch (from) {
    case OtaState.IDLE:
    case OtaState.DONE:
    case OtaState.ERROR:
      return to === OtaState.STARTING;
    case OtaState.STARTING:
      return to === OtaState.AP_READY || to === OtaState.CONNECTING;
    case OtaState.AP_READY:
      return to === OtaState.FLASHING;
    case OtaState.CONNECTING:
      return to === OtaState.DOWNLOADING;
    case OtaState.DOWNLOADING:
      return to === OtaState.FLASHING;
    case OtaState.FLASHING:
      return to === OtaState.REBOOTING || to === OtaState.DONE;
    case OtaState.REBOOTING:
      return to === OtaState.DONE;
    default:
      return false;
  }
}

export function otaStateLabel(state: OtaState): string {
  switch (state) {
    case OtaState.IDLE: return 'IDLE';
    case OtaState.STARTING: return 'STARTING';
    case OtaState.AP_READY: return 'AP READY';
    case OtaState.CONNECTING: return 'CONNECTING';
    case OtaState.DOWNLOADING: return 'DOWNLOADING';
    case OtaState.FLASHING: return 'FLASHING';
    case OtaState.REBOOTING: return 'REBOOTING';
    case OtaState.DONE: return 'DONE';
    case OtaState.ERROR: return 'ERROR';
  }
}

export function otaConfigReadyForUrl(ssid: string, url: string): boolean {
  return otaSsidValid(ssid) && otaUrlValid(url);
}

export function otaSourceNext(src: OtaSource): OtaSource {
  const idx = OTA_SOURCE_ORDER.indexOf(src);
  if (idx < 0 || idx + 1 >= OTA_SOURCE_ORDER.length) return OtaSource.AUTO;
  return OTA_SOURCE_ORDER[idx + 1];
}

export function otaSourceLabel(src: OtaSource): string {
  switch (src) {
    case OtaSource.AUTO: return 'AUTO';
    case OtaSource.GHFAST: return 'GHFAST';
    case OtaSource.GHPROXY: return 'GHPROXY';
    case OtaSource.GITHUB: return 'GITHUB';
    case OtaSource.CUSTOM: return 'CUSTOM';
    case OtaSource.EDGEONE: return 'EDGEONE';
    case OtaSource.GHORG: return 'GH-ORG';
    case OtaSource.GHNET: return 'GH-NET';
    case OtaSource.HKGH: return 'HK-PROXY';
    case OtaSource.AKAMS: return 'AKAMS';
    case OtaSource.EO_COM: return 'EO-COM';
    case OtaSource.HK_COM: return 'HK-COM';
    case OtaSource.MONLOR: return 'MONLOR';
    case OtaSource.J8: return 'GH-J8';
    case OtaSource.CDN_ORG: return 'CDN-ORG';
    case OtaSource.WGETLA: return 'WGET-LA';
    case OtaSource.NXNOW: return 'NXNOW';
    case OtaSource.FASTGIT: return 'FASTGIT';
    case OtaSource.DPIK: return 'DPIK';
  }
}

export function otaSourceDisplay(src: OtaSource): string {
  return src === OtaSource.AUTO ? 'AUTO (FALLBACK)' : otaSourceLabel(src);
}

export function otaUrlHost(url: string): string {
  let s = url;
  if (s.startsWith('https://')) s = s.slice(8);
  else if (s.startsWith('http://')) s = s.slice(7);
  const end = s.search(/[/?]/);
  return end >= 0 ? s.slice(0, end) : s;
}

export function otaBuildCandidates(
  src: OtaSource,
  customUrl: string,
  defaultUrl: string = OTA_URL_GITHUB,
): string[] {
  const gh = otaUrlValid(defaultUrl) ? defaultUrl : OTA_URL_GITHUB;
  const out: string[] = [];
  const push = (u: string) => {
    if (!otaUrlValid(u) || out.length >= 19 || out.includes(u)) return;
    out.push(u);
  };

  switch (src) {
    case OtaSource.EO_COM:
      push(OTA_URL_EO_COM);
      break;
    case OtaSource.HK_COM:
      push(OTA_URL_HK_COM);
      break;
    case OtaSource.MONLOR:
      push(OTA_URL_MONLOR);
      break;
    case OtaSource.J8:
      push(OTA_URL_J8);
      break;
    case OtaSource.CDN_ORG:
      push(OTA_URL_CDN_ORG);
      break;
    case OtaSource.WGETLA:
      push(OTA_URL_WGETLA);
      break;
    case OtaSource.NXNOW:
      push(OTA_URL_NXNOW);
      break;
    case OtaSource.FASTGIT:
      push(OTA_URL_FASTGIT);
      break;
    case OtaSource.DPIK:
      push(OTA_URL_DPIK);
      break;
    case OtaSource.EDGEONE:
      push(OTA_URL_EDGEONE);
      break;
    case OtaSource.GHORG:
      push(OTA_URL_GHORG);
      break;
    case OtaSource.GHFAST:
      push(OTA_URL_GHFAST);
      break;
    case OtaSource.GHPROXY:
      push(OTA_URL_GHPROXY);
      break;
    case OtaSource.GHNET:
      push(OTA_URL_GHNET);
      break;
    case OtaSource.HKGH:
      push(OTA_URL_HKGH);
      break;
    case OtaSource.AKAMS:
      push(OTA_URL_AKAMS);
      break;
    case OtaSource.GITHUB:
      push(gh);
      break;
    case OtaSource.CUSTOM:
      push(otaUrlValid(customUrl) ? customUrl : gh);
      break;
    case OtaSource.AUTO:
    default:
      if (
        otaUrlValid(customUrl) &&
        customUrl !== gh &&
        customUrl !== OTA_URL_GITHUB &&
        customUrl !== OTA_URL_EO_COM &&
        customUrl !== OTA_URL_HK_COM &&
        customUrl !== OTA_URL_MONLOR &&
        customUrl !== OTA_URL_J8 &&
        customUrl !== OTA_URL_CDN_ORG &&
        customUrl !== OTA_URL_WGETLA &&
        customUrl !== OTA_URL_NXNOW &&
        customUrl !== OTA_URL_FASTGIT &&
        customUrl !== OTA_URL_DPIK &&
        customUrl !== OTA_URL_EDGEONE &&
        customUrl !== OTA_URL_GHORG &&
        customUrl !== OTA_URL_GHFAST &&
        customUrl !== OTA_URL_GHPROXY &&
        customUrl !== OTA_URL_GHNET &&
        customUrl !== OTA_URL_HKGH &&
        customUrl !== OTA_URL_AKAMS
      ) {
        push(customUrl);
      }
      push(OTA_URL_EO_COM);
      push(OTA_URL_HK_COM);
      push(OTA_URL_MONLOR);
      push(OTA_URL_J8);
      push(OTA_URL_GHPROXY);
      push(OTA_URL_CDN_ORG);
      push(OTA_URL_GHORG);
      push(OTA_URL_HKGH);
      push(OTA_URL_WGETLA);
      push(OTA_URL_NXNOW);
      push(OTA_URL_FASTGIT);
      push(OTA_URL_GHNET);
      push(OTA_URL_DPIK);
      push(OTA_URL_EDGEONE);
      push(OTA_URL_GHFAST);
      push(OTA_URL_AKAMS);
      push(gh);
      break;
  }
  return out;
}

export function otaScanNormalize(aps: OtaScanAp[], keepMax = KOLEOS_OTA_SCAN_KEEP_MAX): OtaScanAp[] {
  const bySsid = new Map<string, OtaScanAp>();
  for (const ap of aps) {
    if (!ap.ssid) continue;
    const ssid = ap.ssid.slice(0, KOLEOS_OTA_SSID_MAX);
    const prev = bySsid.get(ssid);
    if (!prev || ap.rssi > prev.rssi) {
      bySsid.set(ssid, { ...ap, ssid });
    }
  }
  const sorted = Array.from(bySsid.values()).sort((a, b) => b.rssi - a.rssi);
  return keepMax > 0 ? sorted.slice(0, keepMax) : sorted;
}

export function otaScanJson(aps: OtaScanAp[]): string {
  return JSON.stringify(otaScanNormalize(aps));
}

export function otaResolveTimeSync(
  rtcValid: boolean,
  timeSyncing = false,
  src: TimeSyncSrc = TimeSyncSrc.NONE,
): TimeSyncState {
  if (timeSyncing) return TimeSyncState.SYNCING;
  if (!rtcValid) return TimeSyncState.NOT_SYNCED;
  if (src === TimeSyncSrc.NTP) return TimeSyncState.SYNCED_NTP;
  if (src === TimeSyncSrc.AP) return TimeSyncState.SYNCED_AP;
  return TimeSyncState.SYNCED_RTC;
}

export function otaTimeSyncLabel(st: TimeSyncState): string {
  switch (st) {
    case TimeSyncState.SYNCING:
      return 'SYNCING TIME...';
    case TimeSyncState.SYNCED_NTP:
      return 'TIME SYNCED - NTP';
    case TimeSyncState.SYNCED_AP:
      return 'TIME SYNCED - AP';
    case TimeSyncState.SYNCED_RTC:
      return 'TIME SYNCED - RTC';
    case TimeSyncState.NOT_SYNCED:
    default:
      return 'TIME NOT SYNCED';
  }
}

export function otaTimeIsSynced(st: TimeSyncState): boolean {
  return (
    st === TimeSyncState.SYNCED_RTC ||
    st === TimeSyncState.SYNCED_NTP ||
    st === TimeSyncState.SYNCED_AP
  );
}
