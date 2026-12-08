# TODO

**English: [TODO.md](TODO.md)**

## Cố ý chưa làm
### `ffmpeg.exe` ảo trên Windows (được yêu cầu, CHƯA làm)
Ý tưởng: hook việc kiểm tra file `ffmpeg.exe` tồn tại trong Geode, trả lời "có" rồi xử lý ngay trong mod này. Vì sao bản này không có:
- **Nó làm hỏng XdBot.** XdBot chỉ dùng mod này khi **không** thấy `ffmpeg.exe` (`return !foundExe && foundApi;` trong `renderer.cpp`). Giả "có" thì nó đi đường exe và không có gì trả lời.
- **Echo không dùng API trên Windows.** Chuỗi trong Echo có `ffmpeg.exe was not found. Place it next to Geometry Dash.`, lời gọi `CreateProcessW` và dòng lệnh `"{}" -y -nostdin -loglevel error -f rawvideo -pix_fmt {} -s {}x{} -r {} -probesize 32 -analyzeduration 0 -fflags nobuffer -i {} -an ... "{}"`, trong đó `-i` là đường ống tên `\\.\pipe\echo-film-v-{}` do chính Echo tạo và đổ khung hình vào. Ghép video còn cần `ffprobe.exe`.
- Giả không chỉ là "tồn tại": phải hook `CreateProcessW`, đưa cho bên gọi một handle tiến trình mà `WaitForSingleObject` / `GetExitCodeProcess` chấp nhận, đọc đường ống, phân tích đúng dòng lệnh đó, nạp vào `Recorder`. Đó là các hook toàn tiến trình trong một game chạy hàng chục mod, và không thể kiểm thử nếu không có máy Windows. Sai một chỗ là sập cả game, không chỉ mod này.
- Android và macOS không cần giả: XdBot và Echo dùng API ở đó (`shouldUseAPI()` là `true` ngoài Windows).

Nếu vẫn muốn: cần máy Windows để test, dòng lệnh chính xác của từng mod muốn hỗ trợ (Echo đã có ở trên), và phải "lỗi thì đóng" (thứ gì không nhận ra thì chuyển nguyên cho hàm thật).

## Việc cần làm
- [ ] **Chạy build CI đầu tiên cho mọi nền tảng và sửa những gì nó tìm ra.** Mới chạy Linux (test) và Android (bản của tác giả); công thức FFmpeg cho Windows và macOS trong `scripts/build-ffmpeg.sh` chưa được thử.
- [ ] Test trên máy thật: Android 9 (tác giả đã làm), Android 16 / One UI 8, Galaxy A52s, Windows, macOS.
- [ ] Kiểm tra code RAM mới cho Windows/macOS trong `src/sysinfo.hpp` trên máy thật (mới chỉ qua kiểm tra cú pháp với header giả).
- [ ] Đầu vào Surface của MediaCodec (bỏ bước đổi màu bằng CPU trên điện thoại). Xem TODO trong `src/recorder.cpp`.
- [ ] Dựng libx265 / libvpx / libaom như bản gốc (thêm encoder trong `getAvailableCodecs`).
- [ ] Bản iOS.
- [ ] Chuyển sang Geode 6 khi ổn định (đổi ABI).
- [ ] Xác nhận trên level nặng thật (Open Window) là log có `SYNC REPORT ... OK`. Nếu báo MISMATCH thì mod quay đang bỏ khung hình hoặc thu âm thanh lệch bước: lỗi ở phía nó, log cho biết lệch bao nhiêu.
- [ ] `+faststart` chỉ áp cho file được ghép tiếng; video render không tiếng không bị ghi lại.
- [ ] Pháp lý: `LICENSE` là MIT nhưng bản nhị phân chứa mã GPL (libx264); header công khai lấy từ mod gốc. Cần quyết định giấy phép và hỏi tác giả gốc trước khi đăng (docs/SUBMIT_TO_INDEX.vi.md).
- [ ] Nếu đưa lên Geode index thì không dùng được id `eclipse.ffmpeg-api` trừ khi đội Eclipse đồng ý.

## Đã xong ở v2.3.0
- [x] Lệch tiếng ở level nặng: fit có giới hạn (120 ms), SYNC REPORT, không đổi cao độ.
- [x] Preset (có Heavy-level-safe), benchmark, nút log, `+faststart`, RAM trên Windows/macOS, tách `main.cpp`.

## Đã xong ở v2.2.0
- [x] Crash khi mở settings (bánh răng): việc tô đỏ chạy ngay trong `init` của node settings.
- [x] Id mod về lại `eclipse.ffmpeg-api` (Echo và XdBot báo "chưa cài"; XdBot không nạp được khi thiếu nó).
- [x] Âm thanh dài hơn video bị cắt (XdBot gửi cả bài hát); chịu được tiền tố `colorspace=`; đã test đầu vào RGB24.
- [x] Bỏ mã lặp (xả packet, chặn exception, mở đầu ghép âm, báo cáo file).
