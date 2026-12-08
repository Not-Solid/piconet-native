#!/bin/bash
# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
# trace.sh: frame traces (fzr batch 5, harness D): one command to record, one to replay, one to compare.
#   trace.sh record NAME COPY [wincheck options...]   ONE hidden game through app/tools/wincheck.sh (--exact, the demo race, menu
#                                                     off) with Aurora's recorder before the real DLL: the trace of the run up
#                                                     to COPY + 2 and main memory at COPY. A GAME: the caller takes its slot.
#   trace.sh replay NAME RUN [NAME=VALUE ...]         trace NAME through aurora-present.dll with NO game (tracereplay.exe), the
#                                                     recorded environment with the given variables over it (the old path, AURORA_FZR=0, is
#                                                     gone): picture sums for every frame and a shot of the traced copy
#   trace.sh fold NAME [COPY [OUT]]                   the trace (at COPY: one of its memory images) folded to one file (gxfold.py: the frames before the window
#                                                     without their draws, WINDOW=3 frames whole): TRACE_D/corpus/OUT.ftrace;
#                                                     `replay OUT` takes it when t-OUT is not there
#   trace.sh corpus RUN [MOMENT...] [NAME=VALUE...]   the corpus (TRACE_D/corpus/CORPUS.txt) replayed through AUR with the
#                                                     variables given: a line a moment (the picture check against the old
#                                                     path's picture, the moment's "#box" lines = the known notes left out
#                                                     and counted) and PASS / FAIL; REUSE=1:
#                                                     check a RUN's pictures again without replaying
#   trace.sh refs RUN [MOMENT...] [NAME=VALUE...]     (nogxY, R1 part A: THE REFERENCES BECOME GONE'S) each moment's ON trace replayed
#                                                     TWICE (RUN-1, RUN-2) with the variables given; when both pictures of the copy are
#                                                     equal byte for byte (sums.csv at the copy), that picture and its sum become the
#                                                     moment's reference (CORPUS_DIR/NAME.ref.png, .ref.sum, .ref.txt: who made it);
#                                                     else the moment FAILS and keeps its old reference. Two replays a moment: slots
#   trace.sh compare COPY A.csv B.csv                 two sums files (copy,hash): the traced copy, and every copy both have
# CORPUS_DIR (default TRACE_D/corpus): the corpus's folder (CORPUS.txt, the references, folded traces). A GONE corpus (nogxY) has
# OUR OWN pictures as references (refs, above), "-" as its old trace and no "#box" lines (the old path's notes expired with it);
# `corpus` then also takes SAME=1: the moment's picture sum must EQUAL its reference's (our pictures repeat bit for bit: the
# repeat gate's rule) beside the picture check. (render1-vk79: OLD=1, the old path's replay held to its sum, is gone with that path.)
# A trace made by a proxy of fzr9-trace2's on carries THE RECORDER'S CALLS too (t.rec: every aurora_present_rec_* export, by
# fzr_trace/genrec.py's one rule): its replay calls them back in order, so the records are drawn as in the live run (the replay's
# `tracereplay: the recorder's exports: N calls called back, D differed` line).
# The recorder and the replayer are Aurora's (GXRuntime/backends/aurora/tools/fzr_trace: aurora_trace.c, tracereplay.c, build.sh);
# what a trace holds and what it cannot: ~/projects/fzr5-traces/README.md.
# Environment: TRACE_HOME (~/projects/fzr5-traces: results in runs/), TRACE_TOOLS (TRACE_HOME/build-c: build.sh's OUT_DIR),
# EXE (the program), AUR (the runtime folder: the real aurora-present.dll and its DLLs), SETTINGS (a settings.json), COURSE
# (8), ALSO (record: more copies' memory images and shots, "40": one game, several moments), FRAMES (COPY + 140), SHOTS (replay: more copies to shoot, "12 100"), TO (replay: the last copy, COPY + 2), SIZE (2560x1440), FZR (the parts on while recording: packets exist only for these, 0x19F),
# TRACE_D (D:\FZero's folder for traces and run folders: fzr5-traces-runs).
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
H=${TRACE_HOME:-$HOME/projects/fzr5-traces}; T=${TRACE_TOOLS:-$H/build-c3}
DN=${TRACE_D:-fzr5-traces-runs}; D=/mnt/d/FZero/$DN; DW='D:\FZero\'$DN
EXE=${EXE:-/mnt/d/FZero/fzr2-int-bin/n9/piconet-native.exe}; AUR=${AUR:-/mnt/d/FZero/fzr2-int-rt-a7}
DLLS="aurora-present.dll SDL3.dll VCRUNTIME140.dll VCRUNTIME140_1.dll MSVCP140.dll
      MSVCP140_2.dll MSVCP140_ATOMIC_WAIT.dll libpng16.dll zlib1.dll"
