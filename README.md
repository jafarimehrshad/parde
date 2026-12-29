<div align="center">

<img src="docs/logo.svg" width="160" alt="Parde logo: teal curtains opening on an orange sun at night">

# Parde

**Video wallpapers for Windows that your GPU barely notices.**

[![Release](https://img.shields.io/github/v/release/jafarimehrshad/parde?color=18a08c)](https://github.com/jafarimehrshad/parde/releases/latest)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-ffb85c)](LICENSE)
![Windows, 64-bit](https://img.shields.io/badge/Windows-64--bit-141b34)
![C++20](https://img.shields.io/badge/C%2B%2B-20-141b34)

### [⬇️ Download parde.exe](https://github.com/jafarimehrshad/parde/releases/latest/download/parde.exe)

One 470 KB file. Nothing to install.

[Get started](#-get-started) · [Parde or Lively?](#%EF%B8%8F-parde-or-lively) · [How it works](#-why-it-is-so-light) · [Build it](#%EF%B8%8F-build-it)

</div>

---

*Parde* (پرده) is Persian for "curtain". It plays a video behind your desktop icons and leaves the rest of the PC for you:

| 🎮 Busiest GPU engine | 🧠 CPU | 💾 Memory | 😴 When paused |
|:---:|:---:|:---:|:---:|
| **4.5%** | **0.06%** | **about 90 MB** | **no GPU use** |

<div align="center"><sub>Measured on a laptop's Intel UHD Graphics with a 4K, 60 fps video, shown at 1080p and 20 fps. <a href="#how-this-was-measured">Details</a></sub></div>

## ✨ Features

- 🪶 **Tiny.** No browser, no .NET and no bundled video player.
- 🎬 **Any video Windows can open.** Give it a 4K file and it makes a light copy. Yours is never changed.
- ⏸️ **Knows when to stop.** It pauses when windows cover the desktop, the PC is locked or asleep, the screen is off, or battery saver is on.
- 🖼️ **Fits any screen.** Fill, fit, stretch or crop, at no extra cost while it plays.
- 🖥️ **A video for each screen.** Every monitor can have its own, and gets it back after it was unplugged.
- 🎚️ **Your choice of smoothness.** 20, 24, 30 or 60 frames per second.
- 💻 **Kind to laptops.** It only uses the GPU a screen is wired to, so one without a screen can rest.
- 🔒 **Private.** It never goes online.

## 🚀 Get started

1. **[Download `parde.exe`](https://github.com/jafarimehrshad/parde/releases/latest/download/parde.exe)** and put it in a folder where it can stay.
2. **Run it and choose a video.** Parde takes a few seconds to make a copy that fits your screen, once for each video.
3. **Enjoy your desktop.** 🌌 Everything else is in the menu of the curtain icon, near the clock.

> [!NOTE]
> The program isn't signed, so Windows may show a warning the first time. To run it anyway, choose **More info**, then **Run anyway**.

### The menu

| | Choose | To |
|:---:|---|---|
| 🎬 | **Choose a video…** | play another one |
| ⏯️ | **Pause** / **Resume** | stop and start the video yourself |
| 🎚️ | **Smoothness** | set the frames per second. More frames cost more. |
| 🖼️ | **Layout** | choose how the video sits on the screen, as shown below |
| 🪟 | **Pause when windows cover the desktop** | save power behind maximised windows. It is on at first. |
| 🔧 | **Decode on the CPU** | get around a GPU that has trouble with video. It uses more power. |
| 🌅 | **Start with Windows** | have it ready when you sign in |

### Several screens

With more than one screen, the menu starts with a list of them, such as *Screen 1: DELL U2720Q (main)* and *Screen 2: Built-in*. Each has its own **Choose a video…**, **Smoothness** and **Layout**, and **Remove the video** to leave it empty.

- **At first, only the main screen plays,** whichever one that is. Once you choose a video for another screen, each screen keeps its own.
- **Windows that cover one screen** pause that one. The others play on.
- **Each screen that plays** adds to the cost. It adds more when the screens are wired to different GPUs: Windows then puts the picture together on the main screen's GPU and carries it over, so both have work to do.

### Layouts

They matter when a video and your screen differ in shape or size. Each screen can have its own.

| Layout | Covers the screen | Keeps its shape | What you see |
|---|:---:|:---:|---|
| **Fill** (at first) | ✅ | ✅ | the edges that don't fit are cut off |
| **Fit** | with black bars | ✅ | the whole video |
| **Stretch** | ✅ | ❌ | the whole video, squeezed or widened |
| **Crop** | if the video is large enough | ✅ | the middle of the video at its original size |

<details>
<summary>⌨️ <b>From the command line</b></summary>

```
parde.exe "C:\path\video.mp4"                change the video
parde.exe --screen 2 "C:\path\video.mp4"     change it on the second screen in the menu
parde.exe --quit                             stop Parde
```

</details>

## ⚖️ Parde or Lively?

[Lively Wallpaper](https://github.com/rocksdanister/lively) is a great app that does far more. Parde does one thing and spends as little as it can on it.

| | 🪟 Parde | Lively |
|---|:---:|:---:|
| Video wallpapers | ✅ | ✅ |
| Web pages and interactive wallpapers | ❌ | ✅ |
| Sound | ❌ | ✅ |
| Several screens | ✅ | ✅ |
| Plays the original at full quality | ❌ a lighter copy | ✅ |
| **Busiest GPU engine** | **4.5%** | 91% |
| **CPU** | **0.06%** | 0.8% |
| **Memory** | **about 90 MB** | about 570 MB |
| **Size on disk** | **0.5 MB**, plus the copies | about 700 MB |

**Why such a gap?** Lively was playing the 4K original at 60 fps, and Parde its own 1080p copy at 20 fps. So Lively's picture is smoother and a little sharper. When Lively played Parde's copy, it needed 8.6%.

<details id="how-this-was-measured">
<summary>🔬 <b>How this was measured</b></summary>

<br>

| Intel GPU engine | Parde | Lively | Lively playing Parde's copy |
|---|:---:|:---:|:---:|
| 3D | 4.5% | 91% | 8.6% |
| Video decoding | 4.4% | 22% | 3.0% |
| Video processing | 3.9% | 0% | 0% |

- Both apps were given the same 4K, 60 fps H.264 video, with the desktop in view.
- The figures are averages of two 30-second runs each. For the GPU, they count the app and Windows' desktop compositor together. CPU is a share of the whole processor.
- The laptop has an i7-12650H with Intel UHD Graphics and a 1080p, 144 Hz screen, running Windows 11.
- Lively was version 2.1.0.8, using its mpv player with hardware decoding.

A smaller video or another GPU will give different numbers. To see what Parde costs on your PC, show the desktop and run `tools\measure.ps1`.

</details>

## 🪶 Why it is so light

```mermaid
flowchart LR
    A["🎬 Your video"] -->|"once"| B["🪶 Small copy<br>your screen's size"]
    B --> C["⚡ GPU video engine<br>decodes each frame"]
    C -->|"same memory,<br>no copying"| D["🖥️ Windows shows it<br>behind your icons"]
```

- **A copy made for your screen.** A 4K video at 60 fps has 12 times more pixels per second than a 1080p screen shows at 20 fps. Parde does that reduction once, not for ever.
- **Nothing is drawn.** The GPU's video engine decodes each frame, and Windows' desktop compositor is handed that same memory. There is no shader. Only a screen on another GPU than the main one needs a copy of each frame, because Windows insists on it.
- **No disk reads.** Copies up to 200 MB play from memory.

The rest of the cost is Windows redrawing the desktop for each frame. Parde can't avoid that part, and fewer frames per second is what lowers it.

## 🛠️ Build it

You need CMake, Ninja and a recent MinGW-w64 GCC, such as [WinLibs](https://winlibs.com).

```
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++
cmake --build build
```

The result is `build\parde.exe`, which needs no other files.

<details>
<summary>🗺️ <b>Where things are in the code</b></summary>

<br>

| In `src` | What it does |
|---|---|
| `app` | the tray icon, and what plays when |
| `importer` | makes the copy |
| `clip`, `decoder`, `presenter`, `player` | read, decode, show and time the frames |
| `screens` | which screens there are |
| `desktop` | the windows behind the icons |
| `visibility` | whether a screen's desktop can be seen |
| `graphics`, `settings`, `dialogs`, `common` | shared parts |

</details>

## 💡 Good to know

- **A video is refused?** Convert it to MP4 with H.264.
- **Tested on** one Windows 11 PC so far. If you try it on another, [tell how it went](https://github.com/jafarimehrshad/parde/issues).
- **To remove it,** turn off *Start with Windows*, quit Parde, then delete the program and the folder `%LOCALAPPDATA%\Parde`, which holds the settings, copies and a short log.
- **After a big Windows update,** the wallpaper might need a fix: Windows has no official way to put a window behind the desktop icons. All of that code is in `src/desktop.cpp`.

## 📄 Licence

[MIT](LICENSE). Use it, change it and share it.
