# 分支约定：兼容性版本 / 定制动画版本

本仓库用分支区分「一套代码适配所有皮肤」和「为某个版本单独定制的动画效果」。
**改动落地前先确认自己在哪个分支上。**

| 分支 | 用途 | 谁在用 |
| --- | --- | --- |
| `main` | 发布线，只收 PR 合入 | 对外 |
| `test1` | **兼容性版本**（当前所有已交付固件都出自这里） | 国风 5.0 / 08 内置版 / 其它皮肤通用 |
| `国风定制` | **国风版本的定制动画线**（从这里出「国风定制版」固件） | 国风这一个版本专用 |
| `狼羊定制` | 狼追羊的追逐动画线（产品名「羊狼 UI 3.0」） | 羊狼 UI 3.0 |
| `运动定制` | 帆船航行的运动版（倒计时里小船随剩余时间从左划到右） | 运动 UI |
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

## 编译兼容固件

在 `HT32L52231_QFN32/project` 执行默认构建，生成 `out/firmware.hex` 和 `out/firmware.elf`。

```powershell
& ([scriptblock]::Create((Get-Content out\build.ps1 -Raw)))
```

默认构建使用兼容按键与皮肤布局。HT32-IDE 中选择了定制宏的工程配置按其配置构建。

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
& ([scriptblock]::Create((Get-Content out\build.ps1 -Raw))) -Seasons
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui" --flash-mib 2
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui2.0"
python ui-skin/tools/build_seasons.py "../../UI更换区/国风四季ui2.0" --flash-mib 2
```

- 主控 HT32L52241 烧写 `out/firmware-seasons.hex`。`-Seasons` 同时启用三键操作。
- 本分支的 HT32-IDE 工程在 Debug 和 Release 都启用 `CUSTOM_SEASONS=1` 与 `CUSTOM_KEYS=1`，并编译 `custom_seasons.c`。IDE 下载后可用串口的 `sprite decoder=A4/IDX8 source=SEAS` 和 `nstates=4` 确认定制固件已运行。
- 外置 SPI NOR 按实际容量选用 `ui-skin/out/flash_seasons_8m.bin`（64 Mbit）或 `ui-skin/out/flash_seasons_2m.bin`（16 Mbit）。两份镜像和同一份新版固件配套，均从偏移 `0x000000` 烧录。
- 国风四季 UI 2.0 识别 `时间.png` 和 `时间（抠图）.png`，使用加大的温湿度文字和新的显示框，生成 `flash_seasons_v2_8m.bin` 与 `flash_seasons_v2_2m.bin`。从四季 UI 1.0 升级时沿用现有四季固件，只更换外置 Flash 镜像。
- 2 MiB 镜像将动画帧无损转换为 RGB565 调色板索引并复用重复帧，保留四季底图、帧数和透明边缘。
- 脚本默认从 `ui-skin/assets/fonts` 读取霞鹜文楷与思源宋体，可用 `--text-font`、`--numeral-font` 指定字体文件。
- 「计晷」按倒计时百分比换季。「流晷」每 30 分钟换季，120 分钟停表。换季气泡和「流晷」字模随外置镜像交付，升级时成对烧录固件和镜像。

## 新增一个版本的定制动画（流程）

### 羊狼 UI 3.0

在独立仓库 `code_chase/project` 内执行以下命令。SDK 位于相邻的 `code_chase/library` 和 `code_chase/utilities`。打包需要 Pillow、NumPy 及 `ui-skin/assets/fonts` 中的霞鹜文楷 Medium 和思源黑体 Bold。

```powershell
& ([scriptblock]::Create((Get-Content out\build.ps1 -Raw))) -Chase
python ui-skin/tools/build_chase.py "../../UI更换区/羊狼ui3.0"
python ui-skin/tools/build_chase.py "../../UI更换区/羊狼ui3.0" --flash-mib 2
```

- 主控 HT32L52241 使用 `out/firmware-chase.hex`。HT32-IDE 从 `HT32-IDE/HT32` 导入工程 `code_chase_firmware`，Debug 和 Release 均启用 `CUSTOM_KEYS` 和 `CUSTOM_CHASE`。
- 外置 SPI NOR 从 `0x000000` 烧录 `ui-skin/out/flash_chase_v3_8m.bin` 或 `ui-skin/out/flash_chase_v3_2m.bin`。8 MiB 镜像提供更密的移动位置，2 MiB 镜像减少中间帧。启动日志 `CHAS flash` 表示动画资源已加载。
- 闹钟浏览时 Down 切换当前槽的开关。开启用彩色时间数字和冒号，关闭用灰色。固件在绘制时对数字精灵转灰，现有羊狼镜像可直接搭配更新后的 MCU 固件。
- 闹钟开启时，`1-5`、`1-6`、`1-7` 中只亮已选的一组，关闭时三组均灰。编辑循环时，当前选项持续在彩色与灰色间闪烁，闹钟处于关闭状态也可调整。
- 倒计时页长按 S 进入设置，左侧分钟数字闪烁。Up/Down 每次调整 1 分钟，范围为 0～120 分钟，在 `00:00` 按 Down 跳到 `120:00`。短按 S 一次退出设置，留在计时页。
- 语音唤醒时，主页人物播完整段睁眼动作，再循环播放睁眼帧。休眠时连续播放闭眼动作。3.0 镜像直接保存主页原始帧。
- 羊和狼同时起跑。羊匀速跑，狼巡航略快，最后 15% 加速追近。跑道按狼从起跑点实际通过的距离逐段变灰，到点时两者并排到达标志牌。暂停冻结画面，清零回到初始画面，正计时沿用普通计数。
- 闹钟浏览和未运行的计时浏览空闲 10 秒回到主页。运行或响铃期间保留计时画面。语音设时成功时退出手动设置，手动设置期间未改动的字段继续跟随 RTC。
- 两只角色各从进行中参考图提取一张右向透明图，左向通过水平镜像生成。角色轮廓和追赶节奏由打包器写入外置 Flash，调整后直接复打镜像即可。

### 运动 UI（帆船）

在独立仓库 `code_sport/project` 内执行以下命令。SDK 位于相邻的 `code_sport/library` 和 `code_sport/utilities`。打包需要 Pillow、NumPy 及 `ui-skin/assets/fonts` 中的霞鹜文楷 Medium 和思源黑体 Bold。

```powershell
& ([scriptblock]::Create((Get-Content out\build.ps1 -Raw))) -Sport
python ui-skin/tools/build_sport.py "../../UI更换区/运动ui"
python ui-skin/tools/build_sport.py "../../UI更换区/运动ui" --flash-mib 2
```

- 主控 HT32L52241 使用 `out/firmware-sport.hex`。HT32-IDE 从 `HT32-IDE/HT32` 导入工程 `code_sport_firmware`，Debug 和 Release 均启用 `CUSTOM_KEYS` 和 `CUSTOM_SPORT`。
- 外置 SPI NOR 从 `0x000000` 烧录 `ui-skin/out/flash_sport_8m.bin` 或 `ui-skin/out/flash_sport_2m.bin`。启动日志 `BOAT flash (起 x -> 止 x)` 表示小船资源已加载。
- 倒计时运行时小船按剩余时间从左岸划到右岸，暂停冻结、清零回到起点、到点靠岸；正计时沿用普通计数。
- 小船精灵与起止位置写在 `BOAT` 块（`0x600`，32 字节：`u16 sprite, first_x, last_x, y` + `u16 frame_ms[3][4]` 各屏各态帧间隔），调整航程只需改打包参数后复打镜像。

### 在 HT32-IDE 并行导入新分支

1. 把 `project`、`library`、`utilities` 保持为同级目录，外层路径使用 ASCII。保留内层工程配置和源码的相对路径，由 IDE 重新生成 Debug/Release 的 makefile 和编译产物。
2. 如果新旧分支要同时留在同一个 IDE 工作区，为新副本的 `project/HT32-IDE/HT32/.project` 配置唯一工程名，例如 `code_chase_firmware`。同步更新同目录下 `.cproject` 的 Debug/Release 构建路径，以及 `.launch` 中的工程名、产物引用和资源映射。
3. 在 HT32-IDE 选择「文件 → 导入 → 现有项目到工作空间中」，根目录填新副本的 `project/HT32-IDE/HT32`。选中内层工程，保持「将项目复制到工作空间中」未勾选。
4. 在项目资源管理器右键内层固件工程，点「构建项目」。也可以先点「设为当前工程」，确认该行有 `[Active]` 再点锤子。控制台标题应为 `CDT Build Console [新工程名]`，并有本次构建时间和结果。
5. 已导入但界面只显示外层时，在项目资源管理器右上角菜单选「项目展示方式 → 平面」，让内层工程单独显示。选择内层再构建即可，无需重复导入。

### 通用流程

1. `git checkout anim-custom && git pull`
2. 在该版本自己的文件里实现（建议 `app/custom_anim_<版本名>.c`），只通过
   `custom_anim.h` 暴露的钩子被调用；`CUSTOM_ANIM_VERSION` 选到该版本才编译进去。
3. 验证三件事：
   - 该版本：动画按设计跑（给截图/帧序列）
   - `CUSTOM_ANIM_VERSION 0`：与 `test1` 的固件**逐像素一致**（拿同一镜像各跑一遍对比）
   - 其它皮肤（08 内置版 / 旧国风）：不受影响
4. 提交并推送 `anim-custom`；出货时在提交说明里标好版本与镜像。
