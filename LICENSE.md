# ECG12 · ESP32-S3 · 许可与来源

Copyright © 2026 yanyann and the respective contributors.

## 硬件设计

SPDX-License-Identifier: CERN-OHL-S-2.0

Source Location: https://github.com/654669554/ecg12-esp32s3

This source describes Open Hardware and is licensed under the CERN-OHL-S v2.
You may redistribute and modify this source and make products using it under the terms of the [CERN Open Hardware Licence Version 2 – Strongly Reciprocal](LICENSES/CERN-OHL-S-2.0.txt).
This source is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY, INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A PARTICULAR PURPOSE. See the licence for the applicable conditions.

`hardware/` 的原创电路设计、`mechanical/` 的原创结构设计和参数、`diagrams/` 的 PCB 设计图及相应设计说明适用此许可。工程和结构件的可编辑来源包含在本仓库。发布日期为 2026-12-28。公开副本清除了账户、个人路径与打印设备配置，结构和电路改动的依据见工程说明。图纸的浏览器查看方法及开放源码查看器的构建步骤见 [PCB 查看器](tools/pcb-viewer/README.md)。

## 软件

SPDX-License-Identifier: GPL-3.0-only

Original software in this repository is free software. You can redistribute it and/or modify it under the terms of the GNU General Public License, version 3, as published by the Free Software Foundation.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY, without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the [GNU General Public License](COPYING) for details.

这部分涵盖本项目自编的固件、上位机扩展、绘图、构建和验证工具，包括机械建模程序的代码。建模程序中描述的原创几何设计及其生成的结构件适用上面的硬件许可。

## 原作者与外部依赖

双板程序保留原文件中的 LYY、Conor Russomanno 等作者署名。历史驱动与显示、按键等协作代码按原作者授权范围提供，来源详见 [版本与署名](guides/verification.md)。

上位机保留 [MIT 声明](viewer/NOTICE-MIT.txt)。`docs/index.html` 含独立授权的 EasyEDA Viewer 及其依赖，详见 [第三方声明](docs/THIRD-PARTY.txt)。该文件内嵌的 PCB 与原生工程一致，沿用硬件许可。器件库、商标、外部依赖及其他已标明权利归属的内容仍按原条款使用。
