# sourced by run_tests.sh: the Geode glue (main.cpp, session.cpp, vtable.cpp, settings_ui.cpp) against a mock Geode, through the vtable and the settings events
echo "== glue: main.cpp + session.cpp + vtable.cpp + settings_ui.cpp (mock Geode, real Recorder/AudioMixer)"
$CXX -DFFMPEG_WATCHDOG_SECONDS=1 -DFFMPEG_FINALCHECK_SECONDS=1 -DFFMPEG_BENCH_W=640 -DFFMPEG_BENCH_H=360 -DFFMPEG_BENCH_FRAMES=30 src/main.cpp src/session.cpp src/vtable.cpp src/settings_ui.cpp src/benchmark.cpp src/recorder.cpp src/audio_mixer.cpp src/mp4_describe.cpp test/e2e_main.cpp -o $W/e2e $LIBS || { echo "FAIL the glue tests do not build"; exit 1; }
export MOCK_SAVE_DIR=$W/e/logs
e2e() { # scenario -> prints the render log; result in $W/res. Extra settings: MOCK_<KEY>=value in the environment
  rm -rf $W/e && mkdir -p $W/e/logs
  $W/e2e "$1" $W/e $W/a48.raw $W/s16.wav > $W/res 2>&1 || { echo "FAIL e2e $1 crashed: $(grep -v '^\[' $W/res | head -3)"; fails=$((fails+1)); return 1; }
  cat $W/e/logs/render-logs/render-*.log 2>/dev/null || true
}
must() { grep -q -- "$2" <<<"$LOG" && return 0; echo "FAIL e2e $1: log lacks '$2'"; fails=$((fails+1)); return 1; }
mustnot() { ! grep -q -- "$2" <<<"$LOG" && return 0; echo "FAIL e2e $1: log wrongly has '$2'"; fails=$((fails+1)); return 1; }
nlogs() { ls $W/e/logs/render-logs/render-*.log 2>/dev/null | wc -l; }

LOG=$(e2e raw); grep -q "mix=ok" $W/res || { echo "FAIL e2e raw result"; fails=$((fails+1)); }
{ must raw "===== INFO DEVICE ====="; must raw "cpu cores"; must raw "Geode loader *= v6.0.0"; must raw "-- settings of this mod --"; must raw "profile = Auto"; must raw "queue-frames = 0   (advanced)"
  must raw "-- mods loaded --"; must raw "decks.echo v2.3.0-beta.1"; must raw "===== RENDER LOG ====="
  must raw "initRecorder: codec='libx264' 320x240 @30fps"; must raw "Device: .* cores, RAM"; must raw "Settings resolved: profile=.* async=on queue=.* frame(s)"; must raw "Recorder ready: encoder=libx264"
  must raw "input format rgb0 -> encoder format yuv420p"; must raw "colour: BT.601 matrix, tagged"; must raw "flip: in the scaler"; must raw "Pipeline: queue of"
  must raw "first frame: 307200 bytes"; must raw "stopRecorder: 45 frames written"; must raw "Recorder stopped: 45 frames encoded"; must raw "Render profile (per frame): game/render"; must raw "RENDER-BOUND\|ENCODER-BOUND"
  must raw "track 1: video avc1"; must raw "mixVideoRaw: 72000 stereo frames"; must raw "sample rate taken as 48000 Hz"; must raw "sound map: first sound above"; must raw "AudioSpecificConfig=[0-9a-f]\\{4\\}"
  must raw "\\[ffmpeg\\] .*libx264"; must raw "\\[decks.echo WARN\\] Rendering (audio capture check)"; must raw "\\[some.other-mod WARN\\] other mod warning"; must raw "END: OK: the output has a working audio track"
  mustnot raw "unrelated chatter"; mustnot raw "WATCHDOG"; mustnot raw "AudioSpecificConfig=MISSING"; mustnot raw "createRecorder()"; } || true
[ $(grep -n "INFO DEVICE" <<<"$LOG" | head -1 | cut -d: -f1) -lt $(grep -n "RENDER LOG" <<<"$LOG" | head -1 | cut -d: -f1) ] || { echo "FAIL e2e raw: section order"; fails=$((fails+1)); }
[ ! -e $W/e/logs/render-logs/.render-in-progress ] || { echo "FAIL e2e raw: marker left behind"; fails=$((fails+1)); }
run $T audio $W/e/final.mp4 45 1.5 && echo "OK e2e raw: log complete, output verified, no crash marker left"

