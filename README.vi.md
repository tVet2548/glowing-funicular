# FFmpeg API Extended

Ghi hình và ghép âm thanh cho các mod quay video Geometry Dash (Echo, XdBot, Eclipse Menu...). Tác giả: **Luminol**.
Giữ nguyên API công khai của FFmpeg API v2 và id mod `eclipse.ffmpeg-api`, nên các mod tìm id này đều thấy.

**English: [README.md](README.md)**

## Hơn bản gốc v2.0.0 ở đâu
- **Máy yếu render được.** Khung hình qua hàng đợi giới hạn theo RAM sang luồng mã hóa riêng, lật ảnh không tốn gì, đổi màu đa luồng, preset x264 theo cấu hình máy, và cơ chế bảo vệ RAM thấp tự thu nhỏ mọi thứ khi thiếu bộ nhớ.
- **Có tiếng ở mọi nơi.** Track AAC có AudioSpecificConfig (hết lỗi "Source Error"), WAV/48 kHz chạy được, âm thanh dài hơn video bị cắt đúng chỗ video kết thúc, có cài đặt offset / fit / bitrate.
- **Không crash.** Mọi hàm vào đều bắt exception, kích thước lẻ hay thiếu phần cứng thành thông báo lỗi, encoder lỗi thì tự chuyển sang libx264 / mpeg4.
- **Màu đúng.** Video HD được chuyển và gắn thẻ BT.709.
- **Log cho từng lần render:** thông tin máy, cài đặt, mod đang chạy, từng bước, dòng log của mod khác, hồ sơ tốc độ (nghẽn ở game hay ở encoder), và ghi chú khi game chết giữa lúc render.
- **Cửa sổ settings:** mục nâng cao tô đỏ, có nút reset toàn bộ.

## Cài đặt
1. Xóa mọi bản FFmpeg API khác khỏi thư mục mods: `eclipse.ffmpeg-api.geode` (bản gốc, trùng id), `reborn.ffmpeg-api.geode`, `local.ffmpeg-audio-fix.geode`.
2. Bỏ `eclipse.ffmpeg-api.geode` (mod này) vào thư mục mods và bật nó.
3. Khởi động lại game. Log Geode có dòng `FFmpeg API Extended v2.4.0 is up`.

Echo và XdBot từ chối render khi không có mod nào mang id `eclipse.ffmpeg-api`; đó chính là thông báo "chưa cài".
Trên Windows, XdBot chỉ dùng mod này khi cài đặt *ffmpeg.exe path* của nó không trỏ tới một `ffmpeg.exe` có thật.

## Cấu trúc
```
mod.json  CMakeLists.txt  about.md  changelog.md  support.md  logo.png  LICENSE  THIRD_PARTY.md
include/   header API công khai của FFmpeg API v2
src/       recorder.cpp  audio_mixer.cpp  config.hpp  main.cpp  settings_ui.cpp  + vài hàm phụ nhỏ
cmake/     ffmpeg.cmake (link FFmpeg tĩnh dựng sẵn)
scripts/   build-ffmpeg.sh  versions.env  set-mod-id.py
test/      run_tests.sh, Geode giả, công cụ kiểm tra
docs/      SETTINGS  LOGGING  COMPATIBILITY  SUBMIT_TO_INDEX   (tiếng Anh + .vi.md)
```
Bắt đầu với [BUILD_GUIDE.vi.md](BUILD_GUIDE.vi.md). Việc còn dở và giới hạn đã biết: [TODO.vi.md](TODO.vi.md).

## Giấy phép
`LICENSE` áp dụng cho mã nguồn của repo. Bản nhị phân còn chứa FFmpeg và libx264 (GPL), xem THIRD_PARTY.md.
