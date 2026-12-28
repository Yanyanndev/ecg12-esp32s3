# 从嘉立创工程重建离线查看器

[打开网页](https://654669554.github.io/ecg12-esp32s3/?pcb=ctrl) · [原生工程](../../hardware/ECG12-ESP32.epro2) · [依赖许可](../../docs/THIRD-PARTY.txt)

`docs/index.html` 包含本版本的嘉立创 EDA 专业版工程和 EasyEDA Viewer 0.7.17。浏览器本地解析原生文件，不会向云服务上传图纸。直接打开 HTML 即可查看。按钮「图纸」用于选原理图与 PCB，滚轮可放大，「适合窗口」恢复全图。点「图层与属性」可打开展示选项，查看焊盘、走线、铺铜等。顶层与底层预设只画对应侧铜线、丝印、钻孔、多层焊盘和板框。预览图没有开启铺铜。生产和校核请使用原生编辑器及制造文件。

## 重建

在本仓库根目录运行。需要 Git、Node.js 22 或 24 及 npm。将独立的上游仓库放在同级目录。在离线环境中，先准备好同一提交的依赖。

```sh
git clone https://github.com/easyeda/easyeda-viewer.git ../easyeda-viewer
git -C ../easyeda-viewer checkout --detach 6afb7258e8e46bd636240e8113a48a883f9488f8
npm --prefix ../easyeda-viewer ci --ignore-scripts
node tools/pcb-viewer/build.mjs ../easyeda-viewer
```

构建脚本读取 `board.json`、`board.ts` 和 `board.css`，将本仓库的原生工程内嵌到单个 HTML，并校对上游版本。更换板卡后先检查内部文档名，再更新 `board.json`。生成文件位于 `docs/`，可用 GitHub Pages 直接托管。当前导出文件摘要如下。

```text
404ec4e1123bec569c43d315f3c9231754e4d39da673b38ef7c6b222f72f3cef  hardware/ECG12-ESP32.epro2
```

本项目使用 [EasyEDA Viewer](https://github.com/easyeda/easyeda-viewer/tree/6afb7258e8e46bd636240e8113a48a883f9488f8) 的嵌入 API，自行实现加载页、按板直达、图层预设与响应式界面。上游代码未作修改。此预览仅用于审阅，不能替代 ERC、DRC、制板和台架检查。
