# ESP32 多传感器仪表盘（PlatformIO + Wokwi）

MPU6050 姿态 + GPS + 电子罗盘 + ILI9341 彩屏，一块 320×240 的 TFT 汇总显示。
代码在 VS Code 里写，PlatformIO 编译出 ELF，Wokwi 扩展在本机跑仿真。

## 目录

| 文件 | 作用 |
|---|---|
| `platformio.ini` | 板卡 `esp32dev`、Arduino 框架、库依赖 |
| `src/main.cpp` | 全部逻辑：姿态解算 / GPS 解析 / 罗盘 / TFT 绘制 |
| `diagram.json` | 电路图：ESP32 + MPU6050 + 电位器 + ILI9341 |
| `wokwi.toml` | 告诉 Wokwi 扩展加载 `.pio/build/esp32dev/firmware.elf` |
| `gps.chip.c` / `gps.chip.json` | （备用）NEO-6M 自定义芯片，见文末说明 |

## 接线

**I2C（400kHz）** —— MPU6050 与 HMC5883L 共用：

| 器件 | VCC | GND | SDA | SCL | 地址 |
|---|---|---|---|---|---|
| MPU6050 | 3V3 | GND.1 | GPIO21 | GPIO22 | 0x68 |
| HMC5883L（可选） | 3V3 | GND | GPIO21 | GPIO22 | 0x1E |

**SPI（VSPI）** —— ILI9341 彩屏：

| ILI9341 | ESP32 | 说明 |
|---|---|---|
| VCC / LED | 3V3 | LED 是背光 |
| GND | GND.2 | |
| CS | GPIO5 | 片选 |
| D/C | GPIO2 | 命令/数据 |
| MOSI | GPIO23 | 数据 |
| SCK | GPIO18 | 时钟 |
| MISO | GPIO19 | 可不接（不读回） |
| RST | GPIO4 | 仿真里不生效，保留接线 |

**UART / ADC**：

| 信号 | ESP32 | 说明 |
|---|---|---|
| GPS TX | GPIO16（UART2 RX） | 9600 8N1；不接则用固件内置 NMEA 模拟 |
| GPS RX | GPIO17（UART2 TX） | 一般不需要 |
| 电位器 SIG | GPIO34（ADC1_CH6） | 没有 I2C 罗盘时当航向旋钮 |

## 屏幕布局（320×240 横屏）

```
┌────────────────────────────────────────┐
│           SENSOR DASHBOARD             │  ← 深蓝标题条
│  PITCH            │  ROLL              │
│   +12.3           │   -4.5             │  ← 青 / 橙，4 号字
│  HEADING          │  TEMP              │
│  +123.4           │    24C             │  ← 绿 / 黄
├────────────────────────────────────────┤
│  LAT  31.23041     LON 121.47370        │
│  SAT 09   ALT  545m                     │
├────────────────────────────────────────┤
│ ▉                                       │  ← 红色滑块随航向移动
│ 0   90   180   270   360                │
└────────────────────────────────────────┘
```

`tftStatic()` 只画一次静态框架，`tftUpdate()` 每 200ms 只重绘变化区域，避免整屏闪烁。

## 数据源降级策略

| 数据 | 优先级 |
|---|---|
| GPS | UART2 收 NMEA → 3 秒无数据则固件内置 NMEA 模拟器 |
| 罗盘 | HMC5883L（I2C 0x1E）→ 电位器 GPIO34 → 内置缓慢自转 |

串口每 200ms 输出一行，`src` 字段标明当前来源：

```
[  1234ms] attitude  pitch=   0.12  roll=  -0.35  yaw=    8.71  (deg)
          GPS [sim] 31.230512, 121.473708  sat=9  alt=545m  spd=0.80km/h
          COMPASS hdg=123.4 deg  src=potentiometer
```

## 使用

```bash
pio run -e esp32dev          # 编译
pio run -e esp32dev -t upload # 烧真实板子
pio device monitor -b 115200  # 串口监视
```

VS Code 里：`Ctrl+Alt+B` 编译，`F1` → `Wokwi: Start Simulator` 仿真。
仿真中拖动 MPU6050 的 3D 立方体改变姿态，拖动电位器改变航向。

## 已知限制

- **Wokwi 没有 GPS / 磁力计元件**，也没有 800×600 的屏幕。GPS 与罗盘要么用真实模块，
  要么用 framebuffer / UART 自定义芯片（需要本机 wasi-sdk 编译 wasm）。
  本机 wasi-sdk 的 clang 一启动就崩溃（0xC0000005），所以 `wokwi.toml` 里的 `[[chip]]`
  默认注释掉，改由固件内置模拟兜底。
- 罗盘只算水平航向 `atan2(-my, mx)`，**未做倾斜补偿**，传感器倾斜时航向会偏。
- `yaw` 只有陀螺仪积分，会缓慢漂移。