LOCK=(flock -s "$HOME/projects/mode-notes/game240.lock" flock -s -o "$HOME/projects/mode-notes/heavy.lock")
die() { echo "trace: $*"; exit 1; }

case ${1:-} in
record)
  NAME=${2:?NAME}; COPY=${3:?COPY}; shift 3
  R=$H/runs/rec-$NAME; W=$D/t-$NAME; WW="$DW\\t-$NAME"
  [ ! -e "$R" ] && [ ! -e "$W" ] || die "$NAME exists"
  [ "$(sha256sum "$AUR/aurora-present.dll" | cut -c1-64)" = "$(cat "$T/REAL_SHA256")" ] || die "$T's proxy was built from another aurora-present.dll than $AUR's (build.sh)"
  mkdir -p "$R" "$W/docs/Piconet" "$W/local/Piconet" || die "cannot make $W"
  cp "${SETTINGS:-$HOME/projects/native-render/settings/exact.json}" "$W/local/Piconet/settings.json" && cp -p "$T/aurora-trace.dll" "$W/" || die "copy"
  echo "record $NAME copy $COPY $(date '+%F %T') exe $EXE aurora $AUR fzr ${FZR:-0x19F} course ${COURSE:-8} size ${SIZE:-2560x1440} args $*" > "$R/info.txt"
  WINCHECK_RUNS=$DN TMO=${TMO:-175} WINCHECK_OUT=$R/wincheck "$here/../../app/tools/wincheck.sh" "$EXE" --aurora "$AUR" --exact \
    --frames "${FRAMES:-$((COPY + 140))}" --shots "$COPY${ALSO:+,${ALSO// /,}}" --menu off --course "${COURSE:-8}" --name "c-$NAME" \
    --env "AURORA_TEST_SIZE=${SIZE:-2560x1440}" --env "PICONET_DOCUMENTS=$WW\\docs" --env "PICONET_LOCALAPPDATA=$WW\\local" --env PICONET_NO_LOBBY=1 \
    --env "AURORA_TRACE=$WW\\t" --env "AURORA_TRACE_RAM=$COPY${ALSO:+,${ALSO// /,}}" "$@" -- --aurora "$WW\\aurora-trace.dll" > "$R/wincheck.txt" 2>&1
  echo $? > "$R/rc.txt"
  tr -d '\r' < "$R/wincheck/c-$NAME/run.txt" > "$R/log.txt" 2>/dev/null
  grep -a '^\[aurora-trace\]' "$R/log.txt"; tail -4 "$R/wincheck.txt"
  ls -la "$W"/t.stream "$W"/t.calls "$W"/t.rec "$W"/t.txt "$W/t-$COPY.ram" 2>&1 | awk '{print $5, $NF}'
  echo "$COPY" > "$W/COPY"; echo "live sums: $R/wincheck/c-$NAME/sums.csv"
  ;;
