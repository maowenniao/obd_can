# Koleos II OBD-II digital gauge

ESP-IDF firmware for a 2019 Dongfeng Renault Koleos II (HZG / CMF) real-time OBD-II gauge on the Waveshare ESP32-S3-Touch-AMOLED-1.75 (466×466 round AMOLED).

This tree is meant to be opened in Cursor with the official Espressif ESP-IDF extension. It is embedded firmware, not a web app.

## Hardware

| Item | Detail |
| --- | --- |
| MCU board | Waveshare ESP32-S3-Touch-AMOLED-1.75, 16 MB flash, 8 MB octal PSRAM |
| Display | CO5300 QSPI AMOLED, 466×466 |
| Touch / PMU / IMU / RTC | Shared I2C on **GPIO 14 SCL / GPIO 15 SDA**. Do not reuse these pins. |
| CAN transceiver | SN65HVD230 (3.3 V) or TJA1051T/3 (VIO=3.3 V, VCC=5 V). **Remove the module 120 Ω terminator** so the vehicle bus stays ~60 Ω. |
| TWAI | GPIO 17 TX → CTX, GPIO 18 RX → CRX, plus 3V3 and GND |
| Power | Wide-input buck (≤30 V), 1 A PTC + SMBJ18CA TVS, 5.0 V into VBUS |
| OBD-II | Pin 6 CAN-H (500 kbps, 11-bit), pin 14 CAN-L, pin 16 +12 V, pins 4/5 GND |

GPIO 17/18 are the expansion-header pins on the standard / `-B` board. On the `-G` GNSS variant those pins may be routed to the LC76G; confirm the fitted UART jumpers before wiring TWAI.

### Board pin map (on-board, do not steal)

| Function | Pins |
| --- | --- |
| LCD QSPI | D0–D3 = GPIO 4/5/6/7, CLK = 38, CS = 12, RST = 39, TE = 13 |
| Touch CST9217 | I2C 14/15, INT = 11, RST = 40, addr 0x5A |
| AXP2101 | I2C 0x34 |
| QMI8658 | I2C 0x6B, INT2 = GPIO 21 |
| PCF85063 RTC | I2C 0x51 |
| ES8311 | I2C 0x18, I2S MCLK 42 / BCLK 9 / WS 45 / DOUT 8, PA 46 |

## Build and flash

Requires ESP-IDF 5.5 or newer with the ESP32-S3 toolchain. The Waveshare BSP `3.0.1` needs IDF ≥ 5.5. This tree is developed and verified against **ESP-IDF 6.0.2**.

> **The repository path contains a space** (`D:\VS PROJECT\obd_can`). ESP-IDF's
> linker-fragment generation splits a `;`-separated list on the unescaped space,
> which breaks the build with
> `ninja: error: 'D:/VS', needed by 'esp-idf/esp_system/ld/sections.ld'`.
> Use `firmware/tools/build.ps1`, which keeps the CMake binary directory on a
> space-free path. See [docs/dev-environment.md](docs/dev-environment.md) for the
> full local setup (tool locations, environment variables, WSL host tests).

```bash
. $IDF_PATH/export.sh
idf.py set-target esp32s3
idf.py build
idf.py -p PORT flash monitor
```

On Windows:

```powershell
.\firmware\tools\build.ps1
.\firmware\tools\build.ps1 -Flash -Port COM3
```

Cursor / VS Code: install the Espressif ESP-IDF extension, open this folder, select the `esp32s3` target, then Build / Flash.

`CONFIG_KOLEOS_DEMO_MODE` defaults to **on** so the UI can run on the bench without a car. Demo mode also feeds a smooth synthetic G-force trajectory so the P4 ball animates without driving. Turn demo mode off in `idf.py menuconfig` → *Koleos II OBD gauge* before in-vehicle use.

`CONFIG_KOLEOS_DIAG_HEX_LOG` prints raw frames for `0x15C`, `0x29A`, `0x411`, `0x44E`, `0x549`, BCM `0x745/0x765`, TCM `0x7E1/0x7E9`, ECM `0x7E0/0x7E8`, and USM `0x74D/0x76D`. When a BCM `22 41 02` response arrives, the four slot-position bytes are logged so the slot-to-wheel order can be confirmed on the car.

