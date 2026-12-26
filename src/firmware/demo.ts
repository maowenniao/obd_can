// Faithful TypeScript port of firmware/components/koleos_demo/koleos_demo.c

import { imuDemoG, imuFilterPushVehicle, ImuFilter } from './imu';
import {
  KoleosGear,
  KOLEOS_TIRE_COUNT,
  KOLEOS_TIRE_RL,
  KOLEOS_TPMS_OFFLINE_RAW,
  noteTelemetryRx,
  updateTripMax,
  VehicleTelemetry,
} from './protocol';

export function demoFill(t: VehicleTelemetry, imuFilter: ImuFilter, nowMs: number): void {
  const sec = nowMs / 1000.0;
  const wave = Math.sin(sec * 0.7);
  const wave2 = Math.sin(sec * 0.35 + 1.2);

  noteTelemetryRx(t, nowMs * 1000);

  t.rpm = { valid: true, value: 900.0 + (wave + 1.0) * 1600.0 };
  t.accelPct = { valid: true, value: 12.0 + (wave + 1.0) * 18.0 };
  t.torqueNm = { valid: true, value: 40.0 + wave * 50.0 };
  t.speedKmh = { valid: true, value: 48.0 + wave2 * 22.0 };

  t.wheelFlRpm = { valid: true, value: t.speedKmh.value * 8.0 };
  t.wheelFrRpm = { valid: true, value: t.speedKmh.value * 8.0 };
  t.wheelRlRpm = { valid: true, value: t.speedKmh.value * 8.0 };
  t.wheelRrRpm = { valid: true, value: t.speedKmh.value * 8.0 };

  t.steerDeg = { valid: true, value: wave2 * 35.0 };
  t.steerRateDps = { valid: true, value: Math.cos(sec * 0.35 + 1.2) * 12.0 };
  t.gearValid = true;
  t.gear = KoleosGear.D;
  t.coolantC = { valid: true, value: 88.0 + wave * 4.0 };
  t.fuelInjMm3 = { valid: true, value: 20.0 + (wave + 1.0) * 8.0 };
  t.fuelRateLph = { valid: false, value: 0 };
  t.odometerKm = { valid: true, value: 48210 };
  t.fuelRawL = { valid: true, value: 38.0 + wave * 0.4 };

  for (let i = 0; i < KOLEOS_TIRE_COUNT; i++) {
    t.tire[i] = {
      online: true,
      pressureValid: true,
      tempValid: true,
      pressureRaw: 168,
      pressureBar: 2.3 + 0.02 * i,
      tempC: 28.0 + i,
      status: 0,
    };
  }
  // Exercise the offline TPMS path on the rear-left sensor every 8 s.
  if (Math.floor(nowMs / 8000) % 2 === 1) {
    t.tire[KOLEOS_TIRE_RL].online = false;
    t.tire[KOLEOS_TIRE_RL].pressureValid = false;
    t.tire[KOLEOS_TIRE_RL].pressureRaw = KOLEOS_TPMS_OFFLINE_RAW;
    t.tire[KOLEOS_TIRE_RL].tempValid = false;
    t.tire[KOLEOS_TIRE_RL].status = 1;
  }

  t.batterySocPct = { valid: true, value: 82.0 };
  t.moduleVoltageV = { valid: true, value: 14.1 + wave * 0.15 };
  // Periodically cross the CVT warning threshold so the P1 badge can be tapped.
  t.cvtOilC = { valid: true, value: Math.floor(nowMs / 10000) % 2 === 1 ? 124.0 : 86.0 };

  // Cycle all 5 Multi-Sense drive modes, skins, ambient colors, day/night sensor, and dimmer every 10 s.
  const phase = Math.floor(nowMs / 10000) % 5;
  const demoThemes = [
    { mode: 1 as const, skin: 0, ambi: 1, night: false, dimmer: 80 }, // ECO: S1 + Green
    { mode: 2 as const, skin: 1, ambi: 3, night: false, dimmer: 85 }, // COMFORT: S2 + Blue
    { mode: 3 as const, skin: 2, ambi: 5, night: false, dimmer: 80 }, // NEUTRAL: S3 + Gold
    { mode: 4 as const, skin: 3, ambi: 2, night: true, dimmer: 90 },  // SPORT: S4 + Red
    { mode: 5 as const, skin: 2, ambi: 4, night: true, dimmer: 65 },  // PERSO: S3 + Purple
  ];
  const th = demoThemes[phase];
  t.driveModeValid = true;
  t.driveMode = th.mode;
  t.clusterSkinValid = true;
  t.clusterSkin = th.skin;
  t.ambiColorValid = th.ambi !== 0;
  t.ambiColor = th.ambi;
  t.ambiIntensityPct = { valid: true, value: 80 };
  t.dayNightValid = true;
  t.isNight = th.night;
  t.dimmerPct = { valid: true, value: th.dimmer };

  // Demo telltale warnings on P1 (brake follows deceleration slope).
  t.brakeValid = true;
  t.brakePressed = Math.cos(sec * 0.35 + 1.2) < -0.35;
  t.seatbeltValid = true;
  t.seatbeltUnfastened = Math.floor(nowMs / 4000) % 4 === 1;
  t.epbValid = true;
  t.epbApplied = Math.floor(nowMs / 4000) % 4 === 2;
  t.turnLeftValid = true;
  t.turnLeftOn = Math.floor(nowMs / 4000) % 4 === 0;
  t.turnRightValid = true;
  t.turnRightOn = Math.floor(nowMs / 4000) % 4 === 2;

  const cruisePhase = Math.floor(nowMs / 6000) % 3;
  t.cruiseValid = true;
  t.cruiseMode = cruisePhase === 0 ? 1 : cruisePhase === 1 ? 2 : 0;
  t.startStopValid = true;
  t.startStopOff = Math.floor(nowMs / 5000) % 2 === 1;

  const [lat, lon] = imuDemoG(nowMs);
  imuFilterPushVehicle(imuFilter, lat, lon);
  t.latG = imuFilter.latG;
  t.lonG = imuFilter.lonG;
  t.totalG = imuFilter.totalG;
  t.peakLatG = imuFilter.peakLatG;
  t.peakLonG = imuFilter.peakLonG;
  t.peakTotalG = imuFilter.peakTotalG;
  t.imuValid = true;

  updateTripMax(t);
}
