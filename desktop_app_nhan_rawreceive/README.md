# OpenIPC Phone Bridge Windows receiver

The receiver listens on UDP `47002`, accepts H.264 RTP from the Android app,
decodes it with FFmpeg, and displays it in Qt Quick. It does not read or
modify VTX firmware, WFB-NG, `gs.key`, or PixelPilot.

Build prerequisites are already installed by the workspace setup:

- Qt 6.8 MinGW with Core, Gui, Qml, Quick, and Network.
- FFmpeg development files with `avcodec`, `avutil`, and `swscale`.
- CMake, Ninja, and a C++20 compiler.

Run from the workspace root:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-desktop.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\package-desktop.ps1
```

The self-contained output is `desktop_app_nhan/build/package`.