## CI / Prebuilt Firmware Releases

GitHub Actions workflow `.github/workflows/build-firmware.yml` runs host unit tests and builds ESP32-S3 firmware with official ESP-IDF 6.0.2. Pull requests upload workflow artifacts. Pushes to `main`, `v*` tags, and manual `workflow_dispatch` publish GitHub Releases.

- `koleos_obd_gauge.bin` — P5 OTA image for `http://192.168.4.1/` or URL OTA. URL OTA defaults to `https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin`.
- `koleos_obd_gauge_merged.bin` — single USB full-flash image starting at `0x0`:

```bash
esptool.py --chip esp32s3 write_flash 0x0 koleos_obd_gauge_merged.bin
```

Rolling builds from `main` are published as the `firmware-latest` release.

### Host unit tests (no ESP-IDF, no hardware)

```bash
cmake -S host_tests -B /tmp/koleos-host-tests
cmake --build /tmp/koleos-host-tests
/tmp/koleos-host-tests/koleos_host_tests
```

or:

```bash
make -C host_tests test
```

On Windows there is no native GCC in this environment, so run them inside WSL:

```powershell
wsl -d Ubuntu-24.04 -- bash -lc "cd '/mnt/d/VS PROJECT/obd_can/firmware/host_tests' && make CC=gcc test"
```

The tests cover every passive decoder, ISO-TP / UDS `0x22` parsing, bit packing, offset and sentinel values, multi-ECU arbitration, the fuel moving average, missing-fuel `--` behaviour, the 10 s CAN-timeout → summary → sleep state machine, QMI8658 raw-to-g scaling, tare/gravity removal, EMA filtering, peak-hold/reset, G-Meter coordinate clamping, the demo G-force trajectory, OTA URL/SSID validation, progress clamping, state transitions, sleep-inhibit logic, SoftAP scan JSON escaping plus SSID dedup/sort, and AXP2101 register decode plus P1/P3 battery formatting.

## Board drivers

`components/koleos_board` initializes the real Waveshare hardware:

| Device | Driver |
| --- | --- |
| CO5300 466×466 AMOLED + CST9217 touch | `waveshare/esp32_s3_touch_amoled_1_75` 3.0.1 (`bsp_display_start_with_config`, 180° MADCTL + inverted touch mirrors) |
| Shared I2C GPIO 14/15 | BSP `bsp_i2c_init` |
| AXP2101 | Local I2C driver on the shared bus, chip-id `0x4A`, VBAT ADC, fuel-gauge `%` from `0xA4` |
| QMI8658 | `koleos_imu` on the shared BSP I2C bus, `waveshare/qmi8658` 2.0.2, address `0x6B`, ±4 g |
| PCF85063 | `waveshare/pcf85063a` 2.1.0, address `0x51` |
| ES8311 + NS4150B | BSP `bsp_audio_codec_speaker_init` |

LVGL flush, touch input, and the LVGL task come from the BSP / `esp_lvgl_adapter`. The Waveshare BSP starts the shared I2C master on GPIO 14/15 and does not initialize AXP2101. `koleos_board` adds the AXP2101 device on that existing `i2c_master_bus_handle_t` and never creates a second driver on those pins. The fuel gauge (`REG 0x18` bit 3) and battery detect (`REG 0x68` bit 0) are enabled without changing DCDC/LDO rails. `ui_task` samples STATUS1/`0x00`, STATUS2/`0x01`, and battery percent/`0xA4` every 1.5 s, and skips the read while `koleos_ui_input_busy()` so CST9217 swipes keep the bus. Demo mode still reads the real onboard Li-Po. A missing battery, I2C error, or percent `> 100` is invalid and the UI shows `--%`. The panel is mounted upside-down, so `koleos_board_init()` rotates the CO5300 180° with MADCTL `0xC0` and inverts the CST9217 `mirror_x`/`mirror_y` flags from the BSP defaults. Brightness uses CO5300 command `0x51`. P3 roll/pitch and the P4 G-Meter come from QMI8658 accelerometer samples. The IMU driver reuses the BSP I2C handle and does not re-init GPIO 14/15. Day/night brightness reads the RTC hour. Alert chimes play an 880 Hz tone through ES8311.

