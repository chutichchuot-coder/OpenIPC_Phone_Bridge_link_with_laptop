# Lịch sử nghiên cứu và sửa lỗi OpenIPC Phone Bridge

Tài liệu này ghi lại quá trình nghiên cứu, các lỗi đã gặp, các thay đổi đã thực hiện và trạng thái kiểm tra của từng phiên bản Android và Windows trong workspace `D:\huhu`.

## Phạm vi và nguyên tắc

- OPB chỉ chuyển màn hình Android đang chạy PixelPilot/WFB-NG tới laptop bằng H.264/RTP qua UDP.
- OPB không flash firmware, không sửa firmware OpenIPC, không sửa WFB-NG và không đọc hoặc thay đổi `gs.key`.
- `RTL8812AU` là dongle Wi-Fi gắn với điện thoại trong quá trình sử dụng; tên điện thoại người dùng đặt là `RTL8812AU`, còn tên laptop là `chủ tịch chuột`.
- Hai thiết bị phải dùng cùng mạng nội bộ và Android gửi tới IPv4 thật của laptop ở cổng UDP `47002`.
- Bản Windows AI là nhánh riêng. Receiver Windows cũ, Android và firmware không bị thay đổi khi tích hợp YOLO.

Các version được ghi dưới đây gồm version trong source/artifact và các mốc commit đã tồn tại. Một số commit trung gian chỉ đổi tên file, README hoặc đóng gói, không phải một bản phát hành chức năng độc lập.

## 1. Android app

### 1.1. Bản khởi đầu `0.1.0`

Artifact/source ban đầu được tạo trong commit `b9c93b1` với `versionCode = 1`, `versionName = "0.1.0"`.

Chức năng ban đầu:

- Xin quyền MediaProjection để ghi màn hình.
- Dùng `MediaCodec` mã hóa màn hình thành H.264.
- Đóng gói H.264 thành RTP/UDP bằng native C++/JNI.
- Có foreground service để stream khi app không ở foreground.
- Nhập IP laptop và cổng UDP.

Vấn đề của giai đoạn đầu:

- Luồng từ điện thoại sang laptop có thể không tới receiver.
- Khi lỗi xảy ra, notification chưa mô tả đủ bước đang dừng ở đâu.
- Token ghi màn hình và lỗi khởi tạo service chưa được kiểm tra/hiển thị đầy đủ.
- Việc chọn network route chưa đủ rõ khi điện thoại vừa có Wi-Fi, hotspot hoặc mạng di động.

### 1.2. Bản `1.0.1`

Commit `648de7e` tăng Android lên `versionCode = 2`, `versionName = "1.0.1"` và cập nhật tên file/phân phối APK.

Đây chủ yếu là mốc đóng gói và đổi tên artifact. Lỗi stream cốt lõi chưa được xử lý hoàn toàn ở mốc này.

### 1.3. Bản `1.0.2`

Commit `e3b45a1` tăng Android lên `versionCode = 3`, `versionName = "1.0.2"`, với mục tiêu sửa lỗi đóng gói và trạng thái data stream.

Đã sửa/bổ sung:

- Thêm trạng thái khởi động theo từng bước: encoder thread, tạo H.264 encoder, encoder ready và screen capture attached.
- Thêm timeout khởi động khoảng 5 giây để không im lặng khi stream không bắt đầu.
- Đẩy cập nhật notification về main thread an toàn hơn.
- Dọn callback khi service bị hủy để tránh notification cũ cập nhật sau khi đã stop.

Lỗi người dùng còn gặp sau bản này:

```text
Screen capture permission missing
```

Nguyên nhân là token MediaProjection có thể bị thiếu, bị thu hồi hoặc không còn hợp lệ khi service được start lại. Bản `1.0.2` đã hiển thị trạng thái tốt hơn nhưng flow xin quyền chưa đủ chắc chắn.

### 1.4. Bản `1.0.4` - sửa flow quyền ghi màn hình

