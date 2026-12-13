#!/usr/bin/env bash
# emulator-smoke.sh APK: install the APK on the running emulator or device (adb), start its activity, and wait up to
# 90 s for the log to show the build line, the shell's start line and 240 frames of the frame loop; then background
# and foreground it once (the lifecycle lines). Prints the app's log lines. Exit 1 when any is missing.
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
set -uo pipefail
apk=${1:?APK}
pkg=io.github.not_solid.piconet
adb install -r "$apk" || exit 1
adb logcat -c
# the app's lines streamed into a file from the start (a dump of the ring afterwards lost a line once: the emulator's
# log is busy and liblog's buffer turns over)
lines=$(mktemp)
adb logcat -v brief SDL/APP:I piconet:E '*:S' > "$lines" &
streamer=$!
trap 'kill $streamer 2>/dev/null' EXIT
adb shell am start -n "$pkg/.PiconetActivity" || exit 1
ok=0
for _ in $(seq 1 90); do
  sleep 1
  if grep -q "frame loop: 240 frames" "$lines"; then ok=1; break; fi
done
adb shell input keyevent KEYCODE_HOME; sleep 3
adb shell am start -n "$pkg/.PiconetActivity"; sleep 5
sleep 2
log=$(cat "$lines")
echo "$log"
fail=0
for want in "arm64)\|x86-64-v3)" "Android" "start: shell: stand-in" "start: video:" "renderer: libaurora-present.so loaded, aurora_present_start found" "frame loop: 240 frames" \
            "lifecycle: background" "lifecycle: foreground"; do
  if echo "$log" | grep -q "$want"; then echo "emulator-smoke: seen: $want"; else echo "emulator-smoke: MISSING: $want"; fail=1; fi
done
if [ $ok = 0 ] || [ $fail = 1 ]; then
  echo "emulator-smoke: the frame loop did not reach 240 frames in 90 s, or a line is missing; the device's log about it:"
  adb logcat -d | grep -iE "piconet|SDL|AndroidRuntime|DEBUG|libmain|linker|FATAL" | tail -120
fi
exit $fail
