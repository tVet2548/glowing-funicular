# Tương thích

| | |
|---|---|
| Id mod | `eclipse.ffmpeg-api`. Echo và XdBot kiểm tra đúng id này bằng `Loader::isModLoaded` (XdBot còn khai nó là phụ thuộc bắt buộc, thiếu nó XdBot không nạp được). Phải xóa bản gốc cùng id trước khi cài |
| API cho mod khác | Giữ nguyên **FFmpeg API v2**: cùng header (`include/*.hpp` không đổi byte nào), cùng `VTABLE_VERSION` (qua `FetchVTableEvent`: Echo, Eclipse và các mod ghi hình khác), cùng chữ ký `ffmpeg::Recorder`, `ffmpeg::AudioMixer`. Layout `Recorder::Impl` (ABI) không đổi: trạng thái thêm được giữ ở bảng riêng |
| Geometry Dash | `"gd": "*"` (mod không dùng binding của GD) nên không phụ thuộc phiên bản 2.2074 / 2.2081 / 2.209x |
| Geode | Build cho **5.11.x** (Echo yêu cầu 5.11.1; 5.11.2 đã sửa lỗi crash của GD 2.209). Geode 6.0 (alpha) đổi ABI: cần build lại bằng SDK 6 khi nó ra bản ổn định |
| Nền tảng | Android 32/64-bit (Android 6+, tức Android 9 và mới hơn đều chạy), Windows 64-bit, macOS (Intel + Apple Silicon). iOS: chưa có |
| Encoder phần cứng | Android: `h264_mediacodec` (mod nạp JavaVM cho FFmpeg lúc khởi động). Windows: NVENC, AMF, Media Foundation, D3D11VA. macOS: VideoToolbox. Luôn có `libx264` và `mpeg4` |

## Khác biệt hành vi so với v2.0.0 (đã chủ ý)
- Màu HD được chuyển và gắn thẻ BT.709 (bản cũ chuyển bằng BT.601 mà không gắn thẻ nên trình phát hiển thị lệch màu). Setting *Video colour matrix = BT.601* cho lại hình cũ.
- Mỗi giây một khung hình khóa (`gop = fps`); preset x264 theo profile máy (`veryfast` ở Balanced) thay vì `medium`.
- Encoder không khởi động được thì tự thử libx264 → mpeg4 (tắt bằng *Fallback encoder*). Tên codec như `h264` được hiểu như lệnh `ffmpeg -c:v h264`.
- Kích thước lẻ với định dạng YUV 4:2:0 bị từ chối với thông báo rõ ràng (trước đây encoder tự báo lỗi hoặc treo).
- Các hàm C của FFmpeg (`av_*`, ~13.000 symbol) không còn xuất ra từ thư viện mod trên Android/Linux; chỉ API C++ của mod được xuất. Mod nào gọi trực tiếp `av_*` từ thư viện này sẽ không chạy (không có mod ghi hình nào cần việc này).
- Phải gọi `stop()` trước khi hủy `Recorder` (như trước); đường vtable tự làm việc đó.
- Âm thanh dài hơn video bị cắt đúng chỗ video kết thúc (XdBot gửi cả bài hát); tắt bằng setting *Cut audio where the video ends*.
- Chuỗi bộ lọc màu có tiền tố `colorspace=` (XdBot) vẫn được chấp nhận.
- Âm thanh: `mixVideoAudio` chỉ kéo giãn khi lệch ≤10% (trước kia kéo bất kể lệch bao nhiêu); `mixVideoRaw` vẫn suy ra tốc độ từ độ dài như cũ.

## Windows và `ffmpeg.exe`
Echo bản Windows chạy `ffmpeg.exe` thật (không dùng API); XdBot chỉ dùng mod này khi không có `ffmpeg.exe`. Mod này không giả `ffmpeg.exe`: lý do trong TODO.vi.md.

## Chưa kiểm chứng trên máy thật
Test PC (FFmpeg 9.0.3 thật + Geode giả) bao phủ logic mã hóa, ghép âm thanh, cấu hình, log, settings. Chưa chạy được ở đây: dựng FFmpeg cho Android/Windows/macOS, biên dịch với Geode SDK thật, và chạy trên điện thoại. Lần chạy CI đầu tiên của mỗi nền tảng có thể cần chỉnh nhỏ (xem docs/BUILD.md).