The first flash of a physical board still needs on-hardware confirmation of touch orientation, speaker volume, and RTC time. This tree has not been run on the Waveshare board.

## Architecture

- **Core 0:** TWAI RX task + UDS `0x22` scheduler (250 ms) updating a mutex-protected `vehicle_telemetry_t`, `last_rx_us`, and trip maxima.
- **Core 1:** LVGL UI, gestures, QMI8658 sampling, G-Meter filtering, threshold alerts, ES8311 chime triggers.
- Protocol decode (`koleos_protocol`), fuel filter (`koleos_fuel`), sleep FSM (`koleos_fsm`), and IMU math (`koleos_imu_math`) have **no ESP-IDF dependency**.

Ignition-off sequence: 10 consecutive seconds with no CAN frames → 2.5 s trip summary (max coolant, max CVT oil, battery voltage) → fade to black → stop/uninstall TWAI → GPIO 18 ext0 wake → `esp_deep_sleep_start()`. While P5 OTA is active the sleep path is held off.

## Firmware OTA

The 16 MB flash uses a dual-OTA partition table (`ota_0` / `ota_1`, 4 MB each) with bootloader rollback. After `koleos_board_init()` succeeds, the running image is marked valid. Wi-Fi is not started at boot.

- **AP OTA:** SoftAP `Koleos-OBD-OTA` (password `12345678`) and `http://192.168.4.1/` for `.bin` upload. SoftAP runs in APSTA so the page can scan nearby networks; pick a Station SSID from the list or type a hidden SSID, then save password and firmware URL to NVS namespace `koleos_ota`.
- **URL OTA:** joins the saved station network and downloads with `esp_https_ota`. If NVS has no custom URL, the default is `https://github.com/maowenniao/obd_can/releases/latest/download/koleos_obd_gauge.bin`. If SSID is empty, the screen shows `SET WIFI & URL IN AP`.
- **STOP:** shuts down the HTTP server and Wi-Fi and returns to idle.

## UI

Palette: background `#000000`, normal `#18D97A` / `#38BDF8`, secondary `#8E9299`, amber `#F59E0B`, red `#FF3B30`.

| Gesture | Action |
| --- | --- |
| Horizontal swipe | P1 / P2 / P3 / P4 / P5 |
| Double-tap | Return to P1 |
| Tap CVT rim badge | Jump to P3 |
| Tap ZERO or long-press G-Meter dial | Tare mount angle and clear peak G |
| P5 AP OTA / URL OTA / STOP | Start SoftAP upload, start STA URL flash, or shut Wi-Fi down |

All five pages stay inside the 466×466 circular safe zone. Labels are English only.

- **P1 Main:** outer RPM arc `0–6500` filled by rpm, colored by speed (green at 0 km/h, blue at 80, yellow at 120, red from 160); status line, 128 px speed, `km/h`, cyan gear badge, coolant and fuel readouts, footer voltage, odometer, and onboard Li-Po percent (`14.0V | 48210 km | 85%`, `85%+` while charging, `--%` if absent). CVT oil stays off P1 unless over threshold, then a tappable `CVT` badge opens P3.
- **P2 TPMS:** `TPMS` title, cyan top-down SUV wireframe, and borderless inward FL/FR/RL/RR readouts. Each wheel shows the name, a 36 px pressure value, and `bar` plus `°C`. Normal pressure is green, low/high/hot is amber, and an offline wheel shows `--` with `OFFLINE` in red. Footer: `TPMS OK`, `CHECK PRESSURE`, or `SENSOR OFFLINE`.
- **P3:** `TELEMETRY & POWER`, attitude crosshair with pitch/roll, steering arc, amber battery card, cyan CVT/load card. The amber card keeps the 12 V module voltage and car SOC on the first line and shows the onboard pack as `DEV 85%` / `DEV 85% CHG` / `DEV --%` (red `<20%`, amber `20–35%`, green `>=35%`, cyan while charging).
- **P4 G-Meter:** radar dial with `0.5G` / `1.0G` / `1.5G` rings, `ACCEL`/`BRAKE`/`L`/`R` axes, live ball coloured by magnitude, fading trail, `TOTAL` / `LAT` / `LON` / `PEAK` readouts, and a `ZERO` pill.
- **P5 OTA:** `OTA UPDATE`, firmware version and running slot, status badge, progress bar, and `AP OTA` / `URL OTA` / `STOP`. Wi-Fi stays off until a P5 start button is pressed.
- **Trip summary:** dimmed backdrop and English card `TRIP SUMMARY` / `COOLANT MAX` / `CVT MAX` / `BATTERY`.