LOG=$(e2e finalcheck-moved); { must finalcheck-ok "FINAL CHECK: OK: .* has the audio track"; mustnot finalcheck-ok "PROBLEM"; } && echo "OK e2e final check: the recorder moved the mixed file, all fine, no alarm"
LOG=$(e2e finalcheck-stale); grep -q "FINAL CHECK: PROBLEM: the sound is in .*final.mp4, but .*vid.mp4 has NO audio track" <<<"$LOG" && grep -q "toast='FFmpeg API: PROBLEM: the sound is in" $W/res && echo "OK e2e final check: sound left in the part file is reported in the log and on screen" || { echo "FAIL e2e final check stale: $(tail -3 $W/res)"; fails=$((fails+1)); }
LOG=$(e2e wav); grep -q "mix=ok" $W/res || { echo "FAIL e2e wav result: $(tail -1 $W/res)"; fails=$((fails+1)); }
{ must wav "mixVideoAudio(video="; must wav "audio file: .*s16.wav"; must wav "vid.audio.wav (1 bytes)"; must wav "mixVideoAudio: audio 1.5.*vs video 1.5"; must wav "END: OK"; } || true
run $T audio $W/e/final.mp4 45 1.5 && echo "OK e2e wav: 48 kHz WAV mixed"

LOG=$(e2e silent); must silent "SILENT (capture produced only zeros)"; must silent "END: NOTE: muxing worked but the captured audio was silent" && echo "OK e2e silent capture is called out"
LOG=$(e2e fail);   grep -q "Could not open output file" $W/res && must fail "mixVideoRaw FAILED after" && must fail "END: MUX FAILED" && echo "OK e2e mux failure is logged and passed on"
grep -q "toast='FFmpeg API: the sound could not be added" $W/res && echo "OK e2e a failed mux shows a toast (the sound is never lost silently)" || { echo "FAIL e2e fail toast: $(tail -1 $W/res)"; fails=$((fails+1)); }
LOG=$(e2e two); grep -q "two done" $W/res && must two "stopRecorder: 20 frames written" && must two "stopRecorder: 10 frames written" && echo "OK e2e two recorders at once keep their own frame counts" || { echo "FAIL e2e two recorders"; fails=$((fails+1)); }
LOG=$(e2e nomix);  must nomix "WATCHDOG: 1 s after stopRecorder" && must nomix "has not handed any audio" && mustnot nomix "track 2: audio" && echo "OK e2e watchdog fires when no audio is handed over"
[ ! -e $W/e/logs/render-logs/.render-in-progress ] && echo "OK e2e a finished video-only render leaves no crash marker" || { echo "FAIL e2e marker after nomix"; fails=$((fails+1)); }
LOG=$(e2e double); grep -q "second init: ok" $W/res && must double "stopRecorder: 45 frames" && echo "OK e2e second init finishes the first file"
e2e nodelete-stop >/dev/null; run python3 -c "import av,sys; c=av.open('$W/e/vid.mp4'); n=sum(1 for _ in c.decode(video=0)); sys.exit(0 if n>=40 else 1)" && echo "OK e2e delete without stop still finishes a playable file"
$W/e2e badversion $W/e x x | grep -q "send=0 createRecorder=(nil)" && echo "OK e2e other VTABLE_VERSION is not served" || { echo "FAIL e2e badversion"; fails=$((fails+1)); }
rm -rf $W/e/logs; e2e probe >/dev/null; [ "$(nlogs)" = 0 ] && echo "OK e2e a probe recorder (created, never initialised) leaves no log" || { echo "FAIL e2e probe log ($(nlogs))"; fails=$((fails+1)); }
LOG=$(e2e hwfallback); must hwfallback "NOTE: the requested encoder 'libx264' could not start" && grep -q "mix=ok" $W/res && run $T audio $W/e/final.mp4 45 1.5 && echo "OK e2e unavailable hardware device: render continues with the fallback"