replay)
  NAME=${2:?NAME (a recorded trace)}; RUN=${3:?RUN (a name for this replay)}; shift 3
  W=$D/t-$NAME; WW="$DW\\t-$NAME"; P=$D/r-$RUN; PW="$DW\\r-$RUN"; R=$H/runs/rep-$RUN
  [ ! -e "$P" ] && [ ! -e "$R" ] || die "$RUN exists"
  CD=${CORPUS_DIR:-$D/corpus}
  if [ ! -f "$W/t.stream" ] && [ -f "$CD/$NAME.ftrace" ]; then   # a folded trace (gxfold.py): unpacked into the replay's folder
    mkdir -p "$P" "$R" || die "cannot make $P"
    python3 "$here/gxfold.py" unpack "$CD/$NAME.ftrace" "$P/t" || die "cannot unpack $CD/$NAME.ftrace"
    W=$P/t; WW="$PW\\t"
  fi
  [ -f "$W/t.stream" ] && [ -f "$W/COPY" ] || die "no trace $W (nor $CD/$NAME.ftrace)"
  COPY=$(cat "$W/COPY"); mkdir -p "$P" "$R" || die "cannot make $P"
  XS=(); for c in ${SHOTS:-}; do XS+=(--shot "$c"); done  # SHOTS="12 100": more shots than the traced copy
  for f in $DLLS; do cp -p "$AUR/$f" "$P/" || die "copy $f"; done
  cp -p "$T/tracereplay.exe" "$P/" || die "copy tracereplay.exe"
  # a warm cache: the recording run's own (one named folder), when it is still there
  [ ! -d "$D/c-$NAME/aur" ] || cp -r "$D/c-$NAME/aur" "$P/aur"; mkdir -p "$P/aur"
  # the recorded environment, then the caller's over it; the sums are this replay's own file
  ENV=(); WSLV=
  while IFS= read -r line; do case $line in "env "*) kv=${line#env }; kv=${kv%$'\r'}; ENV+=("$kv"); WSLV+=:${kv%%=*};; esac; done < "$W/t.txt"
  for kv in "$@" "AURORA_TEST_PICTURE_SUMS=$PW\\sums.csv"; do ENV+=("$kv"); WSLV+=:${kv%%=*}; done
  echo "replay $RUN of $NAME copy $COPY $(date '+%F %T') aurora $AUR ($(sha256sum "$AUR/aurora-present.dll" | cut -c1-16)) over: $*" > "$R/info.txt"
  (cd "$P" && "${LOCK[@]}" env "${ENV[@]}" WSLENV="${WSLV#:}" timeout -k 5 "${TMO:-175}" ./tracereplay.exe --trace "$WW\\t" --ram "$WW\\t-$COPY.ram" \
     --dll "$PW\\aurora-present.dll" --data aur --to "${TO:-$((COPY + 2))}" --shots "$PW\\s" --shot "$COPY" "${XS[@]}" < /dev/null > run.txt 2>&1)
  echo $? > "$R/rc.txt"
  tr -d '\r' < "$P/run.txt" > "$R/log.txt"; cp -p "$P/sums.csv" "$P"/s-aurora-*.png "$R/" 2>/dev/null
  grep -a '^tracereplay' "$R/log.txt"; echo "rc $(cat "$R/rc.txt"); sums $R/sums.csv ($(wc -l < "$R/sums.csv" 2>/dev/null) frames); shot $(ls "$R"/s-aurora-*.png 2>/dev/null | tr "\n" " ")"
  ;;
fold)
  NAME=${2:?NAME (a recorded trace)}; C=${3:-}; OUT=${4:-$NAME}; mkdir -p "$D/corpus" || die "cannot make $D/corpus"
  [ ! -e "$D/corpus/$OUT.ftrace" ] || die "$D/corpus/$OUT.ftrace exists"
  [ ! -s "$D/t-$NAME/t.rec" ] || die "t-$NAME carries the recorder's calls (t.rec): gxfold.py does not fold them yet (its fold would replay with no records); replay it unfolded"
  python3 "$here/gxfold.py" fold "$D/t-$NAME" "$D/corpus/$OUT.ftrace" --window "${WINDOW:-3}" ${C:+--copy "$C"} | tee "$H/runs/fold-$OUT.txt"
  ;;
