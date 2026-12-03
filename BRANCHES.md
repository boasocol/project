# 分支约定：兼容性版本 / 定制动画版本

本仓库用分支区分「一套代码适配所有皮肤」和「为某个版本单独定制的动画效果」。
**改动落地前先确认自己在哪个分支上。**

| 分支 | 用途 | 谁在用 |
| --- | --- | --- |
| `main` | 发布线，只收 PR 合入 | 对外 |
| `test1` | **兼容性版本**（当前所有已交付固件都出自这里） | 国风 5.0 / 08 内置版 / 其它皮肤通用 |
| `国风定制` | **国风版本的定制动画线**（从这里出「国风定制版」固件） | 国风这一个版本专用 |
| `anim-custom` | 定制动画的**通用样板/占位**（只有本文档，无行为改动） | 给还没起名的下一个版本当模板 |

> 命名规范：一个版本一条分支，用「<版本名>定制」，如 `国风定制`；
> 分支拉出的起点必须是当时 `test1` 的最新提交（保证兼容性基线一致）。

## 什么算「定制动画」

放进 `anim-custom` 的：

- 只有某个皮肤/版本才有的角色帧、待机/唤醒/闹铃动作编排、过渡动画
- 按版本调过的动画帧率、停顿帧、缓动步进
- 特定版本的装饰性动效（花瓣飘落、粒子、光效等）
- 特定版本的三键交互。交互规则通过独立的 `CUSTOM_KEYS` 开关启用。

留在 `test1` 的（兼容性改动，所有皮肤都得成立）：

- 三屏布局/坐标/字号的通用逻辑
- 闹钟、倒计时、贪睡、整点报时的行为逻辑
- 皮肤资源读取（SKIN/CNTL/SICO/FONT/SPR 容器）、打包器、缺省回退
- bug 修复：能被任何皮肤复现的问题一律回 `test1`

判断标准一句话：**「换一套皮肤/镜像还能不能正常工作」——能，就是兼容性；不能，就是定制。**

## 硬性规则

1. **单向流动**：`test1` → `anim-custom` 可以随时 `merge`/`cherry-pick`；
   反向（`anim-custom` → `test1`）**只能逐条挑拣**，且必须先证明"没开定制宏时与 test1 逐像素一致"。
2. **定制代码必须可关闭**：每个版本的定制动画用宏/配置隔离
   （建议 `app/custom_anim.h` 里 `#define CUSTOM_ANIM_VERSION 0`，0 = 关 = 兼容行为），
   关闭时编译产物必须与 `test1` 等价——不允许"删了定制代码就编不过"。
3. **一个版本一个提交组**：交付某版本时在 `anim-custom` 上单独提交（消息里写清版本名 +
   镜像包名 + 验证截图路径），方便只给这个版本出货。
4. **镜像与固件成对**：定制动画常常依赖该版本的 Flash 镜像（精灵/动画帧在 SPR 里）。
   提交说明里必须写清"配哪个镜像包、要不要重烧"。
5. **不让 test1 变脏**：不要为了某个版本的动画去改 `test1` 的默认参数、默认文案、默认帧率。

## 编译定制三键固件

在固件项目根目录打开 PowerShell，再执行以下命令。

```powershell
& ([scriptblock]::Create((Get-Content out\build.ps1 -Raw))) -CustomKeys
```

编译输出为 `out/firmware-custom-keys.hex` 和 `out/firmware-custom-keys.elf`。
使用 HT32-IDE 时，先确认构建目标为 HT32L52241，再在编译器预处理器宏中加入 `CUSTOM_KEYS=1`。常规构建默认关闭该选项。
定制三键使用现有皮肤的数字和标题资源，此改动可搭配原有外置 Flash 镜像。

## 国风四季固件和镜像

该版本从美术原始 PNG/GIF 打包。在固件项目根目录执行以下命令，Python 需要 Pillow 和 NumPy。

```powershell
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui" --flash-mib 2
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui2.0"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui2.0" --flash-mib 2
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui3.0"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui3.0" --flash-mib 2
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui4.0"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui4.0" --flash-mib 2
```

- 从本目录的 `HT32-IDE/HT32` 构建 Debug 配置，主控 HT32L52241 烧写 `HT32-IDE/HT32/Debug/code_guofeng.hex`。
- 本分支的 HT32-IDE 工程在 Debug 和 Release 都启用 `CUSTOM_SEASONS=1` 与 `CUSTOM_KEYS=1`，并编译 `custom_seasons.c`。IDE 下载后可用串口的 `sprite decoder=A4/IDX8 source=SEAS` 和 `nstates=4` 确认定制固件已运行。
- 外置 SPI NOR 按实际容量选用 `ui-skin/out/flash_seasons_8m.bin`（64 Mbit）或 `ui-skin/out/flash_seasons_2m.bin`（16 Mbit）。两份镜像和同一份新版固件配套，均从偏移 `0x000000` 烧录。
- 国风四季 UI 2.0 识别 `时间.png` 和 `时间（抠图）.png`，使用加大的温湿度文字和新的显示框，生成 `flash_seasons_v2_8m.bin` 与 `flash_seasons_v2_2m.bin`。从四季 UI 1.0 升级时沿用现有四季固件，只更换外置 Flash 镜像。
- 国风四季 UI 3.0 更新主页三组人物动画，识别 `时间_接收指令.gif`，生成 `flash_seasons_v3_8m.bin` 与 `flash_seasons_v3_2m.bin`。升级时保留现有四季固件，按外置 Flash 容量换烧镜像。
- 国风四季 UI 4.0 的 `倒计时.png` 提供待机文案「四季更迭，静候新章启」，和新增的字模一起打进 `flash_seasons_v4_8m.bin` 或 `flash_seasons_v4_2m.bin`。搭配新版 MCU 固件，停铃恢复预设后也显示该文案。
- 2 MiB 镜像将动画帧无损转换为 RGB565 调色板索引并复用重复帧，保留四季底图、帧数和透明边缘。
- 脚本默认从 `ui-skin/assets/fonts` 读取霞鹜文楷与思源宋体，可用 `--text-font`、`--numeral-font` 指定字体文件。
- 「计晷」按倒计时百分比换季。「流晷」每 30 分钟换季，120 分钟停表。换季气泡和「流晷」字模随外置镜像交付，升级时成对烧录固件和镜像。

## 新增一个版本的定制动画（流程）

1. `git checkout anim-custom && git pull`
2. 在该版本自己的文件里实现（建议 `app/custom_anim_<版本名>.c`），只通过
   `custom_anim.h` 暴露的钩子被调用；`CUSTOM_ANIM_VERSION` 选到该版本才编译进去。
3. 验证三件事：
   - 该版本：动画按设计跑（给截图/帧序列）
   - `CUSTOM_ANIM_VERSION 0`：与 `test1` 的固件**逐像素一致**（拿同一镜像各跑一遍对比）
   - 其它皮肤（08 内置版 / 旧国风）：不受影响
4. 提交并推送 `anim-custom`；出货时在提交说明里标好版本与镜像。
