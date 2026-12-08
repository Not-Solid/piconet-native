# Input vectors: measurements of the old program's outputs

Black-box test data for the input module's parts still to be written (fzgx-docs
`agent_docs/licence-clean/cut/SPEC-input.md`). Every file is a **measurement of the outputs of the program as it was at
rel-073 8aa350c2**: inputs chosen, the old code run over fake devices (a fake SDL gamepad "SDL/0/Fake Pad", a fake
joystick with no SDL layout "SDL/0/Fake Stick", the window keyboard "DInput/0/Keyboard Mouse", a fake HID adapter),
its outputs written down, by cut-1 on 2026-12-06. No real device was opened. The files say nothing about how the old
code computed anything. A replacement must give the same output on every row: what a player's stick, trigger and
button inputs become must not change.

Format: `#` lines are comments; each file's header says its settings, its inputs and its columns. SDL's axes are
-32768..32767 with y down positive; the bus's bytes are 0..255 with 0x80 the centre and y up larger.

| File | What | Rows |
|---|---|---|
| `stick_main_*.txt` (14) | the main stick: every SDL x, y on a 256 x 256 grid (`v(k) = round(-32768 + k*65535/255)`) -> the bus's x, y bytes, then a POINTS section (rest, small moves, the ends, 72 directions x 12 distances); one file per setting: default, dz15, dz25_outer90_smooth, sharp, outer70, notches20, gate90, center, nocal, square8, cal32, modifier, modifier70, range80 | 65,536 + POINTS each |
| `stick_c_*.txt` (3) | the C-stick likewise: default, dz20, square8 | as above |
| `triggers.tsv` | the triggers' analog byte and digital bit, and the analog accelerator, over SDL's trigger axis 0..32767, by setting | ranges |
| `buttons.tsv` | buttons, the D-pad and digital sticks through the standard layouts; a button on an axis | |
| `expressions.tsv` | mapping texts and their values over fixed inputs; whether the text was read as an expression or as one name | |
| `device_inputs.tsv` | a device's inputs in the order they are listed (the capture walks them), and the keyboard's key names with their DirectInput scan codes | |
| `rumble.tsv` | Rumble/Motor lines and strengths -> SDL's rumble calls | |
| `live.tsv` | the Advanced page's live look (app_input_map_live) on a 17 x 17 grid, by setting | |
| `padstatus.tsv` | a controller status -> the 12-byte PADStatus the game's PADRead gets, in every analog mode; the origin sequence | 3,008 |
| `adapter_reports.tsv` | the adapter's 37-byte input reports -> each channel's status (first and second read: a new controller's origin) | |
| `adapter_io.tsv` | what was written to the adapter (start, rumble, close) over a scripted session | |
| `capture_helper.tsv` | the controller helper's capture ("press to set") over scripted inputs: the line it printed and when | |

Not covered here: the X+Y+Start combo's timing and the SDL device naming over real plugging (SPEC-input.md says how to
test them).
