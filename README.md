# OpenIPC Phone Bridge

OpenIPC Phone Bridge chuyển hình ảnh màn hình Android đang chạy PixelPilot/WFB-NG sang laptop Windows qua Wi-Fi nội bộ. Ứng dụng không flash firmware, không thay đổi WFB-NG và không đọc hoặc sửa `gs.key`.

## Thành phần

- **Android:** APK ghi màn hình điện thoại và truyền H.264/RTP qua mạng nội bộ.
- **Windows:** EXE nhận luồng UDP cổng `47002`, giải mã bằng FFmpeg và hiển thị bằng Qt.
- **Windows installer:** một file AIO tự cài EXE, Qt DLL, MinGW runtime, FFmpeg DLL và QML/plugin.

## Cài Android

### Bước 1: Tải APK

Tải file `OPB-v1.0.7.apk` về điện thoại Android.

### Bước 2: Cho phép cài APK

Khi Android hỏi quyền, bật **Cho phép cài ứng dụng không rõ nguồn** cho trình duyệt hoặc trình quản lý tệp đang mở APK.

### Bước 3: Cài và mở ứng dụng

Mở APK, chọn **Cài đặt**, sau đó mở ứng dụng **OpenIPC Phone Bridge**.

### Bước 4: Kết nối cùng mạng

Kết nối điện thoại và laptop vào cùng một Wi-Fi hoặc hotspot nội bộ, ưu tiên băng tần 5 GHz.

### Bước 5: Nhập địa chỉ laptop

Trong ứng dụng Android, nhập địa chỉ IPv4 của laptop và giữ cổng UDP là `47002`.

### Bước 6: Cấp quyền ghi màn hình

Bấm bắt đầu truyền, chấp nhận hộp thoại **Start now** hoặc quyền ghi/chia sẻ màn hình của Android.

### Bước 7: Mở PixelPilot/WFB-NG

Mở PixelPilot và để WFB-NG hoạt động như bình thường. Hình ảnh trên điện thoại sẽ được chuyển tới receiver trên laptop.

## Cài Windows PC

Tải duy nhất file `OPB-v1.0.1-Setup.exe`.

### Bước 1: Chạy installer AIO

Nhấp phải `OPB-v1.0.1-Setup.exe` và chọn **Open/Run**. Không cần tải BAT, ZIP runtime hoặc DLL riêng.

### Bước 2: Tự cài app và dependencies

Installer sẽ tự giải nén và cài EXE cùng toàn bộ Qt, FFmpeg, MinGW, QML và plugin vào:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge
```

Không cần quyền Administrator và không cần cài thêm Visual C++ Redistributable.

### Bước 3: Mở app

Sau khi cài xong, chạy:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\OpenIPCPhoneBridge.exe
```

### Bước 4: Cho phép firewall

Nếu Windows Firewall hỏi quyền, cho phép ứng dụng trên mạng **Private** để nhận UDP.

### Bước 5: Kiểm tra cổng mạng

Receiver lắng nghe UDP cổng `47002`. Nếu không thấy hình, kiểm tra firewall và bảo đảm laptop/điện thoại cùng mạng.

### Bước 6: Nhập IP laptop trên Android

Lấy IPv4 của card Wi-Fi/hotspot trên laptop, nhập vào Android, rồi bấm bắt đầu truyền.

## Dependencies nằm trong installer AIO

- Qt 6: Core, Gui, Network, OpenGL, QML, Quick, Quick Controls, Effects, Layouts, Shapes, SVG.
- FFmpeg 7: `avcodec`, `avdevice`, `avfilter`, `avformat`, `avutil`, `swresample`, `swscale`.
- MinGW runtime: `libgcc_s_seh-1.dll`, `libstdc++-6.dll`, `libwinpthread-1.dll`.
- Đồ họa/plugin: `D3Dcompiler_47.dll`, `opengl32sw.dll`, QML, `platforms`, `imageformats`, `generic`, `networkinformation`, `tls`.

## Xử lý lỗi thường gặp

- **Không có hình:** kiểm tra cùng Wi-Fi, đúng IPv4 laptop, cổng `47002` và Windows Firewall.
- **Thiếu DLL hoặc không mở được EXE:** chạy lại `OPB-v1.0.1-Setup.exe` để cài lại trọn bộ app và dependencies.
- **Android không truyền:** cấp lại quyền ghi màn hình và tắt tiết kiệm pin cho ứng dụng.
- **Không thấy camera:** ứng dụng này là cầu nối màn hình điện thoại; PixelPilot/WFB-NG vẫn chịu trách nhiệm nhận hình ảnh camera.

## Build từ source

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-android-toolchain.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-desktop-toolchain.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-android.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-desktop.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\package-desktop.ps1
ctest --test-dir .\Desktop_app_nhận\build --output-on-failure
```

APK được tạo trong `dist-mobile/OPB-v1.0.7.apk`. Bộ Windows được phát hành với tên `OPB-v1.0.1-Setup.exe`.

## Quy ước phiên bản

Mỗi bản cập nhật tăng version và đổi tên file theo mẫu `OPB-vX.Y.Z.apk` và `OPB-vX.Y.Z-Setup.exe`. Bản mobile hiện tại là `v1.0.7`; bản Windows là `v1.0.1`.
