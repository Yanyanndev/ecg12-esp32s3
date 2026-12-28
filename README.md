# ECG12 · ESP32-S3 双板心电采集系统

这套原型用两块板记录一帧心电信号。AFE_ache 上的 LHE7909 同步采集八路差分信号，CTRL 上的 ESP32-S3 驱动 OLED，向上位机发送带时基的数据。Windows 上位机据此推导十二导联，显示波形、保存原始计数并生成台架报告。

**仅供模拟器台架与离线研究。请勿连接人体或用于诊断。** 本仓库对应 ESP32-S3 双板版本。STM32U5 单板有独立的工程、管脚和测试记录。

<!-- board-start -->
[主控板 EDA](https://654669554.github.io/ecg12-esp32s3/?pcb=ctrl)　·　[采集板 EDA](https://654669554.github.io/ecg12-esp32s3/?pcb=afe)　·　[下载原生工程](hardware/ECG12-ESP32.epro2)　·　[STM32U5 单板版](https://github.com/654669554/ecg12-stm32u5)

| [CTRL · ESP32-S3](https://654669554.github.io/ecg12-esp32s3/?pcb=ctrl) | [AFE · LHE7909](https://654669554.github.io/ecg12-esp32s3/?pcb=afe) |
| :-- | :-- |
| [![控制板顶层走线与丝印](diagrams/ctrl-top.png)](https://654669554.github.io/ecg12-esp32s3/?pcb=ctrl) | [![采集板顶层走线与丝印](diagrams/afe-top.png)](https://654669554.github.io/ecg12-esp32s3/?pcb=afe) |
| [顶层原图](diagrams/ctrl-top.png) · [底层原图](diagrams/ctrl-bottom.png) | [顶层原图](diagrams/afe-top.png) · [底层原图](diagrams/afe-bottom.png) |

点击板图直接打开 PCB。「图纸」可切换原理图，「图层与属性」可检查铜层、焊盘和器件。两面的预览采用相同的俯视坐标，底层没有镜像。下载仓库后，双击 [docs/index.html](docs/index.html) 即可离线查图。<!-- board-end -->

## 从一段真实的台架记录开始

只需 Python 3.10 或更高版本，无需接板、安装第三方库或联网。在仓库根目录运行以下命令。

```sh
python examples/replay.py
python hardware/read_eda.py
```

第一条命令读取随仓库提供的 SKX-2000 模拟器数据，检查 24 位有符号数的帧编码与解码，把十二导联相对计数写入 `build/examples/derived-counts.csv`，并生成 SVG 波形。第二条命令直接读取嘉立创原生工程，核对 115 个元件位置与 427 条有效焊盘网络记录，检查板间排针、输入和关键器件。

![SKX-2000 模拟器的前 1500 帧。每条波形覆盖六秒，仅显示相对计数。](examples/skx2000-preview.svg)

整份 CSV 有 1,502 帧。上图使用前 1,500 帧，每路单独去均值，十二导联共用同一纵向比例。图中不含患者数据。原始八路计数、换算公式和显示处理可以在[回放说明](examples/README.md)中分别查到。

## 选择入口

| 目的 | 文件及操作 |
| --- | --- |
| 查看电路和板间连接 | 导入 [ECG12-ESP32.epro2](hardware/ECG12-ESP32.epro2)，结合[硬件核对表](hardware/README.md)查看 CTRL 和 AFE_ache |
| 复现板端程序 | 在 Arduino IDE 打开[原版主程序](firmware/ESP32S3_LHE7909_CTRL_OLED/ESP32S3_LHE7909_CTRL_OLED.ino)，按[版本和按键表](firmware/README.md)配置 |
| 在 Windows 上查看波形 | 运行 [viewer/build.ps1](viewer/build.ps1)，可[离线回放，也可连接 BLE 或串口](viewer/README.md) |
| 为其他平台写接收器 | 对照 [28 字节数据帧与时基](guides/protocol.md)和[参考解码器](examples/replay.py) |
| 调整外壳与键帽 | 选择 [V18 可重切片模型](mechanical/v18/ECG12_V18.3mf)，或按[结构说明](mechanical/README.md)从几何参数重新生成 |
| 复查公开版本 | 查阅[出处与验证记录](guides/verification.md)，运行 `python guides/check.py` |

## 这套硬件对应哪个版本

- **电路**取自 2026-11-18 归档。控制板是 `CTRL / Schematic2 / PCD_enclosure`，前端板是 `AFE_ache / Schematic3 / PCB_AFE`。同名历史工程中的独立 `PCD_Ctrl` 有不同的引脚和布局，未混入本版本。
- **固件**取自 2026-11-25 交接版。早期文件名和程序头仍有 ADS1299、EEG 与旧引脚的字样。核线时查 [pins.h](firmware/ESP32S3_LHE7909_CTRL_OLED/pins.h) 与实际 PCB。U8 元件实例标注 LHE7909。
- **结构**取自 V18。主体沿用 V17，底盖沿用 V16，按键接触端为 2.4 × 2.4 mm 方座。建模通过与装配通过是两项独立检查。
- **数据**来自 SKX-2000 模拟器。历史 BLE 日志记录接收 4,104 帧，指定的五秒显示窗覆盖 4.999 秒。这份日志与用于回放的 CSV 分属两个记录，不能合并计算。幅值尚未整机定标，采样率菜单中的各档也没有逐一做持续链路验证。

## 源码署名

固件保留交接版本的署名与原注释。主程序头署名 **LYY**，ADS1299 驱动和定义文件保留 **Conor Russomanno** 的 2013 年署名。Windows 端沿用本地 MIT 许可 ECG8Viewer 的实现并扩展为十二导联查看器。依赖、出处与各自的使用范围见[版本记录](guides/verification.md)和[上位机许可说明](viewer/NOTICE-MIT.txt)。

<!-- reuse-terms -->
## 开源与署名

- 本项目原创电路、PCB、结构设计及其设计资料采用 [CERN-OHL-S-2.0](LICENSES/CERN-OHL-S-2.0.txt)。
- 自编固件、上位机扩展和工具采用 [GPL-3.0-only](COPYING)。第三方代码、器件库与依赖保留各自的作者和许可。
- [许可范围与源文件位置](LICENSE.md) · [离线 EDA 查看器的构建方法](tools/pcb-viewer/README.md) · [查看器依赖声明](docs/THIRD-PARTY.txt)
