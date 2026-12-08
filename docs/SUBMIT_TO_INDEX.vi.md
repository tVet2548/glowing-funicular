# Đăng lên Geode Index (Geode Store)

## Trước khi đăng: ba việc bắt buộc phải làm đúng
1. **id và tác giả.** Hiện mod dùng id của Eclipse (`eclipse.ffmpeg-api`) để Echo/XdBot nhận ra, nên chưa đăng được như vậy. Index yêu cầu id dạng `<tên-bạn>.<tên-mod>`. Bạn không thể đăng dưới id `eclipse.ffmpeg-api`, đó là mod của Eclipse Team. Chạy `scripts/set-mod-id.py <tên-bạn>` (nó cũng thêm `incompatibilities` với bản gốc). Hệ quả: mod nào **bắt buộc** (required) phụ thuộc vào `eclipse.ffmpeg-api` sẽ không nhận mod này; các mod dùng `FetchVTableEvent` (Echo, Eclipse) thì chạy bình thường.
2. **Giấy phép.** Bản dựng chứa FFmpeg + libx264 nên cả mod là **GPL-2.0-or-later**: repo công khai, ghi giấy phép (`LICENSE`), giữ `THIRD_PARTY.md`. Các file `include/*.hpp` là header API công khai của FFmpeg API gốc được giữ nguyên để tương thích; mã `src/` là bản viết lại. **Hãy kiểm tra giấy phép của repo `EclipseMenu/ffmpeg-api` và hỏi Eclipse Team** (Discord của họ ghi ở mod gốc) trước khi công khai. Cách đúng nhất là gửi các sửa lỗi lên repo của họ.
3. **Repo công khai** và thêm vào `mod.json`: `"links": { "source": "https://github.com/<bạn>/<repo>" }` (và tùy chọn `"community"`).

## Các bước
1. Build xong có file `.geode` (xem `docs/BUILD.md`), thử trên máy thật: render có hình, có tiếng, xem log `END: OK`.
2. Tạo GitHub **Release** (tag trùng version trong `mod.json`, ví dụ `v2.1.0`) và đính kèm file `.geode`.
3. Dùng Geode CLI:
```bash
geode index login                                   # đăng nhập GitHub
geode index mods create <link-tải-trực-tiếp-file-.geode-của-release>
geode index mods pending                            # xem trạng thái chờ duyệt
```
   Bản sau: `geode index mods update <link-tải-.geode-mới>`. `geode index mods published` liệt kê mod đã duyệt.
4. Đội Geode xem xét trước khi mod xuất hiện trong cửa hàng; làm theo phản hồi của họ.
5. Mỗi lần phát hành: tăng `version` trong `mod.json` + thêm mục ở `changelog.md`.

*Ghi chú: các lệnh trên lấy từ mã nguồn Geode CLI; mình không đọc được trang quy định của index nên hãy đối chiếu thêm với tài liệu Geode trước khi nộp.*
