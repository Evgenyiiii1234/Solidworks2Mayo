<div align="center">
  <img src="images/appicon_256.png" alt="Logo" width="128px" align="center" />
  <p></p>
  <p align="center"><strong>Solidworks2Mayo</strong></p>
  <p align="center">基于 <a href="https://github.com/fougue/mayo">Fougue Mayo v0.10.0</a>（BSD-2-Clause）扩展的 SolidWorks 风格轻量化 3D CAD 看图工具</p>
  <p align="center"><strong>简体中文</strong> | <a href="README_en.md">English</a></p>
</div>

## 项目简介

**Solidworks2Mayo** 是基于开源 3D CAD 查看与转换工具 **[Mayo v0.10.0](https://github.com/fougue/mayo)**（Qt5 + OpenCASCADE）二次开发的 Windows 桌面端分支，完整保留上游 BSD-2-Clause 开源协议与署名。

项目保留了 Mayo 启动快、体积轻、加载 STEP/IGES/BREP 装配体流畅的特点，并针对 **SolidWorks 日常看图、结构审图与 3D 打印切片工作流** 做了系统化扩展：补充了 SolidWorks 常用看图快捷键、原生「正视于（Normal To）」、装配体排查右键菜单、质量属性与干涉检查、SolidWorks/Bambu Studio 快捷联动、文件热重载与干净截图，以及 100% 简体中文界面汉化。

- **上游项目**：[fougue/mayo](https://github.com/fougue/mayo)（v0.10.0）
- **开源协议**：BSD-2-Clause（详见 [LICENSE.txt](LICENSE.txt)）
- **核心技术栈**：C++17、Qt 5.15+、OpenCASCADE 7.8.0、Assimp（可选）
- **开箱默认配置**：首次启动即默认启用 **SolidWorks 导航风格**，并自动跟随系统语言（中文 Windows 默认简体中文，其余环境默认英文）。

---

## 界面预览

| 中文主界面与一键自动分色 | 质量属性与包围盒计算 |
| :---: | :---: |
| ![中文主界面与自动分色](doc/screenshots/main_ui_autocolor.png) | ![质量属性与材料密度预设](doc/screenshots/evaluation_mass_properties.png) |

<div align="center">
  <img src="doc/screenshots/evaluation_interference.png" alt="装配体静态干涉检测与红色高亮" width="85%" />
  <p><sub>装配体静态干涉检测：布尔求交精检干涉体积，配合线框视图直观透视内部红色干涉区域</sub></p>
</div>

---

## 核心扩展功能（15 项 SolidWorks 工作栈适配）

### 一、视图与操作手感
1. **双击鼠标中键 = 整屏显示全图（Fit All）**：还原 SolidWorks 习惯，双击滚轮即可拉回全景，不额外占用键盘按键。
2. **标准视角快捷键（`Ctrl+1` ~ `Ctrl+7`）**：快速切换前视（`Ctrl+1`）、后视（`Ctrl+2`）、左视（`Ctrl+3`）、右视（`Ctrl+4`）、上视（`Ctrl+5`）、下视（`Ctrl+6`）、等轴测（`Ctrl+7`），与 `Space` 正视于配合使用。
3. **中键单击指定旋转中心**：中键单击任意顶点、边线或面即可将该处设为后续旋转中心，看大装配体局部细节不跑偏；中键单击空白背景恢复默认中心。
4. **导航手感选项**：在 `工具 -> 选项 -> 图形` 中支持反转滚轮缩放方向、开启光标位置中心缩放，以及调节旋转阻尼系数（`0.00` ~ `0.95`）；首次启动默认使用 **SolidWorks 导航风格**。
   - *内置可切换的快捷键方案（`工具 -> 选项 -> 快捷键`）：支持 **Solidworks2Mayo（默认）**、**标准 SolidWorks**（如 `F` 整屏显示全图、`Tab` 隐藏零件等）与 **自定义** 绑定，修改后即时生效无需重启。默认方案保留 `Space` 正视于选中平面/曲面（二次按翻转 180°，未选面时对齐最近正交标准视图，并禁用原生 `InstantZoom`）、`Ctrl+F` 开关测量、`H` 切换选中项显隐、`X` 带边着色、`Z` 线框，且在输入框与弹窗内自动防误触。*

### 二、装配体排查与右键菜单
5. **3D 视图 & 模型树统一右键菜单**：选中零件后右键直接执行 **隐藏/显示**、**孤立 / 退出孤立**（退出后自动恢复孤立前的显隐状态）、**透明度调节**（25% / 50% / 75% / 不透明）、**缩放到所选**、**在模型树中定位** 以及 **显示全部隐藏**（`Shift+H`）。
6. **模型树搜索与过滤**：在左侧模型树顶部提供实时搜索框，支持不区分大小写的零件名过滤，自动保留匹配项的父级装配层级并展开定位。
7. **一键临时自动分色**：面对导出来通体灰色的 STEP 装配体，可一键按零部件临时分配区分色（点击 3D 工具栏图标或 `显示 -> 自动分色`），再次点击恢复原始外观，不修改源文件。

### 三、工程评估：质量属性、测量、剖切与干涉
8. **质量属性与包围盒计算**：基于 OpenCASCADE BRep 精确计算单个零件或整个装配体的 **包围盒尺寸（长 × 宽 × 高）**、**体积**、**表面积**、**质心坐标（X, Y, Z）** 与 **惯量张量**，内置 6 种常用材料密度预设（6061 铝合金、304 不锈钢、45 钢、PLA、PETG、碳纤维板及自定义密度）估算质量（`g` / `kg`），支持一键复制结果。
9. **测量面板增强**：选择两点、两面或圆孔时，除总距离外同步显示 **`ΔX / ΔY / ΔZ` 分量差**、**孔心距** 以及 **圆孔直径/半径（`Φ` / `R`）**，支持一键复制数值与按 `Esc` 快速退出测量。
10. **剖面视图增强**：支持先选中一个平面再一键沿该面剖切、一键反转剖切方向，并提供 **`S`** 快捷键快速开关剖面视图。
11. **装配体静态干涉检查**：采用包围盒粗筛 + OpenCASCADE BRep 布尔求交精检，可对选中零件或整个装配体检测实体干涉，支持 **实时进度计数与中途取消**，在列表中给出干涉零件对与干涉体积，并在 3D 视图中以半透明红色高亮干涉区域。

### 四、外部工具联动、热重载与截图
12. **一键用 SolidWorks 打开**：自动按最新版本优先探测本机已安装的 SolidWorks（不绑定特定年份），支持一键调起打开当前 CAD 文件，或将装配体中选中的单个/多个子零件临时导出为 STEP 单独用 SolidWorks 打开修改。
13. **单零件高精度导出 / 一键发送到 Bambu Studio**：右键选中零件可直接导出 AP214 STEP 或高精度二进制 STL（`0.015 mm` 弦高公差 / `8°` 角度公差），或一键发送到 Bambu Studio 切片；外部程序路径通过 Windows 注册表与常规安装位置自动探测，并可在 `工具 -> 选项 -> 外部工具` 中手动配置，源码中不含个人本地路径硬编码。
14. **改图后静默热重载**：当打开的 STEP 等文件在磁盘上被外部程序（如 SolidWorks）覆盖导出时，自动重新加载模型，同时保持当前的相机视角、缩放比例以及零件的显隐/孤立/透明状态。
15. **无 UI 干净截图直接复制到剪贴板（`Ctrl+Shift+C`）**：自动隐藏工具栏与视图立方体，直接将 3D 画面截入系统剪贴板方便粘贴到报告或聊天工具中，支持配置 **纯白底** 或 **透明背景**。

---

## 鼠标与快捷键速查

> 可在 `工具 -> 选项 -> 快捷键` 中一键切换 **Solidworks2Mayo（默认）** 与 **标准 SolidWorks** 预设，或逐项自定义任意按键，保存后即时生效。

| 操作 / 功能 | 默认方案（Solidworks2Mayo） | 标准 SolidWorks 预设 |
| :--- | :--- | :--- |
| 整屏显示全图（Fit All） | **双击鼠标中键** | **双击鼠标中键** 或 **`F`** |
| 指定旋转中心 | **中键单击** 顶点 / 边线 / 面 | **中键单击** 顶点 / 边线 / 面 |
| 重置旋转中心 | **中键单击** 空白背景 | **中键单击** 空白背景 |
| 旋转 / 平移 / 缩放（SolidWorks 导航） | 按住中键拖动 / `Ctrl` + 中键拖动 / 滚轮或 `Shift` + 中键拖动 | 同左 |
| 右键快捷菜单 | **右键单击**（3D 视图或左侧模型树） | 同左 |
| 标准视角（前/后/左/右/上/下/等轴测） | **`Ctrl+1`** ~ **`Ctrl+7`** | **`Ctrl+1`** ~ **`Ctrl+7`** |
| 正视于选中面（二次按翻转；未选面回退最近正交视图） | **`Space`** | **`Ctrl+8`** |
| 隐藏 / 显示选中零件 | **`H`** | **`Tab`** |
| 显示全部隐藏零件（并退出孤立） | **`Shift+H`** | **`Shift+Tab`** |
| 带边着色（网格回退着色） | **`X`** | **`X`** |
| 线框显示 | **`Z`** | **`Z`** |
| 开关剖面视图（选中平面时直接沿该面剖切） | **`S`** | **`S`** |
| 开关测量面板 | **`Ctrl+F`** | **`M`** |
| 退出测量模式 | **`Esc`** | **`Esc`** |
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
- Assimp（可选，启用 `-DMayo_BuildPluginAssimp=ON` 时需要）

### 关于含空格路径的虚拟盘映射
由于上游 `cmake/OpenCascadeWin.cmake` 限制 OpenCASCADE 及源码路径不能包含空格，如果工作目录路径含有空格，请先用 `subst` 映射一个临时盘符（示例为 `W:`）：

```powershell
subst W: "你的工作区路径"
```

### 配置与编译（PowerShell 7 / Ninja / Release）

```powershell
cmake -S W:/Solidworks2Mayo -B W:/Solidworks2Mayo/build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DQT_DIR="W:/deps/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5" `
  -DOpenCASCADE_DIR="W:/deps/OpenCASCADE-7.8.0-vc14-64/opencascade-7.8.0" `
  -Dassimp_DIR="W:/deps/assimp-6.0.5/lib/cmake/assimp-6.0" `
  -DMayo_BuildPluginAssimp=ON `
  -DMayo_BuildTests=ON

cmake --build W:/Solidworks2Mayo/build --parallel
```

### 运行自动化测试

```powershell
ctest --test-dir W:/Solidworks2Mayo/build --output-on-failure
```

### 打包 Windows x64 绿色便携包

项目自带 PowerShell 7 打包脚本 `scripts/package-win64.ps1`，会自动收集可执行文件、Qt/OpenCASCADE/Assimp Release 运行库、`qt.conf`、`opencascade.conf` 与文档，生成免安装 `.zip` 压缩包和 `.sha256` 校验文件（推送 `v*` 标签时 GitHub Actions `.github/workflows/ci_windows.yml` 也会自动构建并发布 Release）：

```powershell
pwsh -NoProfile -File scripts/package-win64.ps1 `
  -BuildDir build `
  -QtDir "W:/deps/Qt/5.15.2/msvc2019_64" `
  -OcctRoot "W:/deps/OpenCASCADE-7.8.0-vc14-64" `
  -AssimpDir "W:/deps/assimp-6.0.5" `
  -OutputDir dist `
  -VersionTag v0.10.0
```

> 如需定制菜单栏「帮助 -> 报告错误」跳转的 Issues 地址，可在 CMake 配置时传入 `-DSolidworks2Mayo_IssuesUrl="https://github.com/<你的用户名>/Solidworks2Mayo/issues"`（GitHub Actions CI 会自动指向当前仓库）。

构建完成后如需取消临时虚拟盘，执行 `subst W: /D` 即可。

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
