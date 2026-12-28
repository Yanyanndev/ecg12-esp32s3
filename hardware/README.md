# 双板电路核对表

用嘉立创 EDA 专业版打开 [ECG12-ESP32.epro2](ECG12-ESP32.epro2)。归档中记录的编辑器版本为 4.1.60。建议先在副本中核查符号、封装和网络，再依据拟使用的元件及工艺重新跑 ERC、DRC。

| 工程分组 | 原理图 | PCB | 元件 | 有效焊盘记录 |
| --- | --- | --- | ---: | ---: |
| CTRL | Schematic2 / P1 | PCD_enclosure | 58 | 232 |
| AFE_ache | Schematic3 / P1 | PCB_AFE | 57 | 195 |

### 为什么只保留这两块板

控制板的选择同时受原理图关联、固件引脚和外壳开孔约束。`PCD_enclosure` 上 U4 焊盘 4、5、6 分别接 SDIO_DATA3、SW1、SDIO_DATA2。较早的独立 `PCD_Ctrl` 将这三条网络接到 30、29、28，SW2 与 U2 的位置也不同。两者即使网络名相同，也不能直接互换。V18 的六处按键孔取自 `PCD_enclosure`。

公开工程只包含上述板卡、原理图与依赖的设计资源，移除了独立参考电路、未关联板、账户资料、旧预览图、页框徽标和 OLED 示意贴图。项目内部标识已重建，元件、线路、过孔、网络、铜箔记录已与原件交叉检查。打开工程后可能需要由编辑器重新生成预览。

### 核对每个器件

[component-map.json](component-map.json) 将同一位号的原理图字段、PCB 字段、位置和焊盘网络并列保存。`placement_mil` 使用原生工程坐标及旋转角度，包含负 Y，不能直接用作贴片机坐标。`pads` 保留同一管脚下的不同焊盘和未接网络。运行 `python hardware/read_eda.py` 可检查归档与 JSON 是否对应。

**请勿直接按库标题生成采购清单。** U8 的库标题是 ADS1299IPAGR，原理图和 PCB 实例的 `Manufacturer Part` 均为 LHE7909。R15 至 R18 的原理图型号为 FRC0603F2212TS，PCB 实例阻值为 22.1 kΩ，旧库标题却保留电容型号。器件替代、引脚兼容性和实际装配需另行核实。

### CTRL H2 与 AFE J2

从丝印 1 脚开始按号对照。GPIO 指 ESP32-S3 的 IO 编号，不能与模块焊盘编号混用。

| 两端针号 | 网络 | 对应功能 | U4 焊盘 |
| ---: | --- | --- | ---: |
| 1 | LDO_INPUT | 前端供电输入 | — |
| 2 | DGND | 数字地 | — |
| 3 | DRDY | GPIO19 | 13 |
| 4 | MISO | GPIO20 | 14 |
| 5 | SCLK | GPIO11 | 19 |
| 6 | CS | GPIO12 | 20 |
| 7 | START | GPIO13 | 21 |
| 8 | MOSI | GPIO14 | 22 |
| 9 | RESET | GPIO21 | 23 |
| 10 | DGND | 数字地 | — |

OLED1 的 1 至 4 脚依次为 DGND、+3V3、SCL（GPIO10）、SDA（GPIO9）。USB1 经 CH343P 连接串口。固件中的 SW1 至 SW4 分别指板上的 SW4 至 SW7，见[物理按键表](../firmware/README.md)。

### AFE H3 模拟器接口

仅对应交接记录中的 SKX-2000 台架。不要连接人体。断电后结合 PCB 焊盘编号核对排针方向。

| 针号 | 网络 | 模拟器标签 |
| ---: | --- | --- |
| 1 | BIAS_ELEC | RL |
| 2 | ELECTRODE8 | V6 |
| 3 | ELECTRODE7 | V5 |
| 4 | ELECTRODE6 | V4 |
| 5 | ELECTRODE5 | V3 |
| 6 | ELECTRODE4 | V2 |
| 7 | ELECTRODE3 | V1 |
| 8 | ELECTRODE2 | LL |
| 9 | ELECTRODE1 | LA |
| 10 | REF_ELEC | RA |

核对后的数据流可参阅[帧格式](../guides/protocol.md)。数字核查不涉及实物的电气安全、机械配合或幅值标定。
