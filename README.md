**Lý do tôi làm app này: Do có lỗi phát sinh trong quá trình kết nối giữa bộ thu dongle của mạch phát nhận camera VTX VRX với laptop của tôi nên laptop tôi không thể đọc được cổng USB/BUS. Tôi làm ra app này để giải quyết triệt để bài toán khó khăn và gặp lỗi của mình, cũng mong muốn đóng góp cho cộng đồng mã nguồn mở và các đồng chí đang gặp vấn đề đồng cảnh ngộ. Anh em cứ việc dùng hay biến tấu thỏa thích (Giấy phép: MIT)**


# OpenIPC Phone Bridge (OPB)

OpenIPC Phone Bridge chuyển hình ảnh màn hình Android đang chạy PixelPilot/WFB-NG tới laptop Windows qua mạng nội bộ. Ứng dụng không flash firmware, không thay đổi WFB-NG và không đọc hoặc sửa `gs.key`.

## Phiên bản hiện tại

| Thành phần | File mới nhất | Vị trí trong workspace |
|---|---|---|
| Android | `OPB-v1.0.7.apk` | `dist-mobile/` |
| Windows AI AIO | `OPB-YOLO-V108-AIOInstaller.exe` | `dist-laptop-ai/` |
| Windows receiver cũ | `OpenIPCPhoneBridge.exe` | `Desktop_app_nhận/build/package/` |

Bản Windows AI AIO là bản khuyến nghị. File cài duy nhất là:

```text
dist-laptop-ai/OPB-YOLO-V108-AIOInstaller.exe
```

Sau khi chạy installer, app được cài vào:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8
```

Executable chính:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8\OpenIPCPhoneBridge.exe
```

Không cần tải BAT, ZIP runtime, Qt, FFmpeg, MinGW, DLL hoặc model riêng.

## Cách hoạt động

- **Android:** xin quyền ghi màn hình, mã hóa màn hình thành H.264 và gửi RTP/UDP.
- **Windows receiver:** nhận UDP cổng `47002`, giải mã H.264 bằng FFmpeg và hiển thị bằng Qt.
- **Bản AI:** xử lý từng frame bằng model `YOLO11n`, chỉ giữ class `person` và vẽ bounding box bằng OpenCV/C++.
- **Độ trễ:** dùng hàng đợi latest-frame, bỏ frame cũ khi AI đang bận để tránh tích tụ trễ.
- **Tối ưu phần cứng:** tự chọn CUDA nếu bản OpenCV có CUDA backend, sau đó OpenCL, cuối cùng là CPU tối ưu.
- **Dọn rác an toàn:** chỉ dọn thư mục tạm OPB cũ hơn 24 giờ; không xóa Windows Temp, cache hệ thống hoặc cache OpenCL đang giúp giảm độ trễ.

## Cài và kết nối Android

### Bước 1: Tải APK

Tải `dist-mobile/OPB-v1.0.7.apk` về điện thoại.

### Bước 2: Cho phép cài APK

Nếu Android hỏi, bật **Cho phép cài ứng dụng không rõ nguồn** cho trình duyệt hoặc trình quản lý tệp đang mở APK.

### Bước 3: Cài và mở app

Mở APK, chọn **Cài đặt**, rồi mở **OpenIPC Phone Bridge**.

### Bước 4: Kết nối cùng mạng

Điện thoại và laptop phải ở cùng mạng nội bộ. Nếu dùng hotspot 5 GHz của điện thoại, laptop phải kết nối Wi-Fi vào đúng hotspot đó. Không dùng IP của laptop ở mạng khác.

Laptop có thể dùng Ethernet hoặc Wi-Fi, nhưng adapter đó phải cùng subnet với điện thoại. Khi có nhiều adapter, chọn IPv4 của adapter đang thực sự kết nối với điện thoại.

### Bước 5: Lấy IP laptop

Trên laptop chạy:

```powershell
ipconfig
```

Lấy dòng **IPv4 Address** của adapter cùng mạng với điện thoại. Nhập IP đó vào ô laptop IP trên Android. Giữ UDP port là `47002`.

### Bước 6: Cấp quyền ghi màn hình

Nhấn **Allow screen capture** hoặc **Start PixelPilot stream**, sau đó chọn **Start now** trong hộp thoại Android. Nếu thấy `Screen capture permission missing`, nhấn Stop, cấp quyền lại và Start lần nữa.

### Bước 7: Mở receiver Windows trước

Mở bản AIO trên laptop, nhấn **Start receiver**, kiểm tra port `47002`, rồi mới nhấn Start trên Android.

### Bước 8: Mở PixelPilot/WFB-NG

Để PixelPilot/WFB-NG hoạt động bình thường. Notification Android nên đi qua các trạng thái `UDP ready` và `Screen capture attached`. Trên viewer Windows, `Packets`, `Frames` và `Data` phải tăng.

## Cài Windows bằng AIO

### Bước 1: Chạy installer

Mở:

```text
dist-laptop-ai/OPB-YOLO-V108-AIOInstaller.exe
```

Không cần quyền Administrator trong cài đặt thông thường.

### Bước 2: Dependencies tự cài

Installer tự giải nén toàn bộ thành phần vào `%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8`, gồm:

- Qt 6, QML, Quick Controls và plugin nền tảng.
- FFmpeg runtime.
- OpenCV core, imgproc và dnn.
- MinGW runtime.
- Model `models\yolo11n.onnx`.
- OpenCL runtime configuration và cache cục bộ.

