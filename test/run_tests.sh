#!/usr/bin/env bash
# PC tests: library code (config logic, Recorder, AudioMixer) and Geode glue (main.cpp + settings_ui.cpp against a mock Geode),
# run against real FFmpeg libraries built by scripts/build-ffmpeg.sh (FF_MINIMAL=1 gives a quick set). Needs g++, ffmpeg (to
# make test inputs), python3 with `av` and `numpy`, libfmt-dev.   usage: [SANITIZE=thread|address,undefined] test/run_tests.sh [platform-dir, default linux]
set -uo pipefail   # no -e: run() counts failures so one red test never hides the rest
cd "$(dirname "$0")/.."
FF=third_party/ffmpeg/${1:-linux}
[ -f $FF/link-libs.txt ] || { echo "build FFmpeg first: FF_MINIMAL=1 X264_SYSTEM=1 scripts/build-ffmpeg.sh linux"; exit 1; }
W=$(mktemp -d); trap 'rm -rf $W' EXIT
CXX="g++ -std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter -Itest/mock -Iinclude -Isrc -I$FF/include -DFFMPEG_API_EXPORTING"
[ -n "${SANITIZE:-}" ] && CXX="$CXX -g -fsanitize=$SANITIZE -fno-sanitize-recover=all"
LIBS="$(cat $FF/link-libs.txt) -lfmt"
T="python3 test/verify.py"
fails=0; run() { local out; out=$("$@" 2>&1) || { echo "$out" | grep -E "FAIL" || echo "FAIL (no output) $*"; fails=$((fails+1)); return 1; }; { echo "$out" | grep -E "^(OK|PASS)" || true; }; }

echo "== project"; run python3 test/check_settings.py; run python3 test/check_project.py
$CXX src/recorder.cpp src/audio_mixer.cpp src/mp4_describe.cpp src/benchmark.cpp test/lib_tests.cpp -o $W/lib $LIBS || { echo "FAIL the library tests do not build"; exit 1; }
echo "== library: configuration logic"; run $W/lib config; run $W/lib logtools $W; run $W/lib presets; run $W/lib soundmap; run $W/lib bench $W
echo "== library: codecs and error paths"; run $W/lib codecs; run $W/lib errors $W

echo "== library: recorder output (320x240, 45 frames)"
run $W/lib record libx264 1 - 0 $W/flip.mp4;   run $T video $W/flip.mp4 bottom 45
run $W/lib record libx264 0 - 0 $W/noflip.mp4; run $T video $W/noflip.mp4 top 45
run $W/lib record libx264 1 "all=bt709:iall=bt601-6-625" 0 $W/cs.mp4; run $T video $W/cs.mp4 bottom 45   # caller's colorspace filter + flip together
run $W/lib record mpeg4 1 - 0 $W/m4.mp4;       run $T video $W/m4.mp4 bottom 45
echo "== library: the faster pipeline gives the same picture"
run $W/lib record libx264 1 - 0 $W/sync.mp4 async=2;               run $T same $W/flip.mp4 $W/sync.mp4          # worker thread vs render thread
run $W/lib record libx264 1 - 0 $W/q1.mp4 async=1 queue=1;         run $T same $W/flip.mp4 $W/q1.mp4            # queue of one frame
run $W/lib record libx264 1 - 0 $W/thr.mp4 threads=4 quality=3;    run $T video $W/thr.mp4 bottom 45            # sws threads + negative strides
run $W/lib record libx264 1 - 0 $W/fast.mp4 quality=1 preset=ultrafast; run $T video $W/fast.mp4 bottom 45
run $W/lib record libx264 1 - 0 $W/many.mp4 queue=2 frames=400;    run $T video $W/many.mp4 bottom 400          # ordering/deadlock stress
echo "== library: what XdBot does (RGB24 frames, colorspace text with its filter name in front)"
run $W/lib record libx264 1 - 0 $W/rgb24.mp4 pix=rgb24;                                  run $T video $W/rgb24.mp4 bottom 45
run $W/lib record libx264 1 "colorspace=all=bt709:iall=bt601-6-625" 0 $W/xd.mp4 pix=rgb24; run $T video $W/xd.mp4 bottom 45
echo "== library: colour"
run $W/lib record libx264 1 - 0 $W/hd.mp4 size=1280x720 frames=5;               run $T tags $W/hd.mp4 bt709;  run $T luma $W/hd.mp4 2 717 173 7   # green marker: Y 173 with BT.709
run $W/lib record libx264 1 - 0 $W/hd601.mp4 size=1280x720 frames=5 matrix=1;    run $T tags $W/hd601.mp4 smpte170m; run $T luma $W/hd601.mp4 2 717 145 7
run $W/lib record libx264 1 - 0 $W/sd.mp4 frames=5;                              run $T tags $W/sd.mp4 smpte170m
run $W/lib record libx264 1 "all=bt709:iall=bt601-6-625" 0 $W/own.mp4 size=1280x720 frames=5; run $T tags $W/own.mp4 none   # the caller manages colour: untouched
echo "== library: a 1080p stream does not stall"
run timeout 180 $W/lib record libx264 1 - 0 $W/fhd.mp4 size=1920x1080 frames=60 queue=4; run $T video $W/fhd.mp4 bottom 60

