/* sim_rules_roundtrip.c: the GPU side's answers without the command round trip (rule-sites-roundtrip.tsv; the host's side
 * gfx/gfx_dev.c "THE COMMAND ROUND TRIP WITHOUT THE PARSE"). The SDK's words still go into the race's FIFO as on the console; the
 * GPU side no longer reads them back to find what the CPU waits on. A row right where the SDK writes such a word tells the host
 * the word, and the host delivers it when the GPU's read count passes the word's place in the stream:
 *
 *   gx_bp    GXSetDrawDone, GXDrawDone: the draw-done (BP 0x45), right after its word is written
 *            fn_8003401C (GXSetDrawSync): the token (BP 0x48, then BP 0x47), right after each word
 *   gx_list  fn_80078344 (the game's only list call): its address and size, right after its 0x40 command is written
 *   (the copies to the display and to textures are told by sim_rules_copies.c's copy_cmd row, right before their BP 0x52; the
 *   next race's textures by sim_rules_geom.c's GXLoadTexObjPreLoaded row)
 *
 * Native only; the rows read their arguments and write nothing the game reads. The hook is the app's (gfx_dev.c sets it at
 * gfx_dev_open, before any step); the rollback worker's calls return at once there (its pipe's words are dropped too).
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>

/* what: 0 a BP word just written, 1 a copy's BP 0x52 about to be written (a: 1 to the display), 2 a list call just written (a its
 * address, b its size), 3 a texture map's BP word as GXLoadTexObjPreLoaded sent it */
void (*sim_gx_row)(uint32_t what, uint32_t a, uint32_t b);

void sim_rule_gx_bp(uint32_t word)
{
    if (sim_gx_row)
        sim_gx_row(0u, word, 0u);
}

void sim_rule_gx_list(uint32_t addr, uint32_t size)
{
    if (sim_gx_row)
        sim_gx_row(2u, addr, size);
}
