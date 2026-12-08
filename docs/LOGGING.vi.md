# Hệ thống log

Mỗi lần render ghi một file `render-YYYYMMDD-HHMMSS-mmm.log` trong thư mục `render-logs/` của mod. Đường dẫn được in ở log Geode: dòng `Render log: ...`.
Log bắt đầu khi `initRecorder` được gọi (recorder dò thử tạo rồi bỏ không để lại file rác) và ghi từng dòng ngay (flush) nên vẫn còn nguyên khi game crash.

## Cấu trúc
1. `===== INFO DEVICE =====`: hãng, model, Android, SDK, One UI, chip, ABI (từ thuộc tính hệ thống, cùng nguồn với `getprop`), số nhân CPU, RAM tổng/trống; bản Geode, GD, mod này; **toàn bộ settings** của mod; **danh sách mod đang chạy**.
2. `===== RENDER LOG =====`: từng bước, mỗi dòng có thời gian `[+12.345s]` và luồng `[t3]`.

## Những gì có trong phần 2
- `initRecorder`: codec, độ phân giải, fps, bitrate, định dạng điểm ảnh, dung lượng trống.
- `Device:` và `Settings resolved:`: máy được nhận là loại nào và các con số mod đã chọn (độ dài hàng đợi, luồng, preset).
- `Recorder ready:` encoder thật sự chạy (kể cả khi đã fallback), định dạng điểm ảnh, màu, bộ lọc, hàng đợi (MB).
- `progress:` mỗi 5 giây: số khung, bộ nhớ của game và RAM trống. Nếu game bị Android tắt vì thiếu RAM, các dòng cuối cho thấy RAM tụt dần.
- `Render profile (per frame)`: thời gian game vẽ / giao khung / encoder làm việc / chờ hàng đợi, và kết luận **RENDER-BOUND** hoặc **ENCODER-BOUND**.
- `audio is X s longer than the video: cut at the end of the video`: âm thanh bị cắt theo video (setting *Cut audio where the video ends*).
- `video file:` các track của video vừa tạo.
- `mixVideoRaw` / `mixVideoAudio`: độ dài âm thanh so với video, sample rate được dùng và lý do, offset, bitrate, mức âm (peak/RMS, có im lặng không), thời gian ghép.
- `sound map`: tiếng đầu tiên trên -40 dB / -20 dB bắt đầu lúc nào và độ lớn theo mỗi 5 s của âm thanh đưa vào file. Nếu nhạc bắt đầu trễ trên máy chậm, mốc "loud" đầu tiên cho biết trễ bao nhiêu (xem Audio offset).
- `SYNC REPORT`: số giây video, số giây âm thanh, chênh lệch (ms), đã làm gì, và `OK` hoặc `MISMATCH`. MISMATCH nghĩa là âm thanh KHÔNG bị kéo giãn để che chênh lệch lớn hơn 120 ms: mod quay đã bỏ khung hình hoặc thu âm thanh lệch bước (level nặng?).
- Trong render profile: `game frame time: worst ... ms, N frame(s) over 100 ms`. Level nặng giật theo đợt; video vẫn đủ mọi khung hình, nên dòng này cho thấy độ giật cạnh sync report.
- Dòng `[ffmpeg] ...`: thông điệp của FFmpeg/x264. Dòng `[mod.id LEVEL] ...`: log Geode của mod khác (xem setting *Copy other mods' log lines*).
- `WATCHDOG`: sau khi dừng quay 45 giây mà mod ghi hình không hề yêu cầu ghép âm thanh.
- Dòng cuối `===== END: ... =====`:

| Kết luận | Ý nghĩa |
|---|---|
| `OK: the output has a working audio track` | File có tiếng hợp lệ |
| `NOTE: ... the captured audio was silent` | Ghép được nhưng mod ghi hình đưa vào toàn số 0 (lỗi bắt âm thanh phía mod ghi hình) |
| `MUX FAILED` | Ghép lỗi, lý do nằm cùng dòng (ví dụ hết dung lượng) |
| `PROBLEM: ...` | Đầu ra thiếu track audio / track rỗng / thiếu header AAC |

## Phát hiện render bị gián đoạn
Khi một render bắt đầu mod tạo file đánh dấu `.render-in-progress`; nó bị xóa khi render + ghép âm thanh xong. Lần mở game sau nếu file còn đó, mod ghi vào **cuối log cũ** dòng `this render did NOT finish normally` và cảnh báo trong log Geode. Xem các dòng `progress:` cuối để biết game dừng ở đâu và RAM lúc đó.