Commit `01dff43` tăng Android lên `versionCode = 5`, `versionName = "1.0.4"` và tập trung sửa lỗi capture permission.

Đã sửa:

- Chuyển từ callback `onActivityResult` cũ sang `ActivityResultContracts.StartActivityForResult()`.
- Giữ `resultCode` và `Intent` MediaProjection sau khi người dùng chọn **Start now**.
- Kiểm tra rõ `resultCode`, projection data và MediaProjection trước khi tạo encoder.
- Thêm bắt lỗi service, log lỗi và notification lỗi thay vì để service dừng im lặng.
- Hiển thị rõ lỗi thiếu laptop IP, thiếu capture token, MediaProjection unavailable và lỗi service.
- Thêm trạng thái `Stream startup timeout` nếu encoder không báo tiến triển.
- Bắt đầu phát notification từ trạng thái `Starting PixelPilot stream`.

Kết quả mong muốn sau bản này là Android không còn cố stream bằng một capture token rỗng hoặc token đã bị từ chối.

### 1.5. Bản `1.0.6` - xử lý start sau khi cấp quyền

Commit `336cd1a` tăng Android lên `versionCode = 7`, `versionName = "1.0.6"`.

Đã sửa/bổ sung:

- Nếu người dùng nhấn Start khi chưa cấp quyền, app tự mở hộp thoại capture và ghi nhớ ý định start sau khi cấp quyền thành công.
- Chặn mở nhiều hộp thoại capture cùng lúc bằng cờ request-in-flight.
- Sao chép projection `Intent` trước khi đưa vào service.
- Dùng `IntentCompat` để đọc Parcelable an toàn hơn trên các API Android mới.
- Chỉ chấp nhận `Activity.RESULT_OK`; nếu không có token hợp lệ thì báo yêu cầu cấp quyền lại.
- Reset token sau khi gửi service để giảm nguy cơ tái sử dụng token cũ.

Lỗi đã nhắm tới:

- Nhấn Start ngay khi chưa cấp quyền nhưng app không chuyển sang flow cấp quyền.
- Token capture cũ còn giữ trong Activity sau khi stream đã dừng.
- Android mới trả Parcelable khác cách đọc cũ.

### 1.6. Bản `1.0.7` - bản mobile hoạt động ổn định hiện tại

Commit `1453601` tăng Android lên `versionCode = 8`, `versionName = "1.0.7"`. Đây là bản người dùng xác nhận hoạt động hoàn toàn bình thường.

Đã giữ/sửa các điểm chính:

- Giữ flow xin quyền MediaProjection bằng Activity Result API.
- Giữ trạng thái notification theo tiến trình stream.
- Chuyển từ chọn cứng một Wi-Fi network sang để hệ thống chọn route phù hợp bằng `bindProcessToNetwork(null)`, tránh ép sai interface khi điện thoại đang dùng hotspot hoặc mạng nội bộ khác.
- Tiếp tục kiểm tra IP và port trước khi start.
- Tiếp tục báo lỗi khi native UDP send thất bại.
- Giải phóng VirtualDisplay, Surface, MediaCodec, socket và projection khi stop.
- Gửi SPS/PPS từ output format trước frame IDR khi encoder cung cấp các CSD này.

Artifact hiện tại:

```text
D:\huhu\dist-mobile\OPB-v1.0.7.apk
```

Thông tin build đã kiểm tra:

- `versionCode = 8`.
- `versionName = 1.0.7`.
- Build Android thành công cho `arm64-v8a`, `armeabi-v7a`, `x86` và `x86_64`.
- APK có native library `libbridge-native.so` cho cả bốn ABI.
- `pip check` của prototype và Python compile pass; Android unit test hiện không có test source riêng (`NO-SOURCE`).

### 1.7. Lỗi Android đã gặp trong thực tế và cách phân biệt

#### `Screen capture permission missing`

Đây là lỗi quyền/token ghi màn hình, không phải lỗi IP laptop. Cách xử lý là Stop, cấp lại quyền **Start now**, sau đó Start lại.

