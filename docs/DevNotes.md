# 开发笔记（DSpico 启动器，enhanced 分支）

这份笔记记的是 2026 年 12 月这轮改造里做了什么、查到了什么、踩了哪些坑。给以后接手的人（包括以后的自己）看，省得同一个坑再掉一次。用户看的功能说明在 [Enhanced.md](Enhanced.md)、[Usage.md](Usage.md) 和 [CHANGELOG.md](../CHANGELOG.md)，这里只讲开发和调试。

## 1. 仓库和相关项目

- 本仓库：`kylecug/pico-launcher-enhanced`，唯一分支 `enhanced`，上游是 `rasalopa/pico-launcher-enhanced`，再往上是 `LNH-team/pico-launcher`。上游改动的同步办法见 [Upstream.md](Upstream.md)。
- 同一套 DSpico 的其他 fork：`dspico-firmware`、`dspico-bootloader`、`pico-loader`、`dspico-hardware`（都在 kylecug 名下）。打算以后建一个总仓库，用子模块把这几个串起来，CI 一次出 uf2 和 SD 卡压缩包，密钥放私有 secret。还没建。
- `kylecug/longge-ds-launcher` 是从本仓库分出去的另一个项目（引导 Longge SC 固件），各改各的，别混提交。

## 2. 编译

- 用 CI 同一个镜像：`skylyrac/blocksds:slim-v1.16.0`，在仓库根目录跑 `make`，出来的是 `LAUNCHER.nds`。脚本在 `tools/dev/build.sh`。
- **坑：** 把 make 输出接给 grep 以后，退出码就看不到了。编译挂了也会留下旧的 `LAUNCHER.nds`，所以要看输出里有没有 `error`，不能只看文件在不在。
- `Makefile.arm9` 会递归找 `.cpp`，新文件放进 `arm9/source` 就自动参与编译。图片放 `arm9/gfx`，配同名 `.grit`（照抄 `sortNameAscendingIcon.grit`：`-gt -gB4 -p!`）。

## 3. 上机和 SD 卡

- 启动器放在 SD 根目录，名字是 `_picoboot.nds`。换之前先把自己原来那个改名备份。
- 发给用户时：只有一个文件就直接给文件；同一张卡上超过一个文件，就打一个压缩包，按 SD 根目录的结构摆好，直接解压到根目录。
- **SD 卡必须是 MBR 分区表 + FAT32。** DSpico 固件的 FatFs 编译时 `FF_LBA64 = 0`，也不支持 exFAT。用 GPT 的话固件挂不上卡，重启进 BOOTSEL，DS 这边就卡在健康安全警告画面，半透明的时候不动了，拔掉 microSD 也一样。这不是烧录卡坏了，换成 MBR 就好。
- Pico Loader：SD 包里用的是官方 `LNH-team/pico-loader`（b9f923e，API v3，DSPICO）编出来的，不是 Pico Loader Enhanced，所以没有游戏内退出。编法：
  - 用 blocksds 镜像编 ARM7/ARM9；
  - 转换工具 `tools/PicoLoaderConverter` 默认要 .NET 9，这里只有 dotnet-sdk-8.0，把 csproj 里的 `TargetFramework` 改成 `net8.0` 就能跑（只在本地改，没提交到 fork）；
  - 生成 `picoLoader7.bin`、`picoLoader9.bin`、`aplist.bin`、`patchlist.bin`、`savelist.bin`，放进 `/_pico/`。

## 4. 画面是怎么画的

- 主循环在 `App::MainLoop`，每帧依次 Update、Draw、等 VBlank。Draw 每帧重建 OAM（`OamManager`）和 3D 几何（`Gx`）。动画用 `Animator`，贴图靠 `VBlankTextureLoader` 在 VBlank 里传。
- 主屏（下屏）的分工：
  - BG0：3D（优先级 3）；
  - BG1：弹出面板（map 0x4000，32x64）；
  - BG2：面板下面那层变暗的遮罩（map 0x5000）；
  - BG3：2D 画法的背景（见第 6 节）；
  - 精灵：浏览器里的优先级 3，面板里的优先级 1；
  - `BROWSER_DISPCNT` 是 0x211F1B（mode 3，BG0~3 和 OBJ 全开）。
- `BLDCNT = 0x3944`：BG2 是第一目标做半透明，第二目标有 BG0、BG3、OBJ 和背景色。3D 清屏色是 0，没画东西的地方透明。
- 主屏 BG 显存是 F+G 共 32 KB，在 0x06000000。0x5800~0x7FFF 原来没用，2D 背景就放在这里。
- 主屏 BG 调色板 [0] 是背景色，设成主题的 `inverseOnSurface`；第 15 组原来没用，现在给 BG3。
- OAM 从后往前分配，先画的排在后面，所以选中条先画，压在条目下面。
- 精灵调色板按行分配：`AdvancedPaletteManager::AllocRow(palette, y0, y1)`，传 `DirectPalette` 或 `GradientPalette`，同样的行按哈希合并。
- HBlank DMA 只在可见行触发，所以第 0 行的颜色得在 VBlank 里自己写（`Background2D::VBlankIrq`）。

