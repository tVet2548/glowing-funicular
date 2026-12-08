# Hướng dẫn build

Mod = repo này + thư viện FFmpeg/x264 tĩnh dựng sẵn cho từng nền tảng (`third_party/ffmpeg/<nền tảng>/`, do `scripts/build-ffmpeg.sh` tạo, không nằm trong git). `cmake/ffmpeg.cmake` đọc `link-libs.txt` mà FFmpeg tự sinh nên danh sách thư viện không bao giờ phải ghi tay.

**English: [BUILD_GUIDE.md](BUILD_GUIDE.md)**

## A. GitHub Actions (khuyên dùng)
1. Tạo repo GitHub và đẩy thư mục này lên (giữ `.github/workflows/build.yml`).
2. Mở tab **Actions**; workflow chạy mỗi lần push hoặc bấm *Run workflow*: `tests` (PC) rồi `build` cho Windows, macOS, Android32, Android64, rồi `package`.
3. **Lần chạy đầu của mỗi nền tảng phải dựng FFmpeg + x264 nên rất lâu** (vài chục phút; Windows có thể hơn một giờ). Kết quả được cache theo hash của `scripts/build-ffmpeg.sh` và `versions.env`, các lần sau chỉ vài phút.
4. Một nền tảng lỗi không làm dừng các nền tảng khác (`fail-fast: false`). Job nào lỗi thì gửi dòng `error:` / `build-ffmpeg:` đầu tiên của job đó.
5. Artifact **Build Output** chứa file `.geode` đã gộp mọi nền tảng.

## B. Trên máy của bạn với Geode CLI
Cần Git, CMake và [Geode CLI](https://github.com/geode-sdk/cli/releases).
```bash
geode sdk install
geode sdk update 6.0.0       # đúng bản SDK ghi trong mod.json (nếu CLI hỏi: geode sdk install-binaries)

# 1) thư viện FFmpeg cho nền tảng (Android cần NDK, nasm, pkg-config; chạy trên Linux/macOS/WSL)
export ANDROID_NDK_ROOT=/đường/dẫn/ndk
scripts/build-ffmpeg.sh android64
scripts/build-ffmpeg.sh android32

# 2) mod
geode build -p android64 --ndk "$ANDROID_NDK_ROOT"
geode build -p android32 --ndk "$ANDROID_NDK_ROOT"
geode package merge build-android32/eclipse.ffmpeg-api.geode build-android64/eclipse.ffmpeg-api.geode   # kết quả ghi vào file đầu tiên
```
Windows: mở "x64 Native Tools Command Prompt for VS", cài MSYS2 (`pacman -S make nasm diffutils pkgconf git`), chạy `scripts/build-ffmpeg.sh windows` trong shell MSYS2 đã nạp môi trường MSVC (`msys2_shell.cmd -use-full-path -here`), rồi `geode build`.
macOS: `brew install nasm pkgconf`, `scripts/build-ffmpeg.sh macos`, `geode build`.

## Id của mod
`mod.json` dùng id `eclipse.ffmpeg-api`. Echo, XdBot và Eclipse tìm đúng id này, XdBot còn khai nó là phụ thuộc bắt buộc. Mod tự báo mình trong log Geode; nếu id khác thì ghi cảnh báo. `scripts/set-mod-id.py dropin` trả id về đúng, `scripts/set-mod-id.py <tên>` tạo bản `<tên>.ffmpeg-api` (khi đó các mod khác sẽ báo chưa cài FFmpeg API).

## Test trên PC
```bash
X264_SYSTEM=1 FF_MINIMAL=1 scripts/build-ffmpeg.sh linux   # FFmpeg 9.0.3 rút gọn, vài phút (cần nasm libx264-dev)
pip install av numpy                                       # và: ffmpeg, libfmt-dev, g++
test/run_tests.sh
```
Bộ test chạy mã thật (Recorder, AudioMixer, cấu hình, log, glue `main.cpp` + `settings_ui.cpp` trên Geode giả sao chép đúng thứ tự khởi tạo thật của các node settings) với FFmpeg 9.0.3 thật. Sanitizer: `SANITIZE=thread test/run_tests.sh`, `SANITIZE=address,undefined test/run_tests.sh`.

## Lỗi thường gặp
| Thông báo | Cách xử lý |
|---|---|
| `FFmpeg libraries for '<plat>' not found` | Chưa chạy `scripts/build-ffmpeg.sh <plat>` (hoặc cache CI còn trống) |
| `cannot fetch x264` | Máy không vào được `code.videolan.org` hay bản mirror GitHub; sửa `X264_REPO` trong `scripts/versions.env` |
| Windows: `link` sai | Script đổi tên `/usr/bin/link.exe` của MSYS2; chạy trong shell đã nạp MSVC |
| `static assertion failed` trong `recorder.cpp` | FFmpeg không phải 9.0.x: đồng bộ lại enum trong `render_settings.hpp` |
| Game crash khi bấm bánh răng | Bản cũ (trước v2.2.0): việc tô đỏ dòng settings chạm vào node khi nó còn đang được dựng |