Day/night brightness uses the RTC hour when available (dim 20:00–06:00).

## Fuel

- Tank capacity default: **58.0 L** (`KOLEOS_TANK_CAPACITY_L` in `koleos_fuel.h` and Kconfig).
- Fuel percent = litres / capacity.
- 3 s moving average on `0x44E` (inside the required 2–5 s window) to suppress slosh.
- Missing or invalid frames show `--`. The filter never zeros the tank or raises a false low-fuel alarm from a dropout.
- Below 15% amber; below 8% red with a locked numeric display.

## Protocol reference (500 kbps, 11-bit, big-endian)

Verified against the 2019 Koleos II 2.0L China 6 (xZJ / CMF1) matrix `15_40__CAN_V_M5H_v6.0` and the matching DDT4ALL ECU files. Byte index `i` is 0-based. Bit fields start at the MSB of the start byte and skip `bitoffset` bits. DDT4ALL UDS decode is `(raw×step+offset)/divideby`, big-endian, with `d0` at response index 3 after `62 XX XX`.

Passive samples stay preferred for 1 s. UDS values fill a signal only when that passive sample has not been seen.

### Passive frames

| CAN ID | Signal | Position | Formula | Unit |
| --- | --- | --- | --- | --- |
| 0x15C | EngineRPM | i0–1, 16-bit | raw×0.125 | rpm |
| 0x15C | MeanEffTorque | i2, 12-bit | raw×0.5−400 | Nm |
| 0x15C | RawSensor | i5, 10-bit | raw×0.125 | % |
| 0x15A | PowerTrainSetPoint | i2, 10-bit | raw×0.125 | % |
| 0x0E1 | SteeringWheelAngle | i0–1, 16-bit | raw×0.1−3276.7 | deg |
| 0x0E1 | SteeringWheelRotationSpeed | i2–3, 16-bit | raw×0.1−3276.7 | deg/s |
| 0x29A | WheelSpeed_F_R / F_L | i0–1 / i2–3 | raw×0.0417 | rpm |
| 0x29A | VehicleSpeed | i4–5 | raw×0.01 | km/h |
| 0x1DE | WheelSpeed_R_L / R_R | i0–1 / i2–3 | raw×0.0417 | rpm |
| 0x1DE | FourWheelReferenceSpeed | i4–5 | raw×0.01 | km/h |
| 0x18D | GearLeverPosition | i5, bitoffset 4, 4-bit | 0 P, 1 R, 2 N, 3 D, 11 manual, 15 unavailable | enum |
| 0x194 | CurrentRangePosition | i4, bitoffset 5, 3-bit | 0 P, 1 R, 2 N, 3 D, 4 M, 7 unavailable | enum |
| 0x41F | ATCVT_RangeIndication | i0, 5-bit, bitoffset 0 | 1 P, 2 R, 3 N, 4 D, 5 S, 6 L, 16–23 M1–M8 | enum |
| 0x411 | EngineCoolantTemp | i0 | raw−40 | °C |
| 0x412 | FuelConsumption | i0 | raw×80 | mm3 |
| 0x36F | MemorizedDistanceTotalizer | i0–2, 24-bit | raw | km |
| 0x44E | FuelLevelDisplayed | i4, bitoffset 1, 7-bit | raw | L |
| 0x549 | TPMS status RR/RL/FR/FL | i0 bitoffset 2 / 5; i1 bitoffset 0 / 3; 3-bit | 0 OK, 1 no pressure info, 5 puncture, 6 underpressure | enum |
| 0x549 | TPMS pressure FL/FR/RL/RR | i2 / i3 / i4 / i5 | raw×30 mbar = raw×0.03 bar | bar |
| 0x224 | SOCBattery14V | i2, bitoffset 2, 6-bit | raw×0.5+69 | % |
| 0x450 | BatteryVoltage | i1 | raw×0.06+6 | V |
| 0x3A8 | GearboxOilTemperature | i0 | raw−40 | °C |