#### Notification chỉ ghi `Starting PixelPilot stream`

Điều này nghĩa là service đã được gọi nhưng chưa đi qua các bước encoder/UDP. Cần xem notification tiếp theo hoặc lỗi service. Các trạng thái quan trọng sau đó là:

```text
Encoder thread started
UDP ready: <laptop-ip>:47002
Encoder ready
Screen capture attached
```

#### Điện thoại có hình nhưng laptop nhận `Packets 0`

Đây thường là lỗi route/IP/firewall hoặc receiver chưa start, không phải lỗi YOLO. Kiểm tra laptop đã nhấn Start receiver, Android nhập đúng IP của adapter cùng mạng và Windows Firewall đã cho phép mạng Private.

## 2. Windows receiver thường

### 2.1. Bản receiver nền `v1.0.1`

Artifact cũ hiện có:

```text
D:\huhu\dist-laptop\OPB-v1.0.1-Setup.exe
```

Kiến trúc:

- Nhận UDP bằng Qt `QUdpSocket` ở cổng `47002`.
- Kiểm tra RTP version, payload type, CSRC và extension header.
- Ghép NAL H.264 thường, STAP-A và FU-A.
- Phát hiện mất sequence để bỏ access unit lỗi và chờ frame kế tiếp.
- Giải mã H.264 bằng FFmpeg.
- Chuyển frame sang QImage và hiển thị bằng Qt Quick.

Các lỗi người dùng gặp khi dùng receiver thường:

- Laptop và điện thoại không thật sự cùng mạng.
- Nhập IP của Wi-Fi nhà trong khi điện thoại đang kết nối hotspot của laptop/điện thoại, hoặc ngược lại.
- Laptop dùng dây LAN nhưng Android gửi vào IP của Wi-Fi khác.
- Firewall chặn UDP `47002`.
- Receiver chưa nhấn Start receiver trước khi Android start.
- Android chưa cấp capture permission nên không có RTP để receiver nhận.

Khi các lỗi này xảy ra, viewer thường vẫn mở bình thường nhưng thống kê giữ ở:

```text
Packets 0 · Dropped 0 · Frames 0 · Data 0 KB
```

Đây là lý do cần kiểm tra `Packets` trước `Frames`: nếu packets bằng 0 thì chưa có dữ liệu tới receiver.

### 2.2. Kiểm tra regression receiver

Test matrix receiver đã chạy `501/501` case pass, gồm:

- 160 case FU boundary hợp lệ.
- 80 case STAP/FU hợp lệ.
- 90 case RTP header variant.
- 50 case RTP header/payload sai.
- 50 case sequence gap và phục hồi.
- 50 case FU bị cắt và phục hồi.
- 21 case packet rỗng/unknown boundary.

Các case malformed không được kỳ vọng tạo frame; oracle là receiver không crash và vẫn nhận được frame hợp lệ sau đó.

## 3. Windows AI receiver `OPB-receiver-Yolo11n-laptop-v107.exe`

Đây là artifact AI trung gian được tạo sau khi bản mobile `1.0.7` đã ổn định:

```text
D:\huhu\dist-laptop-ai\OPB-receiver-Yolo11n-laptop-v107.exe
```

Mục tiêu:

- Giữ receiver UDP/H.264 cũ làm đường vào.
- Thêm model `YOLO11n`.
- Chỉ nhận class `person`.
- Dùng OpenCV/C++ để letterbox, suy luận, lọc/NMS và vẽ box.
- Có thanh kéo chỉnh sensitivity.

Giới hạn của artifact trung gian:

- Chưa phải gói AIO cuối cùng được chuẩn hóa lại theo V108.
- Khả năng chọn backend phần cứng và kiểm tra packaging chưa đầy đủ như bản V108.
- Không thay thế hoặc sửa `dist-laptop` receiver cũ.

## 4. Windows AI AIO `V108`

### 4.1. Vì sao tạo nhánh AI riêng