echo "== glue: mod id (Echo, XdBot and Eclipse look for eclipse.ffmpeg-api)"
out=$(MOCK_LOG_STDERR=1 $W/e2e badversion $W/e x x 2>&1)
grep -q "FFmpeg API Extended v2.4.0 is up: recorder mods find it as eclipse.ffmpeg-api" <<<"$out" && ! grep -q "only look for" <<<"$out" && echo "OK id: the right id is announced, no warning" || { echo "FAIL id ok: $out"; fails=$((fails+1)); }
out=$(MOCK_MOD_ID=reborn.ffmpeg-api MOCK_LOG_STDERR=1 $W/e2e badversion $W/e x x 2>&1)
grep -q "runs as 'reborn.ffmpeg-api', but Echo, XdBot and Eclipse only look for 'eclipse.ffmpeg-api'" <<<"$out" && echo "OK id: a wrong id is called out at startup" || { echo "FAIL id warn: $out"; fails=$((fails+1)); }
echo "== glue: first-install toast"
export MOCK_SAVE_DIR=$W/w; rm -rf $W/w; mkdir -p $W/w
out=$($W/e2e welcome $W/e x x 2>&1); grep -q "toast='FFmpeg API Extended is ready" <<<"$out" && [ -e $W/w/saved-first-install-welcomed ] && echo "OK welcome: shown on the first start, flag saved" || { echo "FAIL welcome first: $out"; fails=$((fails+1)); }
out=$($W/e2e welcome $W/e x x 2>&1); grep -q "toast=''" <<<"$out" && echo "OK welcome: not shown again" || { echo "FAIL welcome again: $out"; fails=$((fails+1)); }
echo "== glue: crash trace, settings, other mods' logs"
export MOCK_SAVE_DIR=$W/c; rm -rf $W/c; mkdir -p $W/c $W/cc
code=0; $W/e2e crashmid $W/cc $W/a48.raw $W/s16.wav >/dev/null 2>&1 || code=$?
[ $code = 1 ] && [ -e $W/c/render-logs/.render-in-progress ] && echo "OK e2e crash mid-render leaves the marker" || { echo "FAIL e2e crash marker (exit $code)"; fails=$((fails+1)); }
oldlog=$(ls $W/c/render-logs/render-*.log | head -1)
$W/e2e badversion $W/cc x x >/dev/null 2>&1   # the next start of the game
grep -q "did NOT finish normally" $oldlog && [ ! -e $W/c/render-logs/.render-in-progress ] && grep -q "progress\|first frame" $oldlog && echo "OK e2e next start flags the interrupted render in its log and in the Geode log" || { echo "FAIL e2e crash report"; fails=$((fails+1)); }
export MOCK_SAVE_DIR=$W/e/logs
LOG=$(MOCK_PROFILE="Low-end phone" e2e raw); must profile "profile=low-end" && must profile "preset=ultrafast" && echo "OK e2e profile setting reaches the encoder"
LOG=$(MOCK_QUEUE_FRAMES=3 MOCK_ASYNC_ENCODE=On e2e raw); must queue "Pipeline: queue of 3 frame(s)" && echo "OK e2e manual queue size"
LOG=$(MOCK_ASYNC_ENCODE=Off e2e raw); must sync "encoding on the render thread" && grep -q "mix=ok" $W/res && echo "OK e2e async off"
LOG=$(MOCK_MIRROR_LOGS="All mods" e2e raw); must mirror-all "unrelated chatter" && echo "OK e2e mirror: all mods"
LOG=$(MOCK_MIRROR_LOGS="Off" e2e raw); mustnot mirror-off "Rendering (audio capture check)" && mustnot mirror-off "other mod warning" && echo "OK e2e mirror: off"
LOG=$(e2e raw); a=$(grep -c "\[ffmpeg\]" <<<"$LOG"); LOG=$(MOCK_VERBOSE_FFMPEG_LOG=1 e2e raw); b=$(grep -c "\[ffmpeg\]" <<<"$LOG")
[ $b -gt $a ] && echo "OK e2e verbose FFmpeg log adds lines ($a -> $b)" || { echo "FAIL e2e verbose ($a -> $b)"; fails=$((fails+1)); }
MOCK_RENDER_LOG=0 e2e raw >/dev/null; [ "$(nlogs)" = 0 ] && grep -q "mix=ok" $W/res && echo "OK e2e render log can be switched off (render still works)" || { echo "FAIL e2e log off"; fails=$((fails+1)); }
MOCK_AUDIO_BITRATE=64 e2e raw >/dev/null; a=$(stat -c %s $W/e/final.mp4); MOCK_AUDIO_BITRATE=320 e2e raw >/dev/null; b=$(stat -c %s $W/e/final.mp4)
[ $b -gt $((a+2000)) ] && echo "OK e2e audio bitrate setting changes the output ($a -> $b bytes)" || { echo "FAIL e2e bitrate ($a -> $b)"; fails=$((fails+1)); }
MOCK_AUDIO_OFFSET_MS=200 e2e raw >/dev/null; run $T lead $W/e/final.mp4 0.2 && echo "OK e2e audio offset setting reaches the mixer"
for i in $(seq 1 12); do MOCK_LOG_KEEP=5 MOCK_SAVE_DIR=$W/k $W/e2e double $W/e $W/a48.raw $W/s16.wav >/dev/null 2>&1; done
[ $(ls $W/k/render-logs/render-*.log | wc -l) -le 5 ] && echo "OK e2e log-keep setting prunes old logs ($(ls $W/k/render-logs/render-*.log | wc -l) kept)" || { echo "FAIL log-keep"; fails=$((fails+1)); }
out=$($W/e2e ui $W/e x x 2>&1); uicode=$?
[ $uicode = 0 ] && grep -q "rows: advanced int red=1, advanced bool red=1, normal row untouched=1" <<<"$out" && grep -q "after an edit: red again=1" <<<"$out" && echo "OK ui: advanced rows are painted red a frame after they are built, normal rows are left alone" || { echo "FAIL ui red (exit $uicode): $out"; fails=$((fails+1)); }
grep -q "other button handled=0 reset handled=1 offset=0 renderlog=1 profile=Auto queue=0 toast='FFmpeg API Extended: all settings reset" <<<"$out" && echo "OK ui: the reset button restores every default and tells the user" || { echo "FAIL ui reset: $out"; fails=$((fails+1)); }

