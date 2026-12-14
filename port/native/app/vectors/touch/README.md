# Touch and tilt vectors (L-ANDROID.5, L-ANDROID.6)

`check.sh` builds `app_input_touch.c` with `touch_check.c` and compares every run's hash with `touch.tsv`, which the
x86-64 build recorded (`check.sh --record`). The same file passes on AArch64: the touch pad's and tilt's pad bytes are the
same on both. What the runs are: `touch_check.c`; what the rules are: handbook/app.md "Touch and tilt".
