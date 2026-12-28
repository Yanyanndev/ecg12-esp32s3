# V18 双板外壳

[完整模型](v18/ECG12_V18.3mf)含壳体、可拆底盖和三排键帽。已有 V17 外壳并确认孔位时，可单独使用[方座键帽模型](v18/ECG12_V18_ButtonsOnly.3mf)。两个 3MF 文件只保留几何、朝向和排布，不携带机型参数、耗材配置或 G-code。导入切片软件后先确认打印机、平台、材料与方向，再自行切片。

| 独立零件 | 几何来源 | 特征 |
| --- | --- | --- |
| [Shell](v18/ECG12_V18_Shell.stl) | V17 | 对应 PCD_enclosure 的六个按键孔和两级 OLED 开窗 |
| [EdgeLid](v18/ECG12_V18_EdgeLid.stl) | V16 | 底盖、两侧扣位、信号口开盖方向 |
| [ButtonSet](v18/ECG12_V18_ButtonSet.stl) | V18 | 2.4 × 2.4 mm 方座，三种长度，每种六个 |

## 只需换键帽时

每排的凸线数量标示长度。单线为 4.50 mm，双线为 4.85 mm，三线为 5.20 mm。孔径 3.8 mm，键帽头部直径 3.2 mm，限位肩直径 4.56 mm。断电状态优先检查最短一排是否能自由回弹，再核对不同长度与实物开关的配合。

SW1 是侧面拨动开关，六个正面键孔分别对应 SW2 至 SW7。按键位置在 [dimensions.json](v18/dimensions.json) 中以毫米保存，系由 PCB 焊盘定位变换得到。壳体 STL 的打印朝向与 PCB 俯视视角不同，重建时有显式翻转。

## 从参数重建

在仓库根目录使用 Python。只重排现有 STL、生成标准 3MF 时无需安装依赖。

```sh
python mechanical/make_plate.py
```

从参数重新计算壳体、底盖和键帽时需要 NumPy 与 Manifold。已核对的组合是 64 位 Python 3.14、NumPy 2.5.4、manifold3d 3.5.4。在独立虚拟环境安装 [requirements.txt](requirements.txt) 后运行以下命令。

```sh
python -m pip install -r mechanical/requirements.txt
python mechanical/rebuild.py --check
```

默认结果写入 `build/mechanical/`。原始三件 STL 作为回归基准保留在 `mechanical/v18/`。`--check` 比较各件包围盒和三维布尔对称差。修改设计后，如需导出不同几何，跳过该参数并通过 `--out` 另选一个目录。

- [rebuild.py](rebuild.py) 包含板宽、板深、接口范围、壳壁、开孔、底盖、扣点与键帽的构造逻辑。
- [window-profiles.json](window-profiles.json) 是从归档开窗参考件提取的内外两层轮廓。重建时沿模型 Y 轴平移 3 mm。
- [make_plate.py](make_plate.py) 将三个 STL 编成中性 3MF。默认排布沿用归档的 256 mm 平台布局。较小平台需重新排列。

这套几何使用 2.0 mm 的开关封装标称高度和 0.30 mm 的模拟按压行程。实体开关芯柱、打印偏差、接插件余量及卡扣寿命需要实物确认。