### Bước 3: Cho phép Windows Firewall

Nếu Windows Firewall hỏi, cho phép app trên mạng **Private** để nhận UDP. Không cần mở cổng Internet công cộng.

### Bước 4: Chạy viewer

Mở app từ Start Menu/shortcut nếu đã tạo, hoặc chạy:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8\OpenIPCPhoneBridge.exe
```

### Bước 5: Chỉnh độ nhạy YOLO

Thanh **YOLO sensitivity** cho phép kéo thủ công. Giá trị cao hơn giúp nhận người nhạy hơn nhưng có thể tăng false positive; giá trị thấp hơn nghiêm ngặt hơn.

## Tối ưu phần cứng

Khi khởi động, app tự dò CPU, GPU, CUDA driver, OpenCL runtime và backend OpenCV:

1. CUDA/CUDA FP16 nếu artifact có OpenCV DNN CUDA backend.
2. OpenCL/OpenCL FP16.
3. OpenCV CPU với số luồng giới hạn an toàn.

Artifact hiện tại được build trên máy Intel Iris Xe và sử dụng `OpenCL FP16`. Nó không chứa OpenCV CUDA backend vì workspace hiện không có CUDA toolkit. Máy NVIDIA vẫn chạy được bằng OpenCL/CPU fallback, nhưng muốn chạy CUDA thật phải build một artifact OpenCV có CUDA backend tương thích.

App chỉ đặt process priority ở mức **Above normal**, không dùng Realtime/High để tránh làm treo hệ thống. Cache OpenCL được giữ lại để giảm thời gian khởi động và latency.

## Xử lý lỗi thường gặp

### Viewer ghi `Packets 0`

Kiểm tra lần lượt:

1. Android nhập đúng IPv4 của laptop cùng mạng.
2. Hai thiết bị cùng subnet; không dùng IP của mạng Wi-Fi khác.
3. Receiver Windows đã nhấn **Start receiver**.
4. Cả hai app cùng port `47002`.
5. Windows Firewall đã cho phép mạng Private.
6. Android đã chấp nhận quyền ghi màn hình.

### Android ghi `Screen capture permission missing`

Nhấn **Stop stream**, nhấn **Allow screen capture**, chọn **Start now**, rồi nhập lại IP và nhấn Start. Android có thể thu hồi token ghi màn hình sau khi service bị dừng hoặc app bị đóng.

### Android chỉ ghi `Starting PixelPilot stream`

Mở notification để xem lỗi thật. Nếu không có `UDP ready` hoặc `Screen capture attached`, kiểm tra quyền ghi màn hình, quyền notification, tiết kiệm pin và host/port.

### Điện thoại có hình nhưng viewer không có hình

Receiver phải được bật trước Android. Kiểm tra `Packets` trước; nếu vẫn bằng 0 là lỗi mạng/firewall, chưa phải lỗi YOLO. Nếu packets tăng nhưng frames bằng 0, chạy lại AIO để bảo đảm FFmpeg DLL đầy đủ.

### Không thấy camera

OPB chỉ chuyển màn hình PixelPilot/WFB-NG. Việc VTX/dongle nhận được camera vẫn do PixelPilot, WFB-NG và firmware OpenIPC đảm nhiệm; OPB không sửa firmware hoặc ghép đôi VTX.

## Build và kiểm tra từ source

PowerShell có thể chặn script `.ps1`, nên dùng `ExecutionPolicy Bypass`:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-android-toolchain.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup-desktop-toolchain.ps1
```

Build APK:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-android.ps1
```

APK hiện tại được tạo bằng `assembleDebug` và đặt tại `dist-mobile/OPB-v1.0.7.apk`. Muốn phát hành production cần quy trình ký release riêng.

Build và test receiver cũ:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\build-desktop.ps1
ctest --test-dir .\Desktop_app_nhận\build --output-on-failure
```

Build, test và đóng gói bản AI AIO:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\scripts\package-desktop-ai.ps1
```

Lệnh trên build Release, chạy CTest, native YOLO11n smoke test, deploy Qt/QML đúng từ `Desktop_app_ai/qml`, thêm FFmpeg/OpenCV/model và tạo:

```text
dist-laptop-ai/OPB-YOLO-V108-AIOInstaller.exe
```

## Kết quả audit gần nhất

- AI: `4008/4008` case pass, gồm `3006` synthetic, `501` ảnh và `501` video frame.
- Hardware selection: `502/502` case pass.
- Receiver RTP/H.264: `501/501` case pass.
- AIO smoke: installer exit `0`, app mở được, model và OpenCL cache đầy đủ.
- Android Gradle build: pass cho `arm64-v8a`, `armeabi-v7a`, `x86`, `x86_64`.
- Test thiết bị Android thật, camera USB thật, WFB-NG thật và CUDA NVIDIA thật cần phần cứng tương ứng; không được tính là đã test trên laptop hiện tại.

Evidence nằm trong thư mục `audit/` và `Desktop_app_ai/build-ai/audit/`.

## Quy ước phiên bản

- Mobile dùng mẫu `OPB-vX.Y.Z.apk`.
- Windows AI dùng mẫu `OPB-YOLO-VXYZ-AIOInstaller.exe`.
- Bản mới nhất hiện tại là Android `v1.0.7` và Windows AI `V108`.