corpus)
  # trace.sh corpus RUN [MOMENT...] [NAME=VALUE...]: each moment of TRACE_D/corpus/CORPUS.txt ("moment copy old-trace on-trace
  # what") replayed with no game: the ON trace through AUR with the variables given, its picture at the copy against the moment's
  # reference (NAME.ref.png: the old path's live picture, the parts-off recording's) by the picture check (piccheck.py: 8/255,
  # 0.5%, a 16x16 tile 12.5%).
  # One folder for the whole run: TRACE_D/r-RUN (the caller deletes it by its one literal path). A line a moment, PASS / FAIL.
  RUN=${2:?RUN}; shift 2; M=(); V=()
  for a in "$@"; do case $a in *=*) V+=("$a");; *) M+=("$a");; esac; done
  CD=${CORPUS_DIR:-$D/corpus}
  C=${CORPUS_TXT:-$CD/CORPUS.txt}; [ -f "$C" ] || die "no $C"   # CORPUS_TXT: another list (a negative proof: a box line taken out)
  [ ${#M[@]} -gt 0 ] || M=($(awk '!/^#/ && NF {print $1}' "$C"))
  bad=0
  for m in "${M[@]}"; do
    read -r _ copy old on what < <(awk -v m="$m" '$1 == m' "$C"); [ -n "${on:-}" ] || die "no moment $m in $C"
    rp=$H/runs/rep-$RUN/$m; line="$m ($what, copy $copy):"
    # REUSE=1: a moment this RUN already replayed is only CHECKED again (no replay, no slot): a changed CORPUS.txt on the same pictures
    [ "${REUSE:-0}" = 1 ] && [ -f "$rp/rc.txt" ] || TO=$((copy + 2)) "$0" replay "$on" "$RUN/$m" "${V[@]}" > "$H/runs/rep-$RUN-$m.txt" 2>&1
    if [ "$(cat "$rp/rc.txt" 2>/dev/null)" != 0 ] || [ ! -f "$rp/s-aurora-$(printf %06d "$copy").png" ]; then
      line+=" REPLAY FAILED ($(grep -a '^tracereplay' "$rp/log.txt" 2>/dev/null | tail -1))"; bad=1
    else
      # the moment's ignore boxes: CORPUS.txt lines "#box MOMENT x0,y0,x1,y1 NOTE..." (the KNOWN NOTES' places, each expiring at
      # step B); the picture check leaves them out and still FAILS on anything beyond the bound outside them; boxleft.py says
      # what each box left out
      IG=(); BL=()
      while read -r _ _ bx n1 n2 _; do [ -n "$bx" ] || continue; IG+=(--ignore "$bx"); BL+=("$bx:$n1 ${n2%:}"); done < <(awk -v m="$m" '$1 == "#box" && $2 == m' "$C")
      pc=$(python3 "$here/../../app/tools/piccheck.py" "$CD/$m.ref.png" "$rp/s-aurora-$(printf %06d "$copy").png" --no-heat "${IG[@]}" 2>&1)
      v=$(echo "$pc" | grep -a '^piccheck:' | tail -1); fr=$(echo "$pc" | grep -a -- '->' | head -2 | tr -s ' ' | tr '\n' ';')
      line+=" ${v:-no piccheck line} | $fr"; case $v in "piccheck: PASS"*) ;; *) bad=1;; esac
      [ ${#BL[@]} = 0 ] || line+=" | boxes: $(python3 "$here/boxleft.py" "$CD/$m.ref.png" "$rp/s-aurora-$(printf %06d "$copy").png" "${BL[@]}" 2>&1 | tr '\n' ';')"
      if [ "${SAME:-0}" = 1 ]; then   # (a GONE corpus: our own picture repeats bit for bit)
        want=$(cat "$CD/$m.ref.sum" 2>/dev/null); got=$(tr -d '\r' < "$rp/sums.csv" 2>/dev/null | awk -F, -v c="$copy" '$1 == c {print $2}')
        [ -n "$want" ] && [ "$got" = "$want" ] && line+=" | sum $got SAME as the reference" || { line+=" | sum ${got:-none} vs reference ${want:-none} DIFFERENT"; bad=1; }
      fi
    fi
    echo "$line"
  done
  echo "corpus $RUN: $([ $bad = 0 ] && echo PASS || echo FAIL) (${#M[@]} moments; aurora $AUR; over: ${V[*]:-nothing}); its folder: $D/r-$RUN"
  exit $bad
  ;;
refs)
  # trace.sh refs RUN [MOMENT...] [NAME=VALUE...] (header): two replays a moment; equal -> the moment's reference is OUR picture
  RUN=${2:?RUN}; shift 2; M=(); V=()
  for a in "$@"; do case $a in *=*) V+=("$a");; *) M+=("$a");; esac; done
  CD=${CORPUS_DIR:-$D/corpus}; C=${CORPUS_TXT:-$CD/CORPUS.txt}; [ -f "$C" ] || die "no $C"
  [ ${#M[@]} -gt 0 ] || M=($(awk '!/^#/ && NF {print $1}' "$C"))
  bad=0
  for m in "${M[@]}"; do
    read -r _ copy _ on what < <(awk -v m="$m" '$1 == m' "$C"); [ -n "${on:-}" ] || die "no moment $m in $C"
    s=(); for k in 1 2; do
      rp=$H/runs/rep-$RUN-$k/$m
      [ -f "$rp/rc.txt" ] || TO=$((copy + 2)) "$0" replay "$on" "$RUN-$k/$m" "${V[@]}" > "$H/runs/rep-$RUN-$k-$m.txt" 2>&1
      s+=("$(tr -d '\r' < "$rp/sums.csv" 2>/dev/null | awk -F, -v c="$copy" '$1 == c {print $2}')")
    done
    p1=$H/runs/rep-$RUN-1/$m/s-aurora-$(printf %06d "$copy").png; p2=$H/runs/rep-$RUN-2/$m/s-aurora-$(printf %06d "$copy").png
    if [ -n "${s[0]}" ] && [ "${s[0]}" = "${s[1]}" ] && [ -f "$p1" ] && cmp -s "$p1" "$p2"; then
      cp -p "$p1" "$CD/$m.ref.png" && echo "${s[0]}" > "$CD/$m.ref.sum" || die "cannot write $CD/$m.ref.*"
      echo "refs $RUN on $on copy $copy $(date '+%F %T') aurora $AUR ($(sha256sum "$AUR/aurora-present.dll" | cut -c1-16)) over: ${V[*]:-nothing}" > "$CD/$m.ref.txt"
      echo "$m ($what, copy $copy): two replays EQUAL (sum ${s[0]}, pictures byte-equal): the reference is now ours ($CD/$m.ref.png)"
    else
      echo "$m ($what, copy $copy): the two replays DIFFER (sums ${s[0]:-none} / ${s[1]:-none}): NO reference written"; bad=1
    fi
  done
  echo "refs $RUN: $([ $bad = 0 ] && echo PASS || echo FAIL) (${#M[@]} moments; aurora $AUR; over: ${V[*]:-nothing}); folders: $D/r-$RUN-1, $D/r-$RUN-2"
  exit $bad
  ;;
compare)
  COPY=${2:?COPY}; A=${3:?A.csv}; B=${4:?B.csv}
  join -t, <(tr -d '\r' < "$A" | sort -t, -k1,1) <(tr -d '\r' < "$B" | sort -t, -k1,1) | awk -F, -v c="$COPY" '
    { n++; if ($2 == $3) e++; if ($1 == c) { seen = 1; same = $2 == $3; print "copy " c ": " $2 " " $3 " " (same ? "EQUAL" : "DIFFERENT") } }
    END { print e + 0 "/" n + 0 " copies equal"; if (!seen) print "copy " c " is not in both"; exit !(seen && same) }'
  ;;
*) sed -n 2,26p "$0"; exit 2;;
esac
