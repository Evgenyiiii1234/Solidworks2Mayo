# Changelog / 更新日志

本项目基于 [Fougue Mayo v0.10.0](https://github.com/fougue/mayo)（BSD-2-Clause）持续维护与扩展。以下按版本记录主要功能变更与工程改进。

---

## [v1.2.0] - 2026-12-30

### 新增与改进（中文）

#### 工程评估与分析
1. **多线程装配体干涉检测 + 干涉零件自动半透明透视**
   - 装配体干涉检测中的 OpenCASCADE BRep 布尔求交计算改为多线程并行处理，缩短多零件装配体排查耗时。
   - 干涉检查窗口新增「使干涉零件半透明」选项（默认开启）：高亮红色干涉实体时，自动将发生干涉的零件设为 75% 透明度，无需手动切线框即可直接看清内部干涉区；取消勾选、清除高亮或关闭窗口后自动恢复零件原有透明度。
2. **3D 几何模型对比（Geometry Diff）**
   - 支持将当前模型与外部 `STEP / IGES / BREP` 文件对比，或直接对比当前装配体中选中的两个零件。
   - 后台异步执行 BRep 布尔运算并显示进度条与取消按钮，统计基准/目标体积、新增体积、移除体积、净体积差与质心偏移量，并识别完全一致模型。
   - 3D 视图以绿色（新增）、红色（移除）、半透明灰（未变更）分层叠加展示，支持按层显隐与一键清理并还原原始装配体可见状态。
3. **装配体物料清单（BOM）统计与导出**
   - 新增非模态 BOM 窗口，支持按「整个装配体」或「当前选中项」汇总唯一零件、实例数量、包围盒尺寸（`L × W × H mm`）、单件体积（`cm³`）、单件质量与总质量（`g` / `kg`）。
   - 内置 6 种常用材料密度预设与自定义密度，切换密度时全表即时重算；支持按零件名实时过滤，点击任意表格行可在 3D 视图中同步选中该零件的全部实例。
   - 支持导出 UTF-8 CSV 文件，以及一键复制 Markdown 表格或 CSV 文本。
4. **3D 测量尺寸常驻钉选（PMI Pinning）**
   - 测量面板新增「钉选到 3D（Pin to 3D）」与「清除钉选（Clear Pinned）」按钮（显示当前钉选数量）。
   - 钉选后的 3D 标注独立保留在视口中，继续测量其他几何或关闭测量面板都不会被清除；切换测量单位时同步更新数值，使用 `Ctrl+Shift+C` 无 UI 截图时会自动包含这些 3D 标注。
5. **3D 打印可制造性检查（DFM 悬垂分析与成型空间校验）**
   - 支持按选中零件或整个装配体检测悬垂面，悬垂角度阈值可在 `20°–80°` 间实时调节（默认 `45°`），以红色网格叠加高亮悬垂区域并给出悬垂面积、占比及三角面数。
   - 内置常用机型成型体积预设（Bambu Lab A1 mini / P1S / X1C / A1 / H2D、Prusa MK4S）及自定义 X/Y/Z 尺寸，在 3D 视口绘制成型空间线框并提示是否超限，支持一键发送到 Bambu Studio。

#### 渲染性能与交互体验
6. **PBR 金属质感着色与大装配体动态旋转 LOD**
   - 在 `工具 -> 选项 -> 图形` 新增 PBR 着色开关，可在经典 Phong 与 PBR 物理着色模型间切换，配合适配光照增强金属件高光与倒角层次。
   - 新增大装配体动态旋转 LOD（默认开启）：当场景对象数量达到阈值时，旋转/平移/缩放过程中临时关闭 MSAA 抗锯齿并开启深度预处理以保持帧率流畅，停止操作后立即恢复原渲染质量并重绘。
7. **SolidWorks 风格右键鼠标手势轮盘**
   - 在 3D 视口内按住鼠标右键拖动超过死区即可弹出半透明径向手势轮盘（支持 4 向 / 8 向配置，可在选项中开关），快速触发视图或常用工具命令；短按右键保持原有上下文菜单不受影响，按 `Esc` 可取消手势。
8. **全局命令与零件快速搜索面板（`Ctrl+K`）+ 可视化快捷键编辑器**
   - 按 `Ctrl+K` 调出无边框速搜面板，支持多关键词即时检索所有菜单命令与当前装配体零件名，上下键选择、回车直接执行命令或在 3D 视图定位选中零件。
   - `工具 -> 选项 -> 快捷键` 升级为可视化按键录入控件（`QKeySequenceEdit` + 清除按钮），直接按组合键即可绑定，并实时检测快捷键冲突以红框和提示文字标出。

#### 桌面集成、构建与开源仓库规范
9. **单实例多标签 IPC、动态窗口标题、便携配置与免管理员右键关联**
   - 基于纯 Win32 `Mutex` + `Named Pipe` 实现单实例检测与多文件传递（不引入额外的 `Qt5Network` 运行库依赖）：在已运行状态下再次双击文件或命令行启动，自动激活现有窗口并在新标签页打开模型。
   - 主窗口标题随当前活动文档动态更新；支持读取程序同目录下的 `solidworks2mayo.ini` 作为便携模式配置文件。
   - 新增 PowerShell 7 免管理员注册脚本 `scripts/register-file-assoc.ps1` 与卸载脚本 `scripts/unregister-file-assoc.ps1`，在 `HKCU` 下注册资源管理器「Open with Solidworks2Mayo」右键菜单及可选默认双击打开关联（`.step`、`.stp`、`.iges`、`.igs`、`.brep`、`.stl`），注册后立即通知资源管理器刷新。
10. **版本升级、CI 加速与开源协作模板**
    - 版本号升级至 `v1.2.0`，在「关于」对话框和 Windows 资源信息中明确展示 `Solidworks2Mayo` 与上游 `Mayo v0.10.0 by Fougue` 署名。
    - Windows CI 工作流升级至 `actions/checkout@v5` / `actions/cache@v5`，增加分支并发取消策略与 `-DMayo_EnablePch=ON` 预编译头加速；便携打包脚本 `scripts/package-win64.ps1` 默认版本更新为 `v1.2.0`，并随包附带 `CHANGELOG.md` 与 `scripts/` 文件关联脚本。
    - 新增 `.gitattributes`、中英双语 GitHub Issue 模板（缺陷反馈 / 功能建议）及本变更日志。

### English Summary (v1.2.0)

- **Parallel Interference Detection & Clash X-Ray**: Multi-threaded BRep boolean clash checks with an enabled-by-default option to turn interfering parts 75% translucent and automatically restore original transparencies on clear/close.
- **PBR Metallic Shading & Dynamic Rotation LOD**: Toggleable OpenCASCADE PBR shading model and automatic dynamic LOD during orbit/pan/zoom on large assemblies (temporarily disabling MSAA while dragging, restoring immediately on release).
- **3D Geometry Diff**: Asynchronous BRep diff against an external `STEP/IGES/BREP` file or between two selected assembly parts, showing volume/centroid deltas and toggleable Green (Added) / Red (Removed) / Translucent Gray (Unchanged) 3D overlays.
- **Assembly BOM Exporter**: Non-modal BOM dialog with material density presets, live search filter, click-to-select all part instances in 3D, UTF-8 CSV export, and Markdown/CSV clipboard copy.
- **Persistent 3D PMI Measurement Pinning**: Pin active 3D measurement displays so they stay visible across selections, after exiting Measure mode, and inside `Ctrl+Shift+C` clean screenshots, with unit updates and a Clear Pinned action.
- **3D Print DFM Overhang & Build-Volume Check**: Interactive overhang angle analysis (`20°–80°`, red overlay + area stats), printer build-volume wireframe presets (Bambu Lab A1 mini / P1S / X1C / A1 / H2D, Prusa MK4S, Custom), and one-click *Send to Bambu Studio*.
- **SolidWorks Right-Click Mouse Gestures**: 4-way / 8-way radial wheel triggered on right-mouse drag without interfering with standard right-click context menus.
- **`Ctrl+K` Command & Part Palette + Visual Shortcut Editor**: Instant command and assembly part search popup, plus `QKeySequenceEdit` shortcut fields with clear buttons and live duplicate-binding warnings.
- **Single-Instance Multi-Tab IPC, Dynamic Title, Portable INI & No-Admin File Associations**: Pure Win32 mutex/named-pipe single-instance forwarding (zero extra Qt DLLs), dynamic window title, `solidworks2mayo.ini` portable config support, and `HKCU` scripts (`scripts/register-file-assoc.ps1`, `scripts/unregister-file-assoc.ps1`) bundled in the portable ZIP.
- **Versioning, CI & Open-Source Polish**: Bumped to `v1.2.0` (preserving `Based on Mayo v0.10.0 by Fougue` attribution), upgraded CI to `checkout@v5` / `cache@v5` with concurrency control and `-DMayo_EnablePch=ON`, and added `.gitattributes`, bilingual GitHub Issue Forms, and `CHANGELOG.md`.

---

## [v0.10.0-sw1] - 2026-12-28

### 首个开源版本（中文）

基于上游 **Fougue Mayo v0.10.0** 完成首批 15 项 SolidWorks 工作流适配、完整简体中文汉化及 Windows x64 绿色便携发布：

- **视图导航与快捷键**：首次启动默认启用 SolidWorks 导航风格；支持中键双击 Fit All、`Ctrl+1`~`Ctrl+7` 标准视角、中键单击几何指定旋转中心、滚轮缩放方向与旋转阻尼配置，以及可热切换的「Solidworks2Mayo（默认）」与「标准 SolidWorks」快捷键预设（含 `Space` 正视于选中面）。
- **装配体排查与右键菜单**：3D 视口与模型树统一右键菜单（隐藏/显示、孤立/退出孤立、透明度预设、缩放到所选、在模型树定位、显示全部隐藏 `Shift+H`）；模型树实时搜索过滤；一键临时自动分色。
- **工程评估**：BRep 精确质量属性与包围盒计算（含 6 种材料密度预设）；测量面板显示 `ΔX/ΔY/ΔZ`、孔心距与圆孔直径/半径（`Φ`/`R`）；选中平面一键剖切与反转剖切方向（`S`）；装配体静态干涉检测与红色实体高亮。
- **外部工具联动、热重载与截图**：通过注册表自动探测 SolidWorks / Bambu Studio，支持一键用 SolidWorks 打开当前文件或选中子零件、单零件高精度 STEP/STL 导出、一键发送到 Bambu Studio；文件外部覆盖后静默热重载并保持视角与零件显隐状态；`Ctrl+Shift+C` 无 UI 干净截图直达剪贴板（支持白底/透明底）。
- **多语言与便携打包**：100% 简体中文界面翻译（中文系统默认自动切换），提供 PowerShell 7 便携打包脚本 `scripts/package-win64.ps1` 与 GitHub Actions Windows x64 自动构建及 Release 发布。

### English Summary (v0.10.0-sw1)

- Initial open-source release based on **Fougue Mayo v0.10.0** (BSD-2-Clause) with 15 SolidWorks-aligned extensions: SolidWorks default navigation, MMB double-click Fit All, click-to-pivot rotation, `Ctrl+1`–`Ctrl+7` standard views, `Space` Normal To, switchable shortcut presets, unified 3D/model-tree context menu (Hide/Isolate/Transparency/Locate), model tree search, one-click Auto Color Parts, BRep mass properties with material presets, enhanced measurements (`ΔX/ΔY/ΔZ`, `Φ`/`R`), planar face sectioning, assembly static interference detection, auto-detected SolidWorks & Bambu Studio integration, view-preserving silent hot-reload, and `Ctrl+Shift+C` clean UI-free clipboard screenshots.
- Complete Simplified Chinese (`ZH`) & English (`EN`) localization, Windows x64 portable ZIP packaging (`scripts/package-win64.ps1`), and automated GitHub Actions CI/Release workflow.
