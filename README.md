# OpenIPC Phone Bridge

This workspace contains two separate applications:

- `Android_app_phat`: Android 11+ APK. It captures the visible PixelPilot
  screen and sends low-latency H.264/RTP over the local Wi-Fi hotspot.
- `desktop_app_nhan`: Windows C++/Qt receiver. It listens on UDP `47002`,
  decodes H.264 with FFmpeg, and shows the stream.

The bridge is deliberately outside the OpenIPC VTX and PixelPilot code. It
does not flash firmware, change WFB-NG, or read/modify `gs.key`.

## Build

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-android-toolchain.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-desktop-toolchain.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-android.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\install-android.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-desktop.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\package-desktop.ps1
ctest --test-dir .\desktop_app_nhan\build --output-on-failure
```

The Android APK is emitted to `Android_app_phat/app/build/outputs/apk/debug/app-debug.apk`.
The packaged Windows receiver is emitted to `desktop_app_nhan/build/package`.
The local receiver audit writes per-case evidence to
`desktop_app_nhan/build/audit/receiver-matrix.jsonl`.

## Use

1. Connect the laptop and phone to the same 5 GHz hotspot.
2. Start the Windows receiver on UDP `47002`.
3. Enter the laptop's hotspot IPv4 address in the Android app.
4. Grant screen-capture permission, then start the stream.

This is a screen bridge: PixelPilot still owns the WFB-NG/RTL8812AU link.
