# 2019 东风雷诺科雷傲 II 2.0L 国六（xZJ）— DDT4ALL 协议复核（基于用户仓库的 ECU 文件）

复核时间：2026-12-20（北京时间）。本次只读，未修改任何固件。

## 1. 仓库更新情况

- \`git pull\` 后最新提交：\`8f8da73\` "Add DDT4All ECU database (15-40 / HZG platform)"，时间 2026-12-20 10:27（北京时间）。
- 新增目录 \`ecu/\`，共 3749 个文件：1581 个 \`.json\`（1580 个 ECU/CAN 文件 + \`ecu/db.json\`）和 1580 个 \`.layout\`。
- \`ecu/db.json\` 与仓库根目录的 \`db.json\` 完全相同。
- 仓库里有 3 个收音机文件是社区库没有的：\`RadNav_v1.4\`、\`RadNav_1.4_to_2.X_CarConfig\`、\`RadNav_2.x_to_1.4_CarConfig\`。另有 \`ABSESC___X10527998_Version_4.0\`、\`INVME_6306_341_V1.2\` 也不在社区库里。这些都与 xZJ 遥测无关。

## 2. 与社区版 DDT4ALL 数据库的对比

对比对象是之前使用的社区版 \`ecu.zip\`（11934 个文件）。对比方法：逐文件解析 JSON 后比较内容，忽略键顺序和数组顺序。

| 类别 | 结果 |
|---|---|
| 用户 \`.json\`（不含 db.json）共 1576 个 | 6 个逐字节相同；1554 个内容相同，只是顺序不同；16 个有差异，但差异只在 autoidents、obd 字段顺序或训练文件，见下 |
| \`.layout\` 共 1575 个 | 全部内容相同（只是格式不同） |
| db.json | 用户 1580 条，社区库 5673 条。用户的 5 条独有（3 个收音机文件 + ABSESC X10527998 + INVME 6306）。46 条共有条目有差异，主要是 autoident 写法 |

16 个有差异的文件：
- \`CMF1_BCM_DDT_10_Immo\`：只有 autoident 字符串里的填充字符不同（不间断空格 U+00A0 与普通空格）。请求、数据和设备内容完全相同。
- 其他差异文件（A_IVI 功放、Cluster_X07_EV、DC4、RSA_C1A_ACU_1540ph2_V3、DDT-Training_*，以及若干 *470 文件的 obd 键顺序）都不属于 xZJ 遥测相关 ECU。

**结论：xZJ / xZG / CMF1 / 15-40 相关的 ECU 文件和 CAN 矩阵，与之前核对的社区版内容完全一致。没有更新的版本，也没有 DID、换算公式或 CAN ID 的变化。** 之前报告 \`/workspace/ddt4all-koleos-xzj-hzg-report.md\` 的结论全部成立。

用户仓库新增了之前没看的 15-40 系列 CAN 矩阵，见第 4 节。

## 3. xZJ 锁定的 ECU 组合

| 功能 | 文件 | TX/RX | 项目 | 备注 |
|---|---|---|---|---|
| ECM 2.0L 国六 | \`4130_HZJH_M5Rk_DDg2__China6_20180205_20180219T155704.json\` | 7E0/7E8 | xZH, xZHPh2, xZJ | autoident soft 4130 |
| ECM 2.0L 国六 | \`5D07_HZJ_H_M5Rk_DDg3_China6_20190326_20190326T135936.json\` | 7E0/7E8 | xZH, xZJ | autoident soft 4401 |
| ECM 2.0L 国六 | \`5D0B_HZJ_H_M5Rk_DDg3__China6_20190519_20190625T135757.json\` | 7E0/7E8 | xZHPh2, xZJ | autoident soft 4420 |
| ECM 2.0L（非国六标注） | \`4D10_HZH_HZG_M5Rk_SW0161_20171214_20171221T103913.json\` | 7E0/7E8 | xZG, xZH, xZHPh2, xZJ | 也列在 xZJ 下 |
| CVT | \`FKk2_LFD_HZx_v1.5_20150121T091557.json\`、\`FKk2_LFD_HZx_v2.2_190520_20190520T142453.json\` | 7E1/7E9 | xZJ 等 | 没有更新的 FKk2 版本 |
| BCM | \`CMF1_BCM_DDT_9\`、\`_10_Immo\`、\`_11\` | 745/765 | xZJ 等 | 其他 CMF1_BCM DDT 5_3/6_1/8_1 不属于 xZJ，TPMS DID 相同 |
| USM | \`USM_CMF1_PostJFC_30_v1\`、\`USM_CMF1_SED_C1_2_170316\` | 74D/76D | xZJ 等 | |
| 仪表 | \`Cluster_15_40_v3.20.01\`、\`Cluster_15_40_v3.30.05\` | 743/763 | xZJ 等 | |
| ABS/ESP | \`ESC___1540_HFE_XZG\` 1.9 / 2.2、\`ESC_1540_HFE_XZG_Version_2.7\` | 740/760 | xZJ 等 | |
| EPS | \`CMF1_CEPS_V1_10_20160225T124409.json\` | 742/762 | xZJ 等 | |
| 被动 CAN | \`15_40__CAN_V_M5H_v6.0_20141029T163311.json\` | — | HFE, xZG, xZH, xZHPh2, **xZJ** | 唯一在项目列表里包含 xZJ 的 15-40 矩阵 |

注：这些 ECU 文件的 \`obd.baudrate\` 字段写的是 10400，但这是 K 线时期遗留的字段，协议是 CAN，实车总线为 500 kbps。

## 4. 被动 CAN 矩阵

### 4.1 用户仓库中的 15-40 矩阵

| 文件 | 项目 | 报文数 | 与 M5H v6.0 的关键信号对比 |
|---|---|---|---|
| \`15_40__CAN_V_M5H_v6.0\` | 含 xZJ | 130 | 基准 |
| \`15_40_Env_H_CAN_V_v7.0\` | HFE | 130 | ID 相同。但部分信号丢失了缩放：0x15C 转速/扭矩/RawSensor、0x411 水温、0x224 SOC、0x450 电压、0x3A8 油温被写成了枚举，没有 step/offset |
| \`can_15-40_V3.0_xFC\` | xFC, xFD | 133 | 位置和公式与基准一致；没有 0x3A8 |
| \`15-40_V20.1_CAN_V_MESSAGE_LIST\` | xFC | 153 | 一致 |
| \`15-40_V33r2_CAN_V_MESSAGE_LIST\` | xFA/xFB/xFD/xFF | 199 | 一致 |
| \`15-40_V35_CAN_V_MESSAGE_LIST\` | 无 | 167 | 一致（扭矩名称写作 MeanEffectiveTorque） |
| \`CAN_M_15-40_v3-9\`、\`can2_15-40_V3.0_xFC\` | CAN_M / CAN2 总线 | 47 / 53 | 只含部分报文 |

**所有 15-40 矩阵都不包含固件的被动 ID 0x181、0x1F9、0x284、0x285、0x0C6、0x421、0x551、0x5C5、0x625。**

### 4.2 固件被动 ID 在 DDT 中的出处（新发现）

固件的这些 ID 出现在**其他车型**的 CAN 矩阵里（x61/x61Ph2、x62、x77、x84、x85、x44、x79、x33 等）：

| ID | 这些矩阵中的报文 | 信号与位置 | 与固件对比 |
|---|---|---|---|
| 0x181 | ECM_TorqueControl | EngineRPM_84 B0–1 ×0.125；MeanEffectiveTorque_84 B2，×0.5−25（%）；RawPedal **B3** | 转速一致；固件踏板在 B2，这里在 B3 |
| 0x1F9 | ECM_SystemControl | EngineRPM_84_copy B2–3 ×0.125；**没有扭矩** | 固件把 B1×2−100 当扭矩，**不符** |
| 0x284 | Front_Wheel_Speed_Frame | FR B0–1、FL B2–3，×0.0417 **rpm**；车速 B4–5 ×0.01 km/h | 车速一致；轮速单位是 rpm |
| 0x285 | Rear_Wheel_Speed_Frame | RR B0–1、RL B2–3，×0.0417 rpm | 单位是 rpm |
| 0x551 | ECM_GeneralStatus | 水温 B0 −40；FuelConsumption **B1 单字节** ×80 mm3 | 水温一致；固件油耗是 B1–2 两字节 ×0.01 L/h，**不符** |
| 0x5C5 | CLUSTER_GeneralStatus | 里程 **B1–3** 24 位 km | 固件用 B0–2，**不符** |
| 0x625 | USM_GeneralStatus | 电池电压 B2 ×0.0625 V；**没有油量** | 固件把 B3×0.5 当油量，**不符** |
| 0x0C6 | SWA_CANHS_RNr_01（出现在 T4ENV 等矩阵） | 转角 B0–1 ×0.1−3276.7；转速 B2–3 16 位 | 与 15-40 的 0x0E1 相同 |
| 0x421 | 仅在 C1A 矩阵中出现，是 AVM_A2 泊车报文 | — | 与挡位无关 |

所以固件的被动 ID 虽然存在于 DDT 的老车型矩阵里，但字节位置和单位多处对不上。这些 ID 很可能来自实车抓包或其他来源。**需要在实车上抓一段被动 CAN 日志来确认。**

### 4.3 xZJ 的 15-40 被动信号（\`15_40__CAN_V_M5H_v6.0\`，大端；i = 0 基字节下标）

解码规则：DDT 的 firstbyte 从 1 开始，i = firstbyte − 1。位域从起始字节的最高位开始，跳过 bitoffset 位。公式为 \`(raw×step + offset)/divideby\`。

| 信号 | ID | 数据项 | 位置 | 公式 | 单位 |
|---|---|---|---|---|---|
| 转速 | 0x15C | EngineRPM | i0–1，16 位 | raw×0.125 | rpm |
| 平均有效扭矩 | 0x15C | MeanEffTorque | i2 起，12 位（i2 全字节 + i3 高 4 位） | raw×0.5−400 | Nm |
| 原始传感器（%） | 0x15C | RawSensor | i5 起，10 位 | raw×0.125 | % |
| 动力总成设定值 | 0x15A | PowerTrainSetPoint | i2 起，10 位 | raw×0.125 | % |
| 方向盘转角 | 0x0E1 | SteeringWheelAngle | i0–1，16 位 | raw×0.1−3276.7 | ° |
| 方向盘转速 | 0x0E1 | SteeringWheelRotationSpeed | i2–3，16 位 | raw×0.1−3276.7 | °/s |
| 右前 / 左前轮速 | 0x29A | WheelSpeed_F_R / F_L | i0–1 / i2–3 | raw×0.0417 | rpm |
| 车速 | 0x29A | VehicleSpeed | i4–5 | raw×0.01 | km/h |
| 左后 / 右后轮速 | 0x1DE | WheelSpeed_R_L / R_R | i0–1 / i2–3 | raw×0.0417 | rpm |
| 四轮参考车速 | 0x1DE | FourWheelReferenceSpeed | i4–5 | raw×0.01 | km/h |
| 挡杆位置 | 0x18D | GearLeverPosition | i5 低 4 位（bitoffset 4） | 枚举：0 P，1 R，2 N，3 D，11 手动模式，15 不可用 | |
| 当前挡位范围 | 0x194 | CurrentRangePosition | i4，bitoffset 5，3 位 | 枚举：0 P，1 R，2 N，3 D，4 M，7 不可用 | |
| 挡位显示 | 0x41F | ATCVT_RangeIndication | i0，5 位 | 枚举：1 P，2 R，3 N，4 D，5 S，6 L，16–23 M1–M8 | |
| 水温 | 0x411 | EngineCoolantTemp | i0 | raw−40 | °C |
| 油耗 | 0x412 | FuelConsumption | i0 | raw×80 | mm3（不是 L/h） |
| 里程 | 0x36F | MemorizedDistanceTotalizer | i0–2，24 位 | raw | km |
| 里程 | 0x573 | DistanceTotalizer | 28 位 | raw×0.01 | km |
| 油量 | 0x44E | FuelLevelDisplayed | i4，bitoffset 1，7 位 | raw | L |
| TPMS 状态 | 0x549 | RR i0 bitoffset 2；RL i0 bitoffset 5；FR i1 bitoffset 0；FL i1 bitoffset 3 | 各 3 位 | 枚举：0 OK，1 无压力信息（传感器），5 爆胎，6 欠压 | |
| TPMS 胎压 | 0x549 | FL i2，FR i3，RL i4，RR i5 | 各 8 位 | raw×30 | mbar |
| 电池 SOC | 0x224 | SOCBattery14V | i2，bitoffset 2，6 位 | raw×0.5+69 | % |
| 电池电压 | 0x450 | BatteryVoltage | i1 | raw×0.06+6 | V |
| CVT 油温 | 0x3A8 | GearboxOilTemperature | i0 | raw−40 | °C |

## 5. xZJ UDS 信号（已用用户文件复核）

UDS 数据字节 d0 = 应答的 0 基下标 3（firstbyte 4）。

### 5.1 ECM 7E0/7E8：三个 2.0L 国六文件对比

| 信号 | DID | 4130 | 5D07 | 5D0B | 是否一致 |
|---|---|---|---|---|---|
| 转速 | 22 12 01 | 16 位 (raw×25)/2 | 16 位 (raw×125)/10 | 同 5D07 | 一致，都等于 raw×12.5 rpm |
| 水温 | 22 11 01 | 8 位 raw−50 °C | 同 | 同 | 一致 |
| 电池电压 | 22 11 03 | 8 位 (raw×2)/25 | 8 位 (raw×8)/100 | 同 5D07 | 一致，都等于 raw×0.08 V |
| 踏板开度 | 22 11 7C | 8 位 raw/2 % | 8 位 (raw×5)/10 % | 同 5D07 | 一致 |
| 有效扭矩 | 22 20 04 | 16 位 (raw−800)/2 | 16 位 (raw×5−4000)/10 | 同 5D07 | 一致，都等于 (raw−800)/2 Nm |
| 电池 SOC | 22 29 58 | 8 位 (raw×5+690)/10 | 同 | 同 | 一致，都等于 raw×0.5+69 % |
| 高精度车速 | 22 12 1A | 16 位 raw/10，**signed** | 16 位 raw/10，unsigned | 同 5D07 | 公式一致；4130 标为有符号 |
| 车速 | 22 11 02 | 8 位 raw×2 km/h | 同 | 同 | 一致 |
| 22 01 42 | — | **不存在** | Idle stop counter，32 位 | Idle stop counter，32 位 | 都不是电压 |

结论：三个 2.0L 国六 ECM 的遥测 DID 和换算结果完全一致，只有写法不同。4D10 也一致。

### 5.2 CVT FKk2 7E1/7E9（v1.5 与 v2.2 一致，没有更新版本）

| 信号 | DID | 应答 | 位置 | 公式 / 枚举 |
|---|---|---|---|---|
| CVT 油温 | 22 11 0C | 62110C00 | d0，8 位 | raw−40 °C |
| 挡位显示 | 22 11 19 | 62111900 | d0，8 位 | 0 OFF，1 P，2 R，3 N，4 D，5 S，6 L，16–23 手动 1–8 挡 |
| 手动挡位 | 22 11 1F | 62111F00 | d0 | 0–7 = 1–8 挡 |
| 挡位范围 | 22 11 1E | 62111E00 | d0 | 0 D，1 S，2 L，3 N-P，4 R |
| 固件用的 DID | 22 11 01 | 62110100 | d0 | VSP SENSOR，km/h（**不是油温**） |
| 实际扭矩 | 22 12 12 | 6212120000 | d0–1，16 位 signed | raw/10 Nm |
| 转速 | 22 12 0F | 62120F0000 | d0–1，16 位 | raw rpm |

### 5.3 BCM CMF1 745/765（DDT 9 / 10 / 11，以及非 xZJ 的 5_3 / 6_1 / 8_1，TPMS 定义都相同）

| 信号 | DID | 应答 | 位置 | 公式 |
|---|---|---|---|---|
| 传感器 0/1/2/3 胎压 | 22 80 0A / 12 / 19 / 20 | 6280xx + 2 字节 | d0–1，16 位 | raw×7.5 mBar |
| 传感器 0/1/2/3 胎温 | 22 80 0B / 13 / 1A / 21 | 6280xx + 1 字节 | d0，8 位 | raw−30 °C |
| 4 个车轮状态 | 22 40 EE | 6240EE + 4 字节 | d0–3 | 无枚举 |
| 4 个传感器当前位置 | 22 41 02 | 624102 + 4 字节 | d0–3 | 无枚举 |
| 各传感器位置 | 22 80 48–4B | | d0 | 无枚举 |
| 4 个信号丢失告警 | 22 40 F9 | | d0–3 | |
| 电池电压 | 22 80 00 | 6280000000 | d0–1，16 位 | raw（无单位） |
| 里程 | 22 81 00 | | 32 位 | raw |
| 固件用的 DID | 22 20 01..05、22 21 01 | | | 配置/定时参数（RR_FOG_*、LONG_*、BREAKING_IN_*），**不是 TPMS 或 SOC** |

关于 TPMS 枚举：CMF1 BCM 的所有版本都**没有**给 \`TPMS_WHEEL_STATE_S\` 或 \`TPMS_WHEEL_POSITION_S\` 定义枚举。其他平台（C1A）的 BCM 给 \`TPMS_WHEEL_STATE_S\` 定义了：0 压力正常，1 无压力信息，2 传输异常，3 欠压，4 爆胎。这只能作为参考，不能当作 CMF1 的定义。传感器槽位 0..3 与 FL/FR/RL/RR 的对应关系需要读 22 41 02 在实车上确认。

### 5.4 USM / 仪表 / ABS / EPS

| ECU | DID | 信号 | 公式 |
|---|---|---|---|
| USM 74D/76D（两个版本一致） | 22 60 37 / 22 03 8A | SOC 估计 | 16 位 raw×0.01 % |
| USM | 22 60 05 / 22 03 86 | 电池电压（滤波） | 16 位 raw×0.001 V |
| 仪表 743/763（两个版本一致） | 22 02 07 | 里程 | 24 位 raw km |
| 仪表 | 22 20 06 / 22 02 0B | 电池电压 / 供电电压 | 16 位 raw mV |
| 仪表 | 22 20 05 | 燃油表 | 16 位 raw Ohm |
| ABS 740/760（三个版本一致） | 22 4B 00..03 | 轮速 FL/FR/RL/RR | 16 位 raw×0.01 km/h |
| ABS | 22 4B 04 | 车速 | 16 位 raw×0.01 km/h |
| ABS | 22 01 00 / 22 4B 42 | 方向盘转角 / 转速 | raw×0.1−3276.7 |
| EPS 742/762 | 22 01 04 / 22 01 01 | 方向盘转角 / 转速 | (raw−32767)/10 °；raw×0.1−3276.7 °/s |

## 6. 与当前固件的差异（沿用上次结论，现已用用户文件确认）

| 项目 | 固件 | DDT（用户文件） | 结论 |
|---|---|---|---|
| 被动 CAN 9 个 ID | 0x181 等 | 15-40 矩阵中不存在；老车型矩阵中有，但字节位置多处不同 | 需实车抓包确认 |
| BCM TPMS 胎压 | 22 20 01..04，d0×0.01373 bar | 22 80 0A/12/19/20，16 位 ×7.5 mBar | 不匹配 |
| BCM TPMS 胎温 | 22 20 05，d[i]−40 | 22 80 0B/13/1A/21，raw−30 | 不匹配 |
| BCM SOC | 22 21 01 | 配置参数；SOC 在 ECM 22 29 58 或 USM 22 60 37 | 不匹配 |
| TCM 油温 | 22 11 01，−40 | 22 11 0C，−40 | DID 不匹配 |
| ECM 电压 | 22 01 42，16 位 ×0.001 | 22 11 03，8 位 ×0.08 V | 不匹配 |

## 7. 仍需在实车上确认的点

1. 被动 CAN：在 xZJ 实车上抓一段日志，看实际出现的是固件的 ID 还是 15-40 矩阵的 ID（0x15C、0x29A、0x1DE、0x0E1、0x18D/0x194、0x411、0x36F、0x44E、0x549、0x224、0x450、0x3A8）。
2. ECM 版本：读 ECM 标识，对照 autoident soft 4130 / 4401 / 4420 / 4200，确定是 4130、5D07、5D0B 还是 4D10。遥测 DID 相同，但 22 01 42 只在 5D07/5D0B 中存在。
3. BCM/TCM/USM 版本：可以读各自的标识确认；各版本之间的相关 DID 一致。
4. TPMS：UDS 读 22 41 02 得到槽位到车轮的映射；被动 0x549 已按 FL/FR/RL/RR 排列，可交叉验证。胎压单位 mBar 来自 layout 标签。
5. 被动 0x15C 的 RawSensor 名称没有写明是踏板，需要实车验证。
6. 被动矩阵里没有瞬时油耗 L/h，只有 mm3 的喷油量。
