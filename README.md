<div align="center">
  <img src="images/appicon_256.png" alt="Logo" width="128px" align="center" />
  <p></p>
  <p align="center"><strong>Solidworks2Mayo</strong></p>
  <p align="center">基于 <a href="https://github.com/fougue/mayo">Fougue Mayo v0.10.0</a>（BSD-2-Clause）扩展的 SolidWorks 风格轻量化 3D CAD 看图与工程审图工具</p>
  <p align="center">
    <a href="https://github.com/Evgenyiiii1234/Solidworks2Mayo/releases/latest"><img src="https://img.shields.io/github/v/release/Evgenyiiii1234/Solidworks2Mayo?label=Release&color=blue" alt="Latest Release" /></a>
    <a href="https://github.com/Evgenyiiii1234/Solidworks2Mayo/actions/workflows/ci_windows.yml"><img src="https://github.com/Evgenyiiii1234/Solidworks2Mayo/actions/workflows/ci_windows.yml/badge.svg" alt="Windows x64 CI" /></a>
    <a href="LICENSE.txt"><img src="https://img.shields.io/badge/License-BSD--2--Clause-green.svg" alt="License" /></a>
  </p>
  <p align="center"><strong>简体中文</strong> | <a href="README_en.md">English</a> | <a href="CHANGELOG.md">更新日志</a></p>
</div>

## 项目简介

