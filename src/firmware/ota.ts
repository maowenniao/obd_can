// Faithful TypeScript port of firmware/components/koleos_ota/koleos_ota_logic.c

export const KOLEOS_OTA_SSID_MAX = 32;
export const KOLEOS_OTA_PASS_MAX = 64;
export const KOLEOS_OTA_URL_MAX = 256;
export const KOLEOS_OTA_SCAN_KEEP_MAX = 20;
export const DEFAULT_OTA_URL =
  'https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin';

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

export interface OtaSnapshot {
  state: OtaState;
  version: string;
  slot: 'ota_0' | 'ota_1';
  info: string;
  progress: number;
  wifiOn: boolean;
  active: boolean;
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
