#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# appimage-run.sh NAME APPIMAGE FRAMES [VAR=VALUE ...] -- [program words]: an AppImage's player start (no test word: the
# program's own defaults) in xwrap88's private X server (its own Xvfb :88, never WSLg's display), by the runtime's
# extract-and-run in the run's own folder (no FUSE), muted (--mute), no GC HIDAPI, every folder of the player a throwaway
# one under RUNS/NAME (PICONET_DOCUMENTS/_LOCALAPPDATA, XDG_DATA_HOME/_CONFIG_HOME/_CACHE_HOME, HOME, TMPDIR), a private
# tmpfs over /var/tmp (Velopack's packages folder), no lobby (PICONET_NO_LOBBY=1), the updates' feed a local folder
# (PICONET_UPDATE_FEED: never the real one; the apply only logged), at most 170 s, under the house locks.
# HIDE="LIB.so.N ...": those libraries hidden (/dev/null bound over them in the run's namespace: the system's and the
# xwrap sysroot's). settings.json: discPath the extracted disc (DISC, the extracted GFZE01 of release-060). Into
# RUNS/NAME (RUNS: ~/projects/r070-linux-work/runs; a NAME is never reused): run.txt. Needs xwrap88.sh (XWRAP_DIR).
# SOUND (the same every time; the line "run: sound ..." in run.txt says which):
#   wslg   (default) SDL's own choice of driver, PulseAudio's server WSLg's (PULSE_SERVER=unix:/mnt/wslg/PulseServer set
#          inside the run: xwrap88 unsets PULSE_SERVER and gives the run a new XDG_RUNTIME_DIR, so without it libpulse
#          finds no server and SDL ends at ALSA's "Couldn't open audio device"); the game is --mute, gain 0
#   none   SDL's own choice with no sound server at all (a PC with no PipeWire or PulseAudio session)
#   dummy  SDL_AUDIODRIVER=dummy (no device)
T=${XWRAP_DIR:-$HOME/projects/platform/linuxwin-test}; RUNS=${RUNS:-$HOME/projects/r070-linux-work/runs}
N=$1; IMG=$2; F=$3; shift 3
O=$RUNS/$N; [ ! -e $O ] || { echo "run $N exists"; exit 1; }
E=(); while [ $# -gt 0 ] && [ "$1" != -- ]; do E+=("$1"); shift; done; [ "${1:-}" = -- ] && shift
mkdir -p $O/docs $O/local/config/piconet $O/xdg/data $O/xdg/config $O/xdg/cache $O/home $O/tmp $O/feed
cp -p "$IMG" $O/Piconet.AppImage
printf '{\n  "discPath": "%s"\n}\n' "${DISC:-/mnt/d/FZero/release-060/work/extracted/GFZE01}" > $O/local/config/piconet/settings.json
FEED=${FEED:-$O/feed}
SOUND=${SOUND:-wslg}; case $SOUND in
  wslg) [ -S /mnt/wslg/PulseServer ] || { echo "SOUND=wslg: no /mnt/wslg/PulseServer"; exit 1; }
        SND=(PULSE_SERVER=unix:/mnt/wslg/PulseServer);;
  none) SND=();; dummy) SND=(SDL_AUDIODRIVER=dummy);; *) echo "SOUND: wslg, none or dummy"; exit 2;; esac
echo "run: sound $SOUND (${SND[*]:-no server}; SDL_AUDIODRIVER unset unless dummy)" > $O/run.txt
start=$(date +%s)
timeout -k 5 170 flock -s ~/projects/mode-notes/game240.lock flock -s -o ~/projects/mode-notes/heavy.lock \
  env HIDE="${HIDE:-}" $T/xwrap88.sh bash -c 'mount -t tmpfs tmpfs /var/tmp || exit 93
    for n in $HIDE; do for d in /usr/lib/x86_64-linux-gnu "$XWRAP_SR/usr/lib/x86_64-linux-gnu"; do
      [ -e "$d/$n" ] && { mount --bind /dev/null "$d/$n" && echo "hidden: $d/$n" || exit 94; }; done; done
    cd "$0"; exec env "$@"' $O \
  -u SDL_AUDIODRIVER -u PULSE_SERVER "${SND[@]}" SDL_JOYSTICK_HIDAPI_GAMECUBE=0 PICONET_DOCUMENTS=$O/docs PICONET_LOCALAPPDATA=$O/local \
  XDG_DATA_HOME=$O/xdg/data XDG_CONFIG_HOME=$O/xdg/config XDG_CACHE_HOME=$O/xdg/cache HOME=$O/home TMPDIR=$O/tmp \
  APPIMAGE_EXTRACT_AND_RUN=1 PICONET_NO_LOBBY=1 PICONET_UPDATE_FEED=$FEED "${E[@]}" \
  $O/Piconet.AppImage --mute --frames $F "$@" >> $O/run.txt 2>&1
rc=$?; echo "exit $rc after $(( $(date +%s) - start )) s"
grep -a -E '^run: sound|Piconet 0|player.s start|^paths:|file types|updates:|the main page|lobby:|sound:|last resort|fatal|FATAL|STOP' $O/run.txt | head -40
