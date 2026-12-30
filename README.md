# RetroArch 1.22.2 for PS4

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](COPYING)
![Platform: PS4](https://img.shields.io/badge/platform-PS4-003791.svg)
![Toolchain: OpenOrbis](https://img.shields.io/badge/toolchain-OpenOrbis-5c5c5c.svg)
![RetroArch: 1.22.2](https://img.shields.io/badge/RetroArch-1.22.2-black.svg)

[English](#english) · [中文](#中文)

RetroArch 1.22.2 for a PS4 that runs homebrew, with 79 cores, as two separate
packages. A fork of [sealedace/retroarch-ps4](https://github.com/sealedace/retroarch-ps4),
which is based on the PS4 port of RetroArch 1.8.8 by
[osirizx](https://github.com/osirizx/retroarch).

> **Status: the 1.22.2 packages build and pass the package check, and the cores
> start in the shadPS4 emulator, but nothing has been tested on a real PS4 yet.**

This is GPLv3 software, like the code it builds on. See [`COPYING`](COPYING).

---

## English

### Packages

| Package | Title ID | Contents |
| --- | --- | --- |
| RetroArch 1.22.2 | `RAFX00003` | Menu, all icon and colour themes, core info, game databases, GLSL shaders, overlays |
| RetroArch Cores | `RAFX00004` | 79 cores, PPSSPP data files, and an installer that copies them to the hard disk |

A PS4 title cannot open another title's package. That is why the cores package
is an app that you start once: it copies the cores to the place where RetroArch
looks for them.

### Requirements

- A PS4 that can install and run homebrew packages (for example with GoldHEN).
- `libScePigletv2VSH.sprx` and `libSceShaccVSH.sprx` in
  `/data/self/system/common/lib/`. They are Sony files and not part of this
  project. RetroArch exits right away without them.
- About 1.8 GB for each package, plus another 1.8 GB for the copied cores. The
  cores package can be deleted after the copy.

### Installation

1. Download `RetroArch-PKG` and `RetroArch-Cores-PKG` from the
   [current build](https://github.com/Limpster/retroarch-ps4/actions/runs/52732362072) or a [newer one](https://github.com/Limpster/retroarch-ps4/actions/workflows/ps4.yml?query=branch%3Aretroarch-1.22.2-test). GitHub asks you to sign in
   and deletes build files after 90 days. Unpack the ZIP files.
2. Install both packages.
3. Start **RetroArch Cores** once and wait for the message that 79 cores are
   installed (it is shown in German: "fertig, 79 Cores installiert").
4. Start **RetroArch 1.22.2**. You can delete the cores package now.

### Files on the PS4

| Path | Contents |
| --- | --- |
| `/data/self/retroarch-1.22/cores/` | Cores |
| `/data/retroarch-1.22/` | Settings, playlists, thumbnails |
| `/data/retroarch/savefiles/`, `savestates/` | Saves and save states |
| `/data/retroarch/system/` | BIOS and system files |

Saves and system files are shared with an older 1.8.8 installation, whose own
cores and settings stay as they are. Games and BIOS files are not included.
Some cores need a file in `system/`, for example Hatari (`tos.img`).

### Cores

| System | Cores |
| --- | --- |
| Game Boy, Color, Advance | mGBA, Gambatte, SameBoy, Gearboy, VBA-M, VBA Next, Beetle GBA |
| NES | FCEUmm, Nestopia, QuickNES, Mesen, MesenCE |
| SNES | Snes9x, Snes9x 2002, 2005 and 2010, Mesen-S, MesenCE, Beetle bsnes |
| Nintendo 64, DS | Mupen64Plus-Next, Mupen64Plus, ParaLLEl N64, DeSmuME, DeSmuME 2015 |
| Virtual Boy | Beetle VB |
| Mega Drive, Master System, 32X | Genesis Plus GX, PicoDrive |
| Saturn, Dreamcast | Beetle Saturn, Yabause, Flycast |
| PlayStation, PSP | Beetle PSX, PCSX ReARMed, PPSSPP |
| Arcade | FinalBurn Neo, FB Alpha 2012 (also CPS-1, CPS-2, CPS-3, Neo Geo), MAME (current, arcade games only) and MAME 2000, 2003, 2003-Plus, 2010, 2015 |
| Atari | Stella 7.0c, Stella 2014, ProSystem, Handy, Beetle Lynx, Virtual Jaguar, Atari800, Hatari |
| PC Engine, PC-FX | Beetle PCE Fast, Beetle SuperGrafx, Beetle PC-FX |
| Neo Geo Pocket, WonderSwan | Beetle NeoPop, Beetle Cygne |
| Commodore | VICE (x64, x64sc, x128, xcbm2, xpet, xplus4, xscpu64, xvic) |
| MSX, 3DO, Vectrex, VMU | blueMSX, fMSX, Opera, vecx, VeMUlator |
| DOS, adventures, Java ME | DOSBox, DOSBox-SVN, ScummVM, SquirrelJME |
| Games | 2048, Mr.Boom, PrBoom, TyrQuake, vitaQuake 2 |

### Keyboard and controllers

A USB keyboard and controllers can be used at the same time; controllers can be
switched on later. The keys are RetroArch's defaults:

| Key | Function |
| --- | --- |
| Arrow keys, Z, X, A, S | D-pad, B, A, Y, X (RetroPad) |
| Q, W | L, R |
| Enter, right Shift | Start, Select |
| F1 | Menu |
| F2, F4 | Save state, load state |
| Scroll Lock | Game Focus: all keys go to the core |
| Esc | Quit (press twice) |

Key names follow the US layout, so on a German keyboard "Z" is the key labelled
Y. Turn on Game Focus to type in computer cores such as DOSBox or VICE. Text in
the menu follows the German layout when the menu language is German, otherwise
the US layout.

### Themes

- XMB icon themes: Monochrome, FlatUI, FlatUX, RetroSystem, Pixel, Systematic,
  Dot-Art, Automatic, Daite, Custom.
- Ozone colour themes: all of RetroArch 1.22.2, among them Light, Dark, Nord,
  Gruvbox Dark, Dracula, Solarized and Purple Rain.

### What differs from upstream RetroArch

- **Audio driver** (`audio/drivers/ps4_audio.c`), from sealedace. The older port
  ran near buffer underrun, so games crackled and lagged. This driver uses a
  ring buffer sized from `audio_latency`, a worker thread and dynamic rate
  control. It is linked into every core.
- **CJK font fallback** (`gfx/drivers_font_renderer/stb_unicode.c`), from
  sealedace. Chinese and other CJK names are drawn with the system font.
- **OpenOrbis port of 1.22.2**: process entry, memory, video, controllers and
  file paths.
- **USB keyboard** (`input/drivers/ps4_input.c`), from sealedace, ported to
  1.22.2 and extended. It works next to the controllers, see below.

### Branches

| Branch | Contents |
| --- | --- |
| [`retroarch-1.22.2-test`](https://github.com/Limpster/retroarch-ps4/tree/retroarch-1.22.2-test) | RetroArch 1.22.2, two packages. Current work. |
| [`audiofix-build`](https://github.com/Limpster/retroarch-ps4/tree/audiofix-build) | RetroArch 1.8.8 with all cores in one package, as a fallback. Also not tested on a PS4 yet. |
| `main` | The 1.8.8 source as taken over from sealedace, and this README |

### Building

A push to `retroarch-1.22.2-test` builds everything with GitHub Actions. To build on
Ubuntu 24.04, install clang, lld and LLVM 18, nasm, Go and the .NET 8 SDK, make
the LLVM tools available without version suffix, then:

```sh
git clone -b retroarch-1.22.2-test https://github.com/Limpster/retroarch-ps4
cd retroarch-ps4
ps4-build/toolchain.sh          # OpenOrbis toolchain and package tool
ps4-build/build-app.sh          # RetroArch menu and core installer
ps4-build/build-core.sh mgba    # one core, names are in ps4-build/cores.txt
ps4-build/package.sh app        # RetroArch package
ps4-build/package.sh cores      # package with the cores built so far
```

The results are in `../ps4-work/release/`. Each `*_libretro_ps4.self` is a whole
RetroArch with one core inside, so a new RetroArch version needs all cores
rebuilt.

### Credits

[libretro/RetroArch](https://github.com/libretro/RetroArch) and the authors of
the cores · the PS4 port by [osirizx](https://github.com/osirizx) · audio
driver, keyboard and CJK fonts by [sealedace](https://github.com/sealedace) ·
the [OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) toolchain.
The README of the original port is kept as
[`README.upstream.md`](README.upstream.md).

---

## 中文

面向可运行自制软件的 PS4 的 RetroArch 1.22.2，包含 79 个核心，分为两个安装包。
本项目是 [sealedace/retroarch-ps4](https://github.com/sealedace/retroarch-ps4) 的分支。

> **状态：1.22.2 安装包已编译成功并通过包校验，核心可在 shadPS4 模拟器中启动，但尚未在真实 PS4 上测试。**

### 安装包

- **RetroArch 1.22.2**（`RAFX00003`）：菜单、全部图标与配色主题、核心信息、游戏数据库、
  GLSL 着色器、覆盖层。
- **RetroArch Cores**（`RAFX00004`）：79 个核心，以及把核心复制到硬盘的安装程序。
  PS4 应用无法读取其他应用的安装包，因此需要启动一次来完成复制。

### 安装

1. 将 `libScePigletv2VSH.sprx` 和 `libSceShaccVSH.sprx` 放入
   `/data/self/system/common/lib/`。这两个是索尼的文件，本项目不提供；缺少时 RetroArch
   会立即退出。
2. 从[当前构建](https://github.com/Limpster/retroarch-ps4/actions/runs/52732362072)或[更新的构建](https://github.com/Limpster/retroarch-ps4/actions/workflows/ps4.yml?query=branch%3Aretroarch-1.22.2-test)下载 `RetroArch-PKG` 和
   `RetroArch-Cores-PKG`（需登录 GitHub，文件保留 90 天），解压后安装两个包。
3. 启动一次 **RetroArch Cores**，等待提示 79 个核心安装完成（提示为德语）。
4. 启动 **RetroArch 1.22.2**。此时可以删除核心安装包。

支持 USB 键盘与手柄同时使用。

每个安装包约 1.8 GB，复制核心另需约 1.8 GB。存档和 BIOS 位于 `/data/retroarch/`，与旧的
1.8.8 版本共用；设置位于 `/data/retroarch-1.22/`。不包含游戏和 BIOS。

核心列表、分支说明和编译方法见上方[英文部分](#english)。

### 致谢

[libretro/RetroArch](https://github.com/libretro/RetroArch) · PS4 移植作者
[osirizx](https://github.com/osirizx) · 音频驱动、键盘与中日韩字体作者
[sealedace](https://github.com/sealedace) ·
[OpenOrbis](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain) 工具链。