echo "== glue: log buttons"
mkdir -p $W/lg; out=$(MOCK_SAVE_DIR=$W/lg $W/e2e logs $W/lg x x 2>&1)
grep -q "unknown button handled=0" <<<"$out" && grep -q "no log yet: toast='FFmpeg API Extended: no render log yet" <<<"$out" && echo "OK log buttons: unknown button ignored, no log = a clear toast" || { echo "FAIL log buttons (no log): $out"; fails=$((fails+1)); }
grep -q "copied: toast='FFmpeg API Extended: end of render-20260101-000000-001.log copied to the clipboard' clipboard_has_end=1 clipboard_has_start=0 clipboard_head='FFmpeg API Extended log: '" <<<"$out" && echo "OK log buttons: the end of the newest log is copied" || { echo "FAIL log buttons (copy): $out"; fails=$((fails+1)); }
grep -q "desktop: folder=render-logs clipboard_empty=1" <<<"$out" && echo "OK log buttons: desktop opens the folder, nothing copied" || { echo "FAIL log buttons (open): $out"; fails=$((fails+1)); }
rm -rf $W/lg2; mkdir -p $W/lg2/render-logs; cp $W/lg/render-logs/*.log $W/lg2/render-logs/
out=$(MOCK_NO_OPEN_FOLDER=1 MOCK_SAVE_DIR=$W/lg2 $W/e2e logs $W/lg2 x x 2>&1)
grep -q "desktop: folder= clipboard_empty=0" <<<"$out" && echo "OK log buttons: where no folder can be opened (Android) the log text goes to the clipboard" || { echo "FAIL log buttons (android): $out"; fails=$((fails+1)); }

echo "== glue: presets and settings JSON"
out=$(MOCK_PRESET=Heavy-level-safe MOCK_SAVE_DIR=$W/lg $W/e2e presets $W/lg x x 2>&1)
grep -q "applied: queue=2 mem=96 profile=Low-end phone async=On keep=30 offset=0 toast='FFmpeg API Extended: preset 'Heavy-level-safe' applied (15 settings)" <<<"$out" && echo "OK presets: Heavy-level-safe is applied, settings it does not list stay" || { echo "FAIL presets apply: $out"; fails=$((fails+1)); }
grep -q "export: has_offset=1 has_queue=1 toast='FFmpeg API Extended: all settings copied" <<<"$out" && echo "OK presets: all settings are exported as JSON" || { echo "FAIL presets export: $out"; fails=$((fails+1)); }
grep -q "bad import: queue=7 toast='FFmpeg API Extended: nothing applied: unknown setting \"no-such-setting\"'" <<<"$out" && grep -q "garbage import: queue=7 toast='FFmpeg API Extended: nothing applied: not a JSON object'" <<<"$out" && echo "OK presets: a pasted text with any mistake changes nothing" || { echo "FAIL presets bad import: $out"; fails=$((fails+1)); }
grep -q "good import: queue=2 offset=120 toast='FFmpeg API Extended: 21 settings applied" <<<"$out" && grep -q "unknown button handled=0" <<<"$out" && echo "OK presets: an export can be pasted back" || { echo "FAIL presets good import: $out"; fails=$((fails+1)); }

echo "== glue: benchmark button"
rm -rf $W/bn; mkdir -p $W/bn; out=$(MOCK_SAVE_DIR=$W/bn $W/e2e bench $W/bn x x 2>&1)
grep -q "unknown button handled=0" <<<"$out" && grep -q "during a render: toast='FFmpeg API Extended: benchmark refused: a render is in progress'" <<<"$out" && echo "OK benchmark: refused while a render is in progress" || { echo "FAIL benchmark guard: $out"; fails=$((fails+1)); }
grep -q "again: toast='FFmpeg API Extended: benchmark is already running'" <<<"$out" && echo "OK benchmark: a second press while it runs is refused" || { echo "FAIL benchmark twice: $out"; fails=$((fails+1)); }
grep -q "result: toast='FFmpeg API Extended: benchmark: [0-9]* frames/s (30 frames in" <<<"$out" && grep -q "leftover_file=0" <<<"$out" && echo "OK benchmark: result as a toast, temporary file deleted" || { echo "FAIL benchmark result: $out"; fails=$((fails+1)); }