Instantaneous fuel rate in L/h is **N/A**. The passive matrix broadcasts injection quantity on `0x412` in mm3, not L/h. `0x573` DistanceTotalizer is listed as 28-bit raw×0.01 km, but the verified file gives no byte offset, so it is not decoded. Odometer uses `0x36F`.

`0x15C` RawSensor is stored as accelerator percent. The matrix name does not say pedal; confirm on the car.

### Active UDS ISO 15765-4 service 0x22 (interval ≥ 250 ms)

Single-frame request: `03 22 DID_H DID_L 00 00 00 00`. Positive response: PCI length, `0x62`, DID echo, payload. Negative (`0x7F`) and malformed frames are rejected.

| ECU | Req / Rsp | DID | Signal | Decode |
| --- | --- | --- | --- | --- |
| TCM | 0x7E1 / 0x7E9 | `22 11 0C` | CVT oil temp | d0−40 °C |
| TCM | 0x7E1 / 0x7E9 | `22 11 19` | Gear display | 1 P, 2 R, 3 N, 4 D, 5 S, 6 L, 16–23 M1–M8 |
| BCM | 0x745 / 0x765 | `22 80 0A/12/19/20` | TPMS pressure slots 0–3 | 16-bit raw×7.5 mBar = raw×0.0075 bar |
| BCM | 0x745 / 0x765 | `22 80 0B/13/1A/21` | TPMS temp slots 0–3 | d0−30 °C |
| BCM | 0x745 / 0x765 | `22 40 EE` | 4-wheel TPMS status | 4 raw bytes, no CMF1 enum |
| BCM | 0x745 / 0x765 | `22 41 02` | 4-wheel TPMS slot position | 4 raw bytes; log when hex diag is on |
| USM | 0x74D / 0x76D | `22 60 37` | Battery SOC | 16-bit raw×0.01 % |
| USM | 0x74D / 0x76D | `22 60 05` | Battery voltage | 16-bit raw×0.001 V |
| ECM | 0x7E0 / 0x7E8 | `22 12 01` | RPM fallback | 16-bit raw×12.5 rpm |
| ECM | 0x7E0 / 0x7E8 | `22 11 01` | Coolant fallback | d0−50 °C |
| ECM | 0x7E0 / 0x7E8 | `22 11 03` | Battery voltage fallback | d0×0.08 V |
| ECM | 0x7E0 / 0x7E8 | `22 11 7C` | Pedal fallback | d0/2 % |
| ECM | 0x7E0 / 0x7E8 | `22 20 04` | Torque fallback | (raw−800)/2 Nm |
| ECM | 0x7E0 / 0x7E8 | `22 29 58` | SOC fallback | d0×0.5+69 % |
| ECM | 0x7E0 / 0x7E8 | `22 12 1A` | Speed fallback | raw/10 km/h; 4130 marks the value signed |

BCM slot pressures and temperatures are stored by slot. CMF1 does not define the slot-to-wheel map, so P2 wheel cards use passive `0x549`, which is already ordered FL/FR/RL/RR. Confirm slot order from the logged `22 41 02` bytes before mapping UDS slots onto wheels.

This protocol has not been checked on a physical Koleos or on the gauge board.

## Layout

```
CMakeLists.txt
sdkconfig.defaults
partitions.csv
idf_component.yml
main/                  app_main, Kconfig, managed deps
components/
  koleos_protocol/     CAN + UDS decode (host-testable)
  koleos_fuel/         slosh filter (host-testable)
  koleos_fsm/          ignition / sleep FSM (host-testable)
  koleos_demo/         bench simulation, including synthetic G-force
  koleos_imu/          QMI8658 driver + host-testable G-meter math
  koleos_can/          TWAI + UDS scheduler
  koleos_ui/           LVGL P1/P2/P3/P4/P5
  koleos_ota/          on-demand Wi-Fi OTA + host-testable logic
  koleos_board/        Waveshare BSP, AXP2101 (incl. host-testable decode), RTC, ES8311
host_tests/            gcc/CMake tests
```
