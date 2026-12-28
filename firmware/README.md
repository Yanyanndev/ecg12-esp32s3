# ESP32-S3 原版固件

[程序入口](ESP32S3_LHE7909_CTRL_OLED/ESP32S3_LHE7909_CTRL_OLED.ino)与同名目录中的 11 个头文件和实现文件来自 2026-11-25 交接版。保留原文件、署名及旧注释，便于对应此前的台架记录。**程序头列出的旧版 GPIO3、GPIO46、GPIO36 已过时。** 本版 DRDY、MISO 和第一个功能键分别使用 GPIO19、GPIO20、GPIO5。以 [pins.h](ESP32S3_LHE7909_CTRL_OLED/pins.h) 和[本版网络表](../hardware/README.md)为准。

## 编译

Arduino IDE 中选择 **ESP32S3 Dev Module**。使用 Espressif 的 ESP32 平台 2.0.5，USB CDC On Boot 设为 Disabled，Flash Size 选 4 MB，Partition Scheme 选默认 4 MB 布局。这是此次构建所用参数，模块库名中的 N16R8 不能用来推断当前分区。

通过开发板管理器和库管理器安装以下依赖。已有匹配版本时可直接编译。

| 依赖 | 版本 | 获取方式 |
| --- | --- | --- |
| Espressif Arduino-ESP32 | 2.0.5 | [开发板平台源码](https://github.com/espressif/arduino-esp32/tree/2.0.5)，含 BLE、SD、Wire、SPI |
| U8g2 | 2.36.19 | Arduino 库管理器中的 [U8g2](https://github.com/olikraus/u8g2) |
| arduinoFFT | 2.0.4 | Arduino 库管理器中的 [arduinoFFT](https://github.com/kosme/arduinoFFT) |

Arduino CLI 复现命令从仓库根目录执行。前四行用于首次安装，已有离线工具链只需最后一行。命令不包含烧录操作。

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@2.0.5 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib update-index
arduino-cli lib install U8g2@2.36.19 arduinoFFT@2.0.4
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=default,FlashSize=4M,PartitionScheme=default firmware/ESP32S3_LHE7909_CTRL_OLED
```

上传前另行核实电源、Flash 分区、实物管脚和目标串口。串口设备对应 CTRL 的 USB1 与 CH343P。若需手动进入下载模式，按住 SW3，短按并松开 SW2，再松开 SW3。应用启动时松开 BOOT。若只想看波形，先做[无硬件回放](../examples/README.md)。

## 面板操作

| 板上丝印 | 对应网络 / GPIO | 操作 |
| --- | --- | --- |
| SW1 | VBAT 支路 | 侧边拨动开关 |
| SW2 | EN | 复位与重启 |
| SW3 | GPIO0 | BOOT。运行中触发休眠，按 SW2 重启 |
| SW4 | SW1 / GPIO5 | 切换首页、Data、Wave、FFT。正在修改首页参数时先用 SW7 退出 |
| SW5 | SW2 / GPIO41 | 上一选项、降低采样率或上一通道 |
| SW6 | SW3 / GPIO2 | 下一选项、提高采样率或下一通道。Data 的相关页面可切换导联检查 |
| SW7 | SW4 / GPIO1 | 在首页依次选择传输模式、采样率、退出。其他页面切换子页、时间窗或频率范围 |

上电默认 BLE、250 SPS，广播名保留为 `ESP32 EEG Device`。从首页空闲状态按一次 SW7 选择传输模式，按 SW5 或 SW6 选 Serial 或 BLE。按两次 SW7 可以选 Rate。串口为 3,000,000 bit/s、8N1。Wi-Fi、SD 相关菜单与代码路径没有在本次复验中做完整链路验证。

Wave 可选 0.5、1、2、5 秒，FFT 可选 25、50、100、200 Hz。采样率设置提供 250、500、1,000、2,000、4,000、8,000 SPS。显示选项不代表各档均能可靠传输，判断连续性需查看[接收器的时基检查](../guides/protocol.md)。

## 查找实现

- `ADS1299.cpp`、`ADS1299.h`、`ADS1299Definitions.h` 包含 SPI 控制和寄存器接口，保留历史命名。硬件实例和主程序使用 LHE7909 的配置。
- `ESP32S3_ADS1299_8CH_v2.h` 集中声明采样结构、通信模式和菜单选项。
- `ble.cpp` 负责通知、分包与连接状态。接收端必须按字节流恢复帧。
- `key.cpp` 和 `display.cpp` 分别实现按键处理与 OLED 显示。
- 署名与依赖说明见[复核记录](../guides/verification.md)。