Người dùng yêu cầu giữ nguyên `dist-laptop` và receiver hiện tại, chỉ tạo một bản mới có AI. Vì vậy phần AI nằm trong `Desktop_app_ai`, dùng lại source receiver làm dependency của target AI nhưng không sửa source receiver cũ.

Artifact mới nhất:

```text
D:\huhu\dist-laptop-ai\OPB-YOLO-V108-AIOInstaller.exe
```

Sau khi chạy installer, app nằm ở:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8
```

Executable:

```text
%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8\OpenIPCPhoneBridge.exe
```

### 4.2. Tích hợp YOLO11n/OpenCV

Đã thêm:

- `PersonDetector` chạy native C++ bằng OpenCV DNN.
- Model cố định là `yolo11n.onnx`, export từ `yolo11n.pt` với input `320x320`.
- Chỉ giữ class ID `0` là `person`.
- Letterbox giữ tỷ lệ ảnh và ánh xạ box ngược về kích thước frame gốc.
- NMS loại box trùng.
- `cv::rectangle` và `cv::putText` vẽ box/confidence trực tiếp lên frame.
- Latest-frame slot: khi AI bận, frame mới thay thế frame cũ để tránh hàng đợi tăng vô hạn.
- Slider sensitivity từ `0.05` đến `0.99`; mặc định `0.95` theo logic app hiện tại.

### 4.3. Tự dò phần cứng và chọn backend

`HardwareInfo` dò:

- Tên CPU từ Windows registry.
- Tên GPU qua DXGI.
- CUDA driver và số CUDA device qua `nvcuda.dll` nếu có.
- CUDA backend/OpenCL backend mà chính OpenCV runtime hiện tại hỗ trợ.
- OpenCL runtime và target FP16.

Thứ tự chọn:

1. CUDA FP16/CUDA nếu có CUDA driver và OpenCV DNN CUDA backend.
2. OpenCL FP16/OpenCL nếu có OpenCL runtime và OpenCV OpenCL backend.
3. OpenCV CPU với `cv::setUseOptimized(true)` và số thread giới hạn an toàn.

Trên laptop hiện tại:

```text
CPU: 11th Gen Intel(R) Core(TM) i7-1165G7 @ 2.80GHz
GPU: Intel(R) Iris(R) Xe Graphics
Backend: OpenCL FP16
```

Artifact hiện tại không có OpenCV CUDA backend vì workspace không có CUDA toolkit. Vì vậy không được nói rằng bản V108 hiện tại chạy CUDA thật trên NVIDIA; máy NVIDIA sẽ fallback OpenCL/CPU trong artifact này.

### 4.4. Tối ưu và dọn rác an toàn

Đã thêm:

- Đặt process priority ở mức `Above normal`, không dùng `Realtime`.
- Giữ OpenCV optimized path và backend đã chọn.
- Giữ cache OpenCL trong thư mục app để giảm startup/autotuning latency.
- Tắt OpenCL DNN autotuning tự động gây treo startup dài trong lần chạy đầu.
- Dọn thư mục tạm OPB cũ hơn 24 giờ, chỉ với pattern chính xác `opb-ai-<PID>`.
- Bỏ qua thư mục temp của process hiện tại.
- Không xóa Windows Temp chung, browser cache, system cache, working set hoặc OpenCL cache.

### 4.5. Lỗi packaging được phát hiện và sửa

Trong audit AIO, phát hiện script đóng gói AI dùng nhầm thư mục QML của receiver cũ cho bước `windeployqt`. Gói vẫn mở được vì module gần giống nhau, nhưng đây là lỗi boundary có thể làm thiếu plugin khi QML AI thay đổi.

Đã sửa script để `windeployqt` quét đúng:

```text
Desktop_app_ai/qml
```

Sau đó đóng gói lại và smoke test cài vào đường dẫn `%LOCALAPPDATA%\OpenIPCPhoneBridge\ai-v1.0.8` thành công.

### 4.6. Kết quả test V108

Các kết quả đã thực sự chạy trên máy local:

- AI synthetic matrix: `3006/3006` pass.
- AI ảnh thực: `501/501` pass.
- AI video frame: `501/501` pass.
- Tổng AI evidence: `4008/4008` pass.
- Hardware selection: `502/502` pass.
- Receiver regression: `501/501` pass.
- CMake/CTest AI: `3/3` test pass.
- Native YOLO11n smoke: phát hiện người trong fixture bus, backend `OpenCL FP16`.
- AIO installer smoke: installer exit `0`, app mở được, model `10,575,719` bytes, OpenCL cache xuất hiện.
- Payload có executable, Qt/QML plugin, FFmpeg DLL, OpenCV DLL và model.

Latency matrix native trên laptop hiện tại:

```text
1002 frame media
Average: 51.8 ms/frame
P50: 49 ms
P95: 71 ms
P99: 82 ms
Max: 280 ms
```

Đây là đo local trên fixture và máy hiện tại, không phải cam kết latency trên mọi laptop hoặc mạng Wi-Fi.

## 5. Những việc chưa được chứng minh bằng thiết bị thật

Các điểm sau chưa được tính là PASS vì môi trường audit không có thiết bị tương ứng:

- Stream end-to-end từ PixelPilot/WFB-NG thật trên dongle RTL8812AU.
- Điện thoại Android thật kết nối vào hotspot thật trong phiên audit cuối.
- Camera FPV thật và VTX/VRX thật.
- NVIDIA GPU có CUDA toolkit và OpenCV CUDA backend.
- Đo latency qua mạng Wi-Fi thật trong điều kiện nhiễu.
- Android instrumentation/UI test thật; Gradle hiện báo `testDebugUnitTest NO-SOURCE`.

Các test local chỉ chứng minh logic native, RTP/H.264 fixture, model, packaging và fallback backend; không thay thế kiểm thử phần cứng thực tế.

## 6. Bảng artifact hiện có

| Artifact | Ý nghĩa | Trạng thái |
|---|---|---|
| `dist-mobile/OPB-v1.0.7.apk` | Android streamer | Bản mobile người dùng xác nhận hoạt động |
| `dist-laptop/OPB-v1.0.1-Setup.exe` | Windows receiver không AI | Bản cũ, giữ nguyên |
| `dist-laptop-ai/OPB-receiver-Yolo11n-laptop-v107.exe` | AI receiver trung gian | Giữ lại để tham chiếu |
| `dist-laptop-ai/OPB-YOLO-V108-AIOInstaller.exe` | Windows AI AIO mới nhất | Bản khuyến nghị |

## 7. Commit history tham chiếu

- `b9c93b1`: initial OpenIPC phone bridge implementation.
- `648de7e`: đổi tên/phân phối file, mốc Android `1.0.1`.
- `e3b45a1`: sửa package/data stream, mốc Android `1.0.2`.
- `72a7947`: sửa phone không stream tới laptop, thêm network state và status notification.
- `01dff43`: sửa capture permission, mốc Android `1.0.4`.
- `336cd1a`: cải thiện flow cấp quyền rồi tự start, mốc Android `1.0.6`.
- `1453601`: mốc Android `1.0.7`.
- `13466b0`: thêm prototype YOLO vào workspace.
- `e538268`: cập nhật YOLO AI, tự dò phần cứng, tăng tốc PC và AIO V108.
- `26b8ce0`, `c2b6361`: cập nhật README/chính tả.

## Kết luận

Lỗi Android nghiêm trọng nhất là capture permission/token bị thiếu hoặc hết hiệu lực; lỗi kết nối thường là sai route/IP/firewall/start order; lỗi Windows AI trước đây là thiếu pipeline YOLO/backend/packaging đầy đủ. Bản hiện tại đã tách mobile `1.0.7`, receiver cũ và AI AIO `V108`, đồng thời có test local evidence cho các nhánh logic chính.

Không có tuyên bố nào trong tài liệu này đồng nghĩa với việc đã kiểm thử thành công firmware OpenIPC, WFB-NG, dongle VRX/VTX hoặc CUDA thật trên mọi máy.
