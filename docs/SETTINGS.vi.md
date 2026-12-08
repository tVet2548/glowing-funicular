# Settings (bánh răng của mod)

Hàng **màu đỏ** là cài đặt nâng cao: chỉnh sai có thể làm render chậm hơn hoặc khiến game bị Android tắt. Nút **Reset** ở cuối bảng trả mọi thứ về mặc định.
"Auto"/0 nghĩa là mod tự chọn theo máy (số nhân CPU, RAM trống) và theo độ phân giải.

## Tốc độ render và máy yếu
| Setting | Mặc định | Tác dụng |
|---|---|---|
| Device profile | Auto | Low-end: hàng đợi 2 khung, 2 luồng, preset `ultrafast`. Balanced: 4 khung, 4 luồng, `veryfast`. High-end: 6 khung, 6 luồng, `faster`. Auto = ≤4 nhân hoặc <3,6 GB RAM là Low-end; ≥8 nhân và ≥7,5 GB là High-end |
| Encode on a worker thread | Auto (bật) | Game vẽ khung tiếp theo trong lúc khung trước đang được mã hóa |
| **Frame queue (frames)** 🔴 | 0 = auto | Số khung chờ mã hóa. **RAM dùng = số khung × kích thước khung** (1080p RGBA ≈ 8 MB, 4K ≈ 33 MB) |
| **Queue memory cap (MB)** 🔴 | 0 = auto | Trần RAM của hàng đợi (32 / 96 / 256 MB theo profile). Hàng đợi tự ngắn lại cho vừa trần |
| Colour conversion threads | 0 = auto | Số luồng đổi màu RGB → YUV cho encoder |
| Colour conversion quality | Auto | Fast / Normal / Best |
| x264 speed preset | Auto | Chỉ cho libx264. Preset nhanh hơn render nhanh hơn, chất lượng giảm nhẹ ở cùng bitrate |
| Video colour matrix | Auto | Auto đánh dấu và chuyển màu HD theo BT.709 (màu đúng ở mọi trình phát). `BT.601 (old look)` giữ màu lệch như bản cũ. Nếu mod ghi hình tự đưa bộ lọc `colorspace` thì Auto để nguyên màu |
| Fallback encoder | Bật | Encoder đã chọn không khởi động được (hay gặp với encoder phần cứng) thì thử libx264 rồi mpeg4 thay vì báo lỗi |
| Low-memory guard | Bật | RAM trống <900 MB: hàng đợi còn 1 khung; <400 MB: tắt hàng đợi |

## Âm thanh và đồng bộ
| Setting | Mặc định | Tác dụng |
|---|---|---|
| Audio bitrate (kbps) | 128 | Bitrate AAC |
| Audio length | Fit to video length | Chỉ kéo giãn âm thanh khi nó khác video **tối đa 120 ms tổng cộng**, nên cao độ không đổi và tiếng không bao giờ bị đặt lệch quá 120 ms. Chênh lệch lớn hơn KHÔNG bị che giấu: ghi vào log (`SYNC REPORT`) và hiện toast khi tiếng bị ngắn hoặc bản thu không khớp; tiếng dài hơn thì cắt ở chỗ video kết thúc, ngắn hơn thì thêm im lặng ở cuối. `Never change speed` giữ nguyên tốc độ |
| Audio offset (ms) | 0 | Dương = trễ âm thanh, âm = sớm hơn (±30 s). Độ dài không đổi. Dùng khi một máy luôn bị lệch. Nếu nhạc bắt đầu trễ trên máy chậm, dòng `sound map` trong log render cho biết tiếng đầu tiên bắt đầu lúc nào: nhập số đó dạng âm (trễ 10 s = -10000) |
| Cut audio where the video ends | Bật | Âm thanh dài hơn video (cả bài hát trên một render ngắn) bị cắt đúng chỗ video kết thúc, như `-shortest` của ffmpeg. Tắt để giữ nguyên toàn bộ |
| **Max audio stretch (%)** 🔴 | 10 | Giới hạn theo phần trăm của việc fit ở trên; fit không bao giờ vượt 120 ms dù đặt bao nhiêu. 0 = không bao giờ kéo giãn |

## File đầu ra
| Cài đặt | Mặc định | Tác dụng |
|---|---|---|
| Fast start (web-friendly mp4) | Tắt | Đưa phần chỉ mục của video cuối lên trước dữ liệu, nên phát được ngay khi gửi hoặc xem trước (Discord, trình duyệt). Nó ghi lại cả file, từng làm game trên tablet 3 GB RAM bị kill sau khi đã ghép xong tiếng, nên mặc định tắt. Khi bật, chỉ chạy với file tối đa 64 MB và còn ít nhất 1 GB RAM trống, làm trên bản sao, lỗi thì giữ nguyên file đã có tiếng |

## Preset, benchmark và nút log
| Cài đặt | Tác dụng |
|---|---|
| Preset + **Apply selected preset** | Low-end phone / Balanced / High-end / Max quality / **Heavy-level-safe**. Preset chỉ đổi những cài đặt nó liệt kê. Heavy-level-safe (level Impossible-list như Open Window): hàng đợi 2 khung, trần 96 MB, 2 luồng scaler, `veryfast`, scaler nhanh, để encoder nhỏ gọn và game giữ được RAM và CPU. Mở lại cửa sổ để thấy giá trị mới |
| **Copy settings as JSON** / **Paste settings from JSON** | Sao lưu hoặc chia sẻ cài đặt dạng văn bản (`{"queue-frames": 2, ...}`). Văn bản dán vào có lỗi (cài đặt lạ, sai kiểu giá trị) thì không đổi gì cả |
| **Run benchmark** | Mã hóa 120 khung 1080p giả với cài đặt hiện tại ở nền và báo số khung/giây. Chỉ đo encoder, không đo game. Bị từ chối khi đang render. Trên 300 fps nó hơi khoe khoang |
| **Open log folder** / **Copy last log** | Desktop mở thư mục. Copy đưa 200 dòng cuối của log render mới nhất vào clipboard (trên Android, nơi không mở được thư mục, nút đầu cũng làm vậy) |

## Log
| Setting | Mặc định | Tác dụng |
|---|---|---|
| Render log | Bật | Một file log mỗi lần render |
| Render logs to keep | 20 | Số file giữ lại |
| Copy other mods' log lines | Recorder mods + warnings | Echo/Eclipse: mọi dòng; mod khác: chỉ cảnh báo và lỗi. `All mods`: tất cả (rất dài). `Off`: chỉ log của mod này |
| **Verbose FFmpeg log** 🔴 | Tắt | Thêm log chi tiết của FFmpeg. Làm render chậm và log rất lớn; chỉ bật khi săn lỗi |

## Chỉnh cho máy yếu (Galaxy A52s, Tab A9...)
1. Để mọi thứ ở **Auto** trước. Mod tự chọn profile và giới hạn RAM.
2. Vẫn crash: đặt `Device profile = Low-end phone`, `Frame queue = 1`, hoặc `Encode on a worker thread = Off`.
3. Render chậm: mở log, xem dòng `Render profile`. `RENDER-BOUND` = game tự vẽ chậm (đổi encoder không giúp); `ENCODER-BOUND` = encoder là nút cổ chai (preset nhanh hơn, giảm độ phân giải/bitrate).
4. Âm thanh lệch đều một khoảng: dùng `Audio offset`.