## 5. 刷新率（60/62/66/70/75 Hz）

- 原理跟 NitroSwan 一样：到了第 202 行附近，把 `VCOUNT` 往后改，跳过一部分空白行，一帧变短，刷新就快了。TwlSDK 的文档说只允许 202~211，而且不让往前跳，所以这是实验功能，默认关；开机时按住 SELECT 就回到 60 Hz。
- 设置项：`refreshLevel` 0~4，对应 60/62/66/70/75 Hz。旧的 `refresh75Hz: true` 读进来算 4。动画和按键连发都按 60 Hz 的时间算（`FrameRate::PerFrame`），所以速度不变，只是更顺。
- **DS Lite 实测（2026-12-15）：** 60 和 62 Hz 对得齐；66、70、75 Hz 下选中条每走一行就多跑大概 0.2 行，最后跑出屏幕，所有布局的选中框都错位。
  - 原因：3D 引擎大约在第 215 行开始画下一帧。66 Hz 起的档位会在第 216 行再跳一次，这时候 3D 已经开画，3D 画面就跟精灵、BG 错开一帧。
  - 只在 215 行之前跳的话，上限大概 62~65 Hz，而且会挤掉 VBlank 里传贴图的时间（贴图加载到第 213 行才结束），图标和封面会加载变慢。
- 现在的做法：
  - 这一帧只要调用过 `Gx::Begin`（`Gx::TakeBeginCount()`），就按 62 Hz 走（`kLevelLimit3D = 1`）；
  - 纯 2D 的帧才放开到设定的档位，并且在高档时关掉 BG0，免得残留的 3D 画面错位露出来；
  - App 和设置页在换帧前都要调 `FrameRate::SetFrameUses3D(...)`，见 `App::Draw` 和 `SettingsProcess`。

## 6. 2D 画法（显示设置里的 Draw 3D/2D）

用户想上 75 Hz 又怕 2D 不如 3D 顺，所以做成开关，自己上机比。设置项是 `romBrowserList2D`，运行时在 `Render2D::sEnabled`（`gui/Render2D.h`）。内置主题建视图的时候读它；自定义主题一律还是 3D。

- **背景：**
  - Modern 主题：`ModernMainBackground` 把花纹贴在 BG3 上（图块在 0x06006000，map 在 0x06007000，调色板第 15 组）。
  - 渐变靠 HDMA 每行换 16 色（`gui/Background2D`）：DMA0 在 HBlank 重复触发，每行 8 个字。颜色表有两份轮流用，换表时机等过一次 VBlank，免得 DMA 读到写了一半的表。
  - 第 i 个颜色 = 这一行的渐变底色，往花纹色混 `(i-1)*patternAlpha/(14*31)`，跟 3D 那张半透明花纹叠出来的效果一样。
  - 花纹卷动用 BG3 的滚动寄存器。
  - 进 2D 时把 DISPCNT 改成 mode 0 打开 BG3；BG1 关着（面板没出来）或者表还没准备好时不动。
  - Material 主题：纯色背景，直接用背景色，BG3 关掉。
- **文字：** `DenseListItemView` 在 2D 时用 `Label2DView`（精灵文字）代替 `Label3DView`。`Label2DView` 改成只画字实际占到的格子，省精灵。字底下的颜色用 `Render2D::GroundAt(y)` 取，跟背景渐变对上。
- **选中条/选中框：** `romBrowser/views/SpriteHighlights`。
  - 跟 3D 的 `DenseListHighlight` 用同样的圆角、描边、光晕和颜色，在 CPU 上按 4x4 超采样光栅化成 16 色图块，切成 64 宽的几块精灵摆上去。
  - 渐隐和颜色过渡只换调色板，不重画图块；图块只在形状变了的时候在 VBlank 里整字拷进显存。
  - 列表：`DenseListSpriteHighlight`（6 种焦点样式都有）。图标墙：`IconGridSpriteHighlight`（64x64 一块）。
  - `ISelectionHighlight` 加了 `InitVram`、`VBlank` 两个空实现，`RecyclerView` 会调用。
- **颜色取整：** 2D 调色板一律用 `Render2D::ToPalette`，也就是 `Rgb<5,5,5>` 的四舍五入，跟 3D 顶点色一样。用 `ToGBGR565` 的查表会偏亮一级，2D 和 3D 放一起能看出底色差一点。
- **还是 3D 的地方：** 菜单面板、封面翻动、底部浮动提示、自定义主题。它们出现的帧会自动压回 62 Hz。
- 模拟器里 5 种布局 + Material，在 70 个文件的目录里长按、翻页都对得齐，2D 和 3D 截图几乎一样。高刷到底顺不顺只能上机看，desmume 不模拟改 VCOUNT。