echo "== library: audio mux (video is 45 frames = 1.5 s)"
mk() { ffmpeg -v error -y -f lavfi -i "sine=f=440:r=$2:d=$3" -ac ${4:-2} ${@:5} "$1"; }
mk $W/a44.raw 44100 1.5 2 -f f32le;  mk $W/a48.raw 48000 1.5 2 -f f32le;  mk $W/a96.raw 96000 1.5 2 -f f32le
ffmpeg -v error -y -f lavfi -i "sine=f=440:r=44100:d=1.5" -af volume=6 -ac 2 -f f32le $W/loud.raw          # far above full scale
for t in "a44.raw" "a48.raw" "a96.raw" "loud.raw"; do run $W/lib mixraw $W/flip.mp4 $W/$t $W/o.mp4; run $T audio $W/o.mp4 45 1.5; done
mk $W/s16.wav 48000 1.5 2 -c:a pcm_s16le; mk $W/f32m.wav 48000 1.5 1 -c:a pcm_f32le; mk $W/s24.wav 44100 1.5 2 -c:a pcm_s24le
mk $W/a.mp3 44100 1.5 2 -c:a libmp3lame; mk $W/a.flac 48000 1.5 2 -c:a flac; mk $W/a.m4a 44100 1.5 2 -c:a aac
for f in s16.wav f32m.wav s24.wav a.mp3 a.flac a.m4a; do run $W/lib mixfile $W/flip.mp4 $W/$f $W/o.mp4; run $T audio $W/o.mp4 45 1.5; done
mk $W/drift.wav 48000 1.6 2 -c:a pcm_s16le;  run $W/lib mixfile $W/flip.mp4 $W/drift.wav $W/o.mp4; run $T audio $W/o.mp4 45 1.5      # 6.7% longer: not stretched (beyond 120 ms), cut where the video ends
run $W/lib mixfile $W/flip.mp4 $W/drift.wav $W/o.mp4 stretch=5;  run $T audio $W/o.mp4 45 1.5                                    # limit lowered: still cut, never stretched
mk $W/long.wav 48000 4.0 2 -c:a pcm_s16le;   run $W/lib mixfile $W/flip.mp4 $W/long.wav $W/o.mp4;  run $T audio $W/o.mp4 45 1.5   # 2.7x longer: not stretched, cut where the video ends
run $W/lib mixfile $W/flip.mp4 $W/long.wav $W/o.mp4 trim=0;     run $T audio $W/o.mp4 45 4.0                                     # trimming off: all of it is kept
mk $W/song.mp3 44100 5.0 2 -c:a libmp3lame;  run $W/lib mixfile $W/flip.mp4 $W/song.mp3 $W/o.mp4;  run $T audio $W/o.mp4 45 1.5   # a whole song on a short render
echo "== library: audio sync settings"
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/o.mp4;               run $T lead $W/o.mp4 0.0
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/o.mp4 offset=200;    run $T audio $W/o.mp4 45 1.5; run $T lead $W/o.mp4 0.2       # delayed, same length
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/o.mp4 offset=-200;   run $T audio $W/o.mp4 45 1.5; run $T lead $W/o.mp4 0.0       # advanced, same length
run $W/lib mixraw $W/flip.mp4 $W/a96.raw $W/o.mp4 fit=0 trim=0; run $T audio $W/o.mp4 45 3.265                         # speed never changed, nothing cut
run $W/lib mixraw $W/flip.mp4 $W/a96.raw $W/o.mp4 fit=0;        run $T audio $W/o.mp4 45 1.5                                     # speed never changed, cut where the video ends
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/lo.mp4 bitrate=64;   run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/hi.mp4 bitrate=320
[ $(stat -c %s $W/hi.mp4) -gt $(( $(stat -c %s $W/lo.mp4) + 2000 )) ] && echo "OK audio bitrate setting changes the output" || { echo "FAIL audio bitrate"; fails=$((fails+1)); }
mkc() { python3 test/mkclicks.py "$@"; }
echo "== library: +faststart (optional, off by default, works on a copy)"
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/nofs.mp4;               run $T atoms $W/nofs.mp4 back
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/fs.mp4 faststart=1;     run $T atoms $W/fs.mp4 front; run $T audio $W/fs.mp4 45 1.5; run $T video $W/fs.mp4 bottom 45; run $T lead $W/fs.mp4 0.0
run $W/lib mixfile $W/flip.mp4 $W/s16.wav $W/fsf.mp4 faststart=1;   run $T atoms $W/fsf.mp4 front
ls $W/fs.mp4.faststart.tmp >/dev/null 2>&1 && { echo "FAIL faststart left its temporary file"; fails=$((fails+1)); } || echo "OK faststart: no temporary file left"
mkdir -p $W/blocked.mp4.faststart.tmp/x                                  # the copy cannot be created: the finished file must survive
run $W/lib mixraw $W/flip.mp4 $W/a44.raw $W/blocked.mp4 faststart=1;    run $T atoms $W/blocked.mp4 back; run $T audio $W/blocked.mp4 45 1.5
mkc $W/c48.raw 12 48000 raw; run $W/lib record libx264 1 - 0 $W/v12f.mp4 frames=360 preset=ultrafast
run $W/lib mixraw $W/v12f.mp4 $W/c48.raw $W/fs12.mp4 faststart=1;       run $T atoms $W/fs12.mp4 front; run $T clicks $W/fs12.mp4 12 0.15   # the copy keeps the sync
echo "== library: sync stays bounded on heavy levels (clicks every second, video is 12 s)"
run $W/lib record libx264 1 - 0 $W/v12.mp4 frames=360 preset=ultrafast; run $T duration $W/v12.mp4 12.0 0.04
mkc $W/c48.raw 12 48000 raw;        run $W/lib mixraw $W/v12.mp4 $W/c48.raw $W/o.mp4;      run $T clicks $W/o.mp4 12 0.15; run $T audio $W/o.mp4 360 12.0
mkc $W/c48d.raw 12.05 48000 raw;    run $W/lib mixraw $W/v12.mp4 $W/c48d.raw $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15; run $T audio $W/o.mp4 360 12.0   # 50 ms over: absorbed
mkc $W/c48l.raw 12.6 48000 raw;     run $W/lib mixraw $W/v12.mp4 $W/c48l.raw $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15   # 5% over: no pitch change, tail cut
mkc $W/c48x.raw 14.4 48000 raw;     run $W/lib mixraw $W/v12.mp4 $W/c48x.raw $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15   # 20% over
mkc $W/c48s.raw 11.5 48000 raw;     run $W/lib mixraw $W/v12.mp4 $W/c48s.raw $W/o.mp4 learned=48000; run $T clicks $W/o.mp4 11 0.15; run $T audio $W/o.mp4 360 12.0   # 4% short: padded with silence
mkc $W/w12.wav 12.6 48000 wav;      run $W/lib mixfile $W/v12.mp4 $W/w12.wav $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15   # a song 5% longer than the level (the XdBot case)
mkc $W/w13.wav 13.2 48000 wav;      run $W/lib mixfile $W/v12.mp4 $W/w13.wav $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15   # 10% longer
mkc $W/w11.wav 11.4 48000 wav;      run $W/lib mixfile $W/v12.mp4 $W/w11.wav $W/o.mp4;     run $T clicks $W/o.mp4 11 0.15; run $T audio $W/o.mp4 360 12.0
mkc $W/w12d.wav 12.05 48000 wav;    run $W/lib mixfile $W/v12.mp4 $W/w12d.wav $W/o.mp4;    run $T clicks $W/o.mp4 12 0.15; run $T audio $W/o.mp4 360 12.0
mkc $W/w30.wav 30 44100 wav;        run $W/lib mixfile $W/v12.mp4 $W/w30.wav $W/o.mp4;     run $T clicks $W/o.mp4 12 0.15; run $T audio $W/o.mp4 360 12.0
echo "== library: audio offset beyond 2 s (a slow device starts the music 10 s late)"
run $W/lib mixraw $W/v12.mp4 $W/c48.raw $W/o.mp4 offset=-5000;  run $T clicks $W/o.mp4 7 0.15 0;  run $T audio $W/o.mp4 360 12.0   # music 5 s early: its first 5 s dropped, clicks 5..11 now at 0..6
run $W/lib mixraw $W/v12.mp4 $W/c48.raw $W/o.mp4 offset=10000;  run $T clicks $W/o.mp4 2 0.15 10; run $T audio $W/o.mp4 360 12.0   # delayed 10 s: clicks 0,1 now at 10,11
run $W/lib mixraw $W/v12.mp4 $W/c48.raw $W/o.mp4 offset=-30000; run $T audio $W/o.mp4 360 12.0 -200                                   # more than the whole file: silence, still the video's length
echo "== library: a slow encoder never costs a frame (queue of 1, full queue blocks the render thread)"
run timeout 300 $W/lib record libx264 1 - 0 $W/slow.mp4 size=960x540 frames=90 queue=1 async=1 preset=slower; run $T video $W/slow.mp4 bottom 90; run $T duration $W/slow.mp4 3.0 0.04
run $T duration $W/many.mp4 13.333 0.04

printf 'not audio' > $W/bad.wav; ! $W/lib mixfile $W/flip.mp4 $W/bad.wav $W/o.mp4 >/dev/null 2>&1 && echo "OK garbage audio file is refused" || { echo "FAIL garbage audio accepted"; fails=$((fails+1)); }

[ -f test/run_e2e.sh ] && source test/run_e2e.sh
echo; [ $fails -eq 0 ] && echo "ALL TESTS PASSED" || { echo "$fails FAILED"; exit 1; }
