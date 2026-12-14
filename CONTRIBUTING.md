# Contributing to piconet-native

## Building

[README.md](README.md) lists the requirements and the build. [handbook/README.md](handbook/README.md) has one page
per area; read the page for the area of the change.

## Rules of the code

The handbook's "How the code is made" holds them in full. In short:

- Game code is never written by hand: the game's behaviour comes from the decompilation through the generator and its
  site rows (`app-sites.tsv`, `gfx-sites.tsv`, the sim's `rule-sites*.tsv`). A function that exists only as
  assembly gets a faithful translation in C (`port/native/ppc`, `port/native/gfx/gfx_asm.c`).
- Anything that differs from the game's own behaviour is a setting or rule, with the game's behaviour as the default.
- A race must stay byte-equal: a change that changes a race records new sums in `exact-gate.tsv` and says why in its
  commit.
- A new test switch gets its row in `port/native/driver/SWITCHES.md` in the same commit.
- A change to the code changes its handbook page in the same commit.

## Making a change

1. Fork the repository and make a branch for the change. Working with agents, or taking a task from the board:
   [AGENTS.md](AGENTS.md) (issue per ROADMAP ID, branch `<owner>/<ID>`).
2. Keep a pull request to one change, with a message that says what it changes and why.
3. Open the pull request against the default branch. `python3 -I port/native/sim/check_race_sites.py` and
   `python3 -I port/native/driver/switches.py --gate` must pass.
4. The other landing gates (README.md, "Checks") need the game and recorded inputs. They run on the project's own
   machine before a pull request is merged.

A change to a file format or a message the parts share (the relay's packets, the launch, replay and match files, the
mode files) goes to [piconet-protocol](https://github.com/piconet-live/piconet-protocol) first; this repository then
takes it with a submodule bump.

Discuss bigger changes on Piconet's [Discord](https://discord.gg/DcauFmsGh) first. Bugs and small fixes can go
straight to an issue or a pull request.

Changes written with AI tools follow the same rules and the same gates.

## Licence

piconet-native is licensed under the Mozilla Public License 2.0 (MPL-2.0, [LICENSE](LICENSE)). By opening a pull request
you agree that your contribution is licensed under the same terms.

A new source file of ours starts with the licence's two lines, in the file's own comment style, for example:

```c
/* SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
```

Files copied from another project keep that project's licence and notice (and get a part in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)); C written from the game's own code carries no licence line
([README.md](README.md), "Licence").