**Solidworks2Mayo** 是基于开源 3D CAD 查看与转换工具 **[Mayo v0.10.0](https://github.com/fougue/mayo)**（Qt5 + OpenCASCADE）二次开发的 Windows 桌面端分支，完整保留上游 BSD-2-Clause 开源协议与署名。

项目保留了 Mayo 启动快、体积轻、加载 STEP/IGES/BREP 装配体流畅的特点，并围绕 **SolidWorks 日常看图、机械结构审图与 3D 打印切片工作流** 做了系统化扩展：涵盖 SolidWorks 键鼠逻辑、右键鼠标手势轮盘、`Ctrl+K` 全局快搜、多核并行干涉检查与自动半透明透视、3D 几何版本 Diff、装配体 BOM 导出、3D 测量永久钉住、3D 打印悬垂角与热床 DFM 预检、PBR 金属质感与大装配体动态降载 LOD、单实例多标签、SolidWorks/Bambu Studio 快捷联动、静默热重载，以及 **100% 简体中文界面汉化**。

- **上游项目**：[fougue/mayo](https://github.com/fougue/mayo)（v0.10.0）
- **开源协议**：BSD-2-Clause（详见 [LICENSE.txt](LICENSE.txt)）
- **核心技术栈**：C++17、Qt 5.15+、OpenCASCADE 7.8.0、Assimp 6.0.5
- **开箱默认配置**：首次启动即默认启用 **SolidWorks 导航风格**，并自动跟随系统语言（中文 Windows 默认简体中文，其余环境默认英文）。

---

## 快速下载与上手（Windows x64 免安装）

大多数用户无需从源码编译，直接前往 **[Releases 最新版本](https://github.com/Evgenyiiii1234/Solidworks2Mayo/releases/latest)** 下载绿色便携包：

1. 下载 `Solidworks2Mayo-v1.2.0-win64-portable.zip` 并解压到任意目录，双击 **`mayo.exe`** 即可直接运行（已内置全部 Qt / OpenCASCADE / Assimp 运行库）。
2. **单实例多标签打开**：连续打开或双击多个 `.step` / `.stp` 文件会自动合并到当前窗口的新标签页（如需强制开独立新窗口，命令行可传 `--new-window`）。
3. **可选注册 Windows 资源管理器右键菜单与文件关联（免管理员权限，仅写 `HKCU`）**：
   ```powershell
   # 仅添加右键「Open with Solidworks2Mayo」菜单
   pwsh -NoProfile -File scripts/register-file-assoc.ps1

   # 同时设为 .step / .stp / .iges / .igs / .brep / .stl 默认双击打开程序
   pwsh -NoProfile -File scripts/register-file-assoc.ps1 -SetDefaultOpen

   # 卸载所有注册项
   pwsh -NoProfile -File scripts/unregister-file-assoc.ps1
   ```
4. **纯绿色便携配置模式**：在 `mayo.exe` 同目录新建一个空文件 `solidworks2mayo.ini`，程序会自动改为读写该 INI 文件而不再写入 Windows 注册表，U 盘拷贝即可带走全部个人设置。

---

## 界面预览

| 中文主界面与一键自动分色 | 质量属性与材料密度预设 |
| :---: | :---: |
| ![中文主界面与自动分色](doc/screenshots/main_ui_autocolor.png) | ![质量属性与材料密度预设](doc/screenshots/evaluation_mass_properties.png) |

| 装配体物料清单 (BOM) 与 CSV/Markdown 导出 | 3D 打印 DFM 悬垂分析与打印床包络框 |
| :---: | :---: |
| ![装配体 BOM 清单](doc/screenshots/v120_bom.png) | ![3D 打印 DFM 预检](doc/screenshots/v120_print_dfm.png) |

<div align="center">
  <img src="doc/screenshots/evaluation_interference.png" alt="装配体静态干涉检测与红色高亮" width="85%" />
  <p><sub>装配体静态干涉检测：多核并行布尔求交精检干涉体积，v1.2.0 默认自动将干涉零件调为半透明透视内部红色干涉区</sub></p>
</div>

---

## 核心功能一览

### 一、视图、性能渲染与 SolidWorks 操作手感
1. **双击中键整屏显示全图（Fit All）& 中键单击指定旋转中心**：双击滚轮一键拉回全景；中键单击顶点/边线/面设为旋转中心，单击空白背景复位。
2. **标准视角（`Ctrl+1` ~ `Ctrl+7`）与原生正视于（`Space`）**：快速切换六向标准视图与等轴测；`Space` 正视于选中平面/曲面（二次按翻转 180°，未选面回退最近正交标准视图，禁用原生 `InstantZoom`）。
3. **SolidWorks 右键鼠标手势轮盘（v1.2.0 新增）**：短按右键保持常规右键菜单；**按住右键拖动**自动弹出 4 向或 8 向半透明圆形手势轮盘（默认：上=正视于、右=剖面、下=等轴测、左=测量），可在 `工具 -> 选项 -> 图形` 中开关或切换 4/8 方向。
4. **全局命令与零件快搜框（`Ctrl+K`，v1.2.0 新增）**：随时呼出悬浮搜索栏，按关键词一步执行任意命令或直接定位并缩放到指定装配体零件。
5. **PBR 金属质感着色 & 大装配体动态降载 LOD（v1.2.0 新增）**：
   - `显示 -> PBR 金属质感着色`：一键切换 OpenCASCADE PBR 金属/粗糙度光照渲染（RealView 风格）。
   - `大装配体动态降载（LOD）`：大装配体鼠标旋转/平移/缩放时临时降载抗锯齿、开启深度预通与视锥剔除保帧率，松手瞬间恢复精细渲染。
   - `显示 -> 极速预览网格精度`：一键切换粗网格极速加载大装配体。
6. **可视化快捷键方案与按键直接录入（v1.2.0 升级）**：在 `工具 -> 选项 -> 快捷键` 中支持 **Solidworks2Mayo（默认）**、**标准 SolidWorks**（`F` 整屏全图、`Tab` 隐藏、`Ctrl+8` 正视于等）与 **自定义** 三档预设，升级为 **`QKeySequenceEdit` 直接按键盘录入 + 重复键位标红冲突提醒**，保存后免重启实时生效；输入框和弹窗内自动防误触。
7. **导航手感选项**：在 `工具 -> 选项 -> 图形` 中支持反转滚轮缩放、光标位置中心缩放与旋转阻尼系数（`0.00` ~ `0.95`）。

### 二、装配体排查、右键菜单与 BOM
8. **3D 视图 & 模型树统一右键菜单**：选中零件后右键直接执行 **隐藏/显示**、**孤立 / 退出孤立**（退出自动恢复原显隐）、**透明度预设**（25% / 50% / 75% / 不透明）、**缩放到所选**、**在模型树中定位** 以及 **显示全部隐藏（`Shift+H`）**。
9. **模型树实时搜索 & 一键临时自动分色**：顶部搜索框即时过滤零件名并保留父级装配层级；点击 3D 工具栏彩色图标或 `显示 -> 自动着色零件` 为灰白 STEP 装配体一键分色，再次点击无损还原。
10. **装配体一键导出 BOM 清单（v1.2.0 新增）**：`工具 -> 装配体 BOM 清单...` 自动按相同零件合并计数（`Qty`），计算局部无旋转包围盒尺寸（长×宽×高）、单件体积、单重与总重（支持 6 种内置材料密度实时重算），点击行可反选 3D 零件，支持一键导出 Excel 兼容 UTF-8 BOM CSV 或复制 Markdown 表格。

### 三、硬核工程评估：质量属性、测量 PMI、剖切、干涉、Diff 与 3D 打印 DFM
11. **质量属性与包围盒计算**：精确计算包围盒尺寸、体积、表面积、质心坐标与惯性张量，内置 6 种材料预设（6061 铝合金、304 不锈钢、45 号钢、PLA、PETG、碳纤维板及自定义密度）并支持一键复制。
12. **测量增强与 3D 永久钉住标注（PMI，v1.2.0 升级）**：同步显示总距、`ΔX / ΔY / ΔZ` 分量差、孔心距与圆孔直径/半径（`Φ` / `R`），按 `Esc` 退出测量；新增「**钉住到 3D**」与「**清除钉住**」，可在 3D 画面同时保留多条关键尺寸标注，直接配合 `Ctrl+Shift+C` 截出带标注审图。
13. **剖面视图增强**：支持先选平面一键沿面剖切、一键反转剖切方向，按 `S` 快速开关。
14. **多核并行干涉检查与自动半透明透视（v1.2.0 升级）**：包围盒粗筛 + **多线程并发 OpenCASCADE 布尔求交**，支持实时进度计数与中途取消；默认勾选「**使干涉零件半透明透视**」，在普通着色模式下也能一眼看清内部红色干涉实体，清除高亮或关闭弹窗自动恢复透明度。
15. **3D 几何版本对比 / 改图找茬（Geometry Diff，v1.2.0 新增）**：`工具 -> 3D 几何版本对比...` 支持将当前模型与另一版 STEP/IGES/BREP 文件或装配体中两个选中零件做精确 BRep 布尔对比，分别以 **绿色（新增材料）**、**红色（削去材料）**、**半透明灰（未变区域）** 分层叠加显示，并给出增减体积差与质心偏移量。
16. **3D 打印 DFM 预检（v1.2.0 新增）**：`工具 -> 3D 打印预检（DFM）...` 按面法线与 Z 轴夹角标红需支撑悬垂面（自动排除紧贴热床底面，阈值 `20°`–`80°` 可调），一键叠加常见打印机成型体积线框（Bambu A1 mini / P1S·X1C·A1 / H2D / Prusa MK4S / 自定义）校验尺寸适配，并可直达「发送到 Bambu Studio」。

### 四、外部工具联动、热重载、单实例与干净截图
17. **一键用 SolidWorks 打开 & 发送到 Bambu Studio**：按最新版本倒序自动探测本机 SolidWorks 与 Bambu Studio（也可在 `工具 -> 选项 -> 外部工具` 手动配置），支持打开整装配体或将选中子零件导出为 AP214 STEP / 高精度二进制 STL（`0.015 mm` 弦高公差 / `8°` 角度公差）发送切片。
18. **改图静默热重载**：外部程序覆盖保存当前文件时自动静默刷新，保持原有视角、缩放比例及零件显隐/孤立/透明状态。
19. **无 UI 干净截图（`Ctrl+Shift+C`）**：自动隐藏工具栏与视图立方体，直接截入系统剪贴板（支持纯白底 / 透明底，保留已钉住的 3D 尺寸标注）。
20. **单实例多标签与动态窗口标题（v1.2.0 新增）**：重复打开文件自动复用已有窗口，标题栏实时显示 `当前文档名 - Solidworks2Mayo`。

---

## 鼠标与快捷键速查

> 可在 `工具 -> 选项 -> 快捷键` 中一键切换 **Solidworks2Mayo（默认）** 与 **标准 SolidWorks** 预设，或点击输入框直接按键盘自定义组合键（实时冲突提醒、即时生效）。

| 操作 / 功能 | 默认方案（Solidworks2Mayo） | 标准 SolidWorks 预设 |
| :--- | :--- | :--- |
| 整屏显示全图（Fit All） | **双击鼠标中键** | **双击鼠标中键** 或 **`F`** |
| 指定 / 重置旋转中心 | **中键单击** 几何体 / 空白背景 | 同左 |
| 旋转 / 平移 / 缩放（SolidWorks 导航） | 中键拖动 / `Ctrl`+中键拖动 / 滚轮或 `Shift`+中键拖动 | 同左 |
| 右键快捷菜单 | **短按右键**（3D 视图或左侧模型树） | 同左 |
| 右键鼠标手势轮盘 | **按住右键拖动**（4 向 / 8 向可配置） | 同左 |
| 全局命令与零件快搜 | **`Ctrl+K`** | **`Ctrl+K`** |
| 标准视角（前/后/左/右/上/下/等轴测） | **`Ctrl+1`** ~ **`Ctrl+7`** | **`Ctrl+1`** ~ **`Ctrl+7`** |
| 正视于选中面（二次按翻转；未选面回退最近正交视图） | **`Space`** | **`Ctrl+8`** |
| 隐藏 / 显示选中零件 | **`H`** | **`Tab`** |
| 显示全部隐藏零件（并退出孤立） | **`Shift+H`** | **`Shift+Tab`** |
| 带边着色（网格回退着色） | **`X`** | **`X`** |
| 线框显示 | **`Z`** | **`Z`** |
| 开关剖面视图（选中平面时直接沿该面剖切） | **`S`** | **`S`** |
| 开关测量面板 / 退出测量 | **`Ctrl+F`** / **`Esc`** | **`M`** / **`Esc`** |
| 复制无 UI 干净截图到剪贴板 | **`Ctrl+Shift+C`** | **`Ctrl+Shift+C`** |

---

## 支持的 3D 格式

| 格式 | 导入 | 导出 | 说明 |
| :--- | :---: | :---: | :--- |
| STEP | 支持 | 支持 | AP203、AP214、AP242 |
| IGES | 支持 | 支持 | v5.3 |
| BREP | 支持 | 支持 | OpenCASCADE 原生格式 |
| STL | 支持 | 支持 | ASCII / Binary |
| OBJ / glTF / VRML / PLY / OFF / DXF / AMF | 支持 | 部分支持 | 继承自上游 Mayo（含可选 Assimp 插件） |

---

## Windows 源码构建说明

### 依赖环境
- Visual Studio 2022（MSVC v143 / C++17，Windows 10 SDK）
- CMake（>= 3.16）与 Ninja
- Qt 5.15.2（MSVC 2019 64 位）
- OpenCASCADE 7.8.0（64 位 MSVC 版本）
- Assimp 6.0.5（可选，启用 `-DMayo_BuildPluginAssimp=ON` 时需要）

### 关于含空格路径的虚拟盘映射
由于上游 `cmake/OpenCascadeWin.cmake` 限制 OpenCASCADE 及源码路径不能包含空格，如果工作目录路径含有空格，请先用 `subst` 映射一个临时盘符（示例为 `W:`）：

```powershell
subst W: "你的工作区路径"
```

### 配置、编译与测试（PowerShell 7 / Ninja / Release）

```powershell
cmake -S W:/Solidworks2Mayo -B W:/Solidworks2Mayo/build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DQT_DIR="W:/deps/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5" `
  -DOpenCASCADE_DIR="W:/deps/OpenCASCADE-7.8.0-vc14-64/opencascade-7.8.0" `
  -Dassimp_DIR="W:/deps/assimp-6.0.5/lib/cmake/assimp-6.0" `
  -DMayo_EnablePch=ON `
  -DMayo_BuildPluginAssimp=ON `
  -DMayo_BuildTests=ON

cmake --build W:/Solidworks2Mayo/build --parallel
ctest --test-dir W:/Solidworks2Mayo/build --output-on-failure
```

### 打包 Windows x64 绿色便携包

项目自带 PowerShell 7 打包脚本 `scripts/package-win64.ps1`，会自动收集可执行文件、Qt/OpenCASCADE/Assimp Release 运行库、`qt.conf`、`opencascade.conf`、文件关联脚本与文档，生成免安装 `.zip` 和 `.sha256`（推送 `v*` 标签时 [.github/workflows/ci_windows.yml](.github/workflows/ci_windows.yml) 也会自动构建、自检并发布 GitHub Release）：

```powershell
pwsh -NoProfile -File scripts/package-win64.ps1 `
  -BuildDir build `
  -QtDir "W:/deps/Qt/5.15.2/msvc2019_64" `
  -OcctRoot "W:/deps/OpenCASCADE-7.8.0-vc14-64" `
  -AssimpDir "W:/deps/assimp-6.0.5" `
  -OutputDir dist `
  -VersionTag v1.2.0
```

> 如需定制菜单栏「帮助 -> 报告错误」跳转的 Issues 地址，可在 CMake 配置时传入 `-DSolidworks2Mayo_IssuesUrl="https://github.com/<你的用户名>/Solidworks2Mayo/issues"`。构建完成后执行 `subst W: /D` 即可取消临时虚拟盘。

### 更新与编译多语言翻译（中 / 英）
确保 Qt `bin/` 目录下的 `lupdate` 与 `lrelease-pro` 已在 `PATH` 中，在项目根目录运行：

```bat
scripts\update-i18n.bat
scripts\release-i18n.bat
```

重新编译 `mayo` 与 `test-mayo-widgets` 后，更新的 `i18n/mayo_zh.qm` 会自动通过 `i18n/mayo.qrc` 打包进可执行文件。

---

## 致谢与许可

本项目基于 [Fougue SAS](https://www.fougue.pro) 开源的 [Mayo v0.10.0](https://github.com/fougue/mayo) 开发，继续沿用 **BSD-2-Clause** 许可协议，感谢 Mayo、OpenCASCADE 与 Qt 社区的贡献。
