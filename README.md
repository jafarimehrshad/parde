# Parde

Plays a video as your Windows desktop wallpaper, using as little of the PC as possible.

It is one small program (about 400 KB) with no browser, no .NET and no bundled video player. It only plays videos, on the primary screen, without sound.

## Use it

1. [Download `parde.exe`](https://github.com/jafarimehrshad/parde/releases/latest/download/parde.exe), put it in a folder where it can stay, and run it. The first time, it asks for a video. The program isn't signed, so if Windows shows a warning, choose **More info**, then **Run anyway**.
2. It makes a small copy that fits your screen, which takes a few seconds and happens once for each video. Your own file is never changed.
3. From then on, use the curtain icon in the notification area:

- **Choose a video…** plays another one.
- **Pause** stands still until you choose Resume.
- **Smoothness** sets 20, 24, 30 or 60 frames per second. The cost grows with the number.
- **Pause when windows cover the desktop** is on at first. Turn it off to keep the video playing behind maximised windows, which costs about as much as playing it in view.
- **Decode on the CPU** is for PCs whose GPU has trouble with video. It uses more power.
- **Start with Windows** starts Parde when you sign in.

You can also run `parde.exe "C:\path\video.mp4"` to change the video, and `parde.exe --quit` to stop it.

It stops by itself, using no CPU or GPU, while windows cover the desktop (unless you turn that off), the PC is locked or asleep, the screen is off, or battery saver is on.

## Why it is light

- **A copy made for your screen.** A 4K video at 60 fps has 10 times more pixels per second than a 1080p screen shows at 24 fps. Parde does that reduction once, not for ever.
- **Nothing is drawn.** The GPU's video engine decodes each frame, and Windows' desktop compositor is handed that same memory. There is no copy and no shader.
- **The right GPU.** It opens only the GPU that the screen is wired to, so a laptop's second one isn't used.
- **No disk reads.** Clips up to 200 MB play from memory.

The rest of the cost is Windows redrawing the desktop for each frame. Parde can't avoid that part, and fewer frames per second is what lowers it.

## Build it

You need CMake, Ninja and a recent MinGW-w64 GCC, such as [WinLibs](https://winlibs.com).

```
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=g++
cmake --build build
```

The result is `build\parde.exe`, which needs no other files. To see what it costs on your PC, show the desktop and run `tools\measure.ps1`.

## Good to know

- Parde plays the videos Windows can open. If one is refused, convert it to MP4 with H.264.
- Settings, copies and a short log are in `%LOCALAPPDATA%\Parde`. To remove Parde, turn off *Start with Windows*, quit it, and delete that folder and the program.
- Windows has no official way to put a window behind the desktop icons. All of that is in `src/desktop.cpp`, in case a Windows update changes it.

## Where things are

- `app` – the tray icon, and what plays when
- `importer` – makes the copy
- `clip`, `decoder`, `presenter`, `player` – read, decode, show and time the frames
- `desktop` – the window behind the icons
- `visibility` – whether the desktop can be seen
- `graphics`, `settings`, `dialogs`, `common` – shared parts

## Licence

[MIT](LICENSE)