## 7. 踩过的坑

- **开机红屏只显示 “Data abort”，没有地址：**
  - libstdc++ 的 `eh_alloc` 有个静态构造函数，在 `main` 之前就 `malloc`。那时 TLSF 堆还没建，`tlsf_malloc(NULL)` 访问空指针，真机上被 MPU 拦下来；desmume 不管 MPU，所以模拟器里照常开机。
  - 引入它的是文本阅读器里的 `std::vector`。
  - 修法（dc914b7）：用 `__attribute__((constructor(101)))` 在所有静态构造之前建堆，互斥锁等 `rtos_startMainThread` 之后才用（`heap_startLocking`）。
  - 教训：在 `main` 之前崩的话，异常处理还没装，自己的诊断版也显示不出来。看到只有 “Data abort” 几个字，先怀疑静态构造。
- **ARM7 的 DLDI 读不到 DTCM：** 主线程栈在 DTCM（0x02FF0000 附近）。放在栈上的 `File`/`FIL` 和读写缓冲区，ARM7 那边的卡驱动看不到，读出来是空的或者直接失败。要用静态变量或者堆。中文字库 `cjk.nft2` 就是因为这个改成静态 `File` 读的（9ba4343）。
- **内存紧：** DS 模式 4 MB，bss 加到大概 137 KB 时开机就卡住了。大缓冲区一律 `malloc`。
- **mini-printf 不支持 `%.*s`**，要自己截断字符串。
- **新加的浏览器状态**（比如 `RomBrowserState::GlobalSettings`）要加进 `RomBrowserBottomScreenViewModel::IsRomBrowserVisible`，不然按键全失灵，上屏卡片也会变空白。
- **App::VBlank 里原来有一句 `dma_ntrStopDirect(0)`**，会把 2D 背景的 HDMA 停掉，已经删了。以后别再往 VBlank 里加停 DMA0 的代码。
- **ISelectionHighlight 的实现**要记得转发 `InitVram`/`VBlank`，不然精灵图块永远传不进显存。

## 8. 模拟器测试

工具都在 `tools/dev/emu`，这个容器重建以后要重新装：desmume 0.9.11（Ubuntu 源）、Xvfb、xdotool、ffmpeg。

- `launcher.nds` 要先打上 R4 的 DLDI（blocksds 镜像里有 `dlditool` 和 `r4tf.dldi`），然后 `desmume-cli --slot1=R4 --slot1-fat-dir=sd` 运行。
- `drive.sh 脚本 输出目录`：脚本一行一个命令，`wait 秒`、`key 键`、`hold 键 秒`、`click x y`（下屏坐标）、`drag`、`shot 名字`、`rec 名字 秒`。
  - 键位：`x`=A，`z`=B，`a`=Y，`Return`=START，`Shift_R`=SELECT，方向键就是方向键。
  - 截图拼在 X 屏幕 (172,58)，256x384，上下屏各 192。
- `layout.sh 布局 主题 true/false 输出目录 [脚本]`：每次运行前写好 `settings.json`，用来按布局、主题和画法跑对比。`REFRESH=4` 可以改刷新档，`START_FILE` 改起始文件。
- `mkgames.sh` + `games.txt` + `icons/`：用随便一个小的 .nds 当底，批量做带中文横幅的假游戏。
- **desmume 的毛病：**
  - 往 SD 写的东西不会写回宿主机目录，所以存设置没法在模拟器里验证；
  - 中文文件名显示不出来，所以假游戏的文件名用英文，标题放在横幅里；
  - 不模拟改 VCOUNT 的效果、不模拟 MPU、不支持 GBA 模式、没有 DSi；
  - 时钟固定在 2000-01-01；
  - 屏幕中间缝里那个 “X” 是 X11 的鼠标指针，不是 bug。
- `tools/dev/mockup` 是第一轮设计稿的源码（`python3 -I mock.py 输出目录 图标目录`）。`tools/dev/art` 是内置图标和说明书示例图的生成脚本。

## 9. 用户定下的规矩

- 界面要现代、顺滑、不闪，不许有原始、难看的设计：选中条必须平滑移动，不能瞬移，也不能是一块纯色方块。
- Y 菜单只做一页，不分页；金手指只放在 Y 菜单里，不做组合键直达。
- SELECT 换布局，START 打开全局设置，Y 打开当前游戏菜单。
- 以后要出 DSi 版：同一个文件自动识别 DS/DSi，两边都能跑，再加 DSi 专属功能。

## 10. 还没做完 / 没验证

- 3D/2D 画法上机对比，以及 2D 下 66/70/75 Hz 真机上齐不齐。
- 竖向图标墙放大的图标下面有一条白线。
- `CreateGenericFileIcon("")` 有可能卡死（还没遇到过，代码里看出来的）。
- GBA 卡带启动、DSi 上的电量、亮度、133 MHz 只编译过，没上机。
- 没做 WPA2。
- 总仓库（子模块 + CI）还没建。
