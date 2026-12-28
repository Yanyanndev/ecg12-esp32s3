# Windows 十二导联查看器

查看器支持串口、BLE 和随仓库提供的 SKX-2000 模拟器回放。编译脚本只构建本地程序和检查文件，运行时由你选择是否连接硬件。

## 不接板先运行

使用 Windows x64、.NET Framework 4.7 或更高版本和系统自带的 C# 编译器。从仓库根目录打开 PowerShell。

```powershell
.\viewer\build.ps1 -Test
.\build\viewer\ECG12LiveViewer.exe --replay .\examples\skx2000-250sps.csv
```

第一条命令构建查看器并执行解析自检与样本回放自检。预期看到两条 `PASS`，详细结果和自检图保存在 `build\viewer\checks`。第二条命令打开离线查看器，直接显示完整模拟器记录，无需 Python、串口和蓝牙。可切换八通道或十二导联，调整窗口和量程，双击展开单路。退出后运行 `.\build\viewer\ECG12LiveViewer.exe` 可进入实时模式。

**离线示例只有 1,502 帧。** 回放时按 250 SPS 重建时基。查看器要求完整十秒窗口，短记录不能导出完整报告。自检生成的十秒报告使用程序合成的数据，不能作为实测依据。

## 蓝牙传输

BLE 模式需要独立的 Python 3.11 x64 环境。仅在使用蓝牙时安装以下依赖。

```powershell
py -3.11 -m venv .\build\viewer\.venv
.\build\viewer\.venv\Scripts\python.exe -m pip install -r .\build\viewer\requirements.txt
.\build\viewer\ECG12LiveViewer.exe
```

桥接依赖是 [Bleak](https://pypi.org/project/bleak/3.1.0/) 3.1.0。源代码在 [ble_bridge.py](ble_bridge.py)，构建时自动复制到查看器旁边。程序只使用对应目录的 `.venv`，没有内置 Python 或第三方运行库。保留 `.venv`、桥接脚本和编译出的 EXE 的相对位置。

板端选择 BLE，Windows 启用蓝牙，再在查看器中选择蓝牙与自动连接。只让一台待测板以 `ESP32 EEG Device` 广播。桥接程序会拒绝多个同名候选，不会将设备地址写入成功信息。连接失败时先核对板端工作模式和依赖。

## 串口与台架报告

1. 将板端设为 Serial，关闭占用 CH343 串口的其他软件。刷新 COM 后选择对应端口。接收参数为 3 Mbps、8N1。
2. 确认接收计数递增，同时关注帧尾错误、PC 队列丢帧、时基断段和饱和帧。串口打开本身只能证明端口可用。
3. 可在 1、2、5、10 秒窗口之间切换。清屏只清显示缓存，若已开启 CSV 记录，需另行停止保存。
4. 在同一采样率下积累至少 10 秒连续有效数据，再选择保存心电图。PNG 默认写入系统文档目录下的 `ECG 台架图`。报告按 A4 横向布局，展示 6 × 2 导联和整段 II 导联。
5. 上位机的 mV 使用参考电压和增益的标称值。自动测量项仅供台架和算法检查，整机幅值、临床准确性未在本次工作中验证。

## 源码范围

`ECG12LiveViewer.cs` 包含 WinForms 界面、串口、帧恢复及时间轴，`ECG12Report.cs` 负责绘图，`EcgMeasurements.cs` 负责离线特征计算。`SimulatorReplay.cs` 是本公开版新增的回放入口，通过同一接收器处理重组后的帧。程序没有预选某台电脑上的固定 COM 号。

原查看器来自本地 MIT 许可的 ECG8Viewer。随附[历史许可文本](NOTICE-MIT.txt)保留原有归属。历史说明将 Windows 查看器标为本地新增，与历史上游项目的 GUI 分开。第三方运行库需自行从官方渠道获取。
