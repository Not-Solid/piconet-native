/* sim_rules_banners.c: the race HUD's banners start in the simulation step that raises them (the image's
 * port/image/routines/banners.py; rule-sites-banners.tsv), in a race of ours.
 *
 * The HUD entry of each port (0x34 bytes from main.rel .bss 0x8FDA8; port/facts/rollback-state.tsv `hud-entries`, put
 * back by a rollback) has three banner timers: +0xA the time extension, +2 FINAL LAP, +1 BOOST POWER. A step raises one
 * (the lap event fn_1_327F8 -> fn_1_15E5E4 / fn_1_15E540, the time's booking fn_1_32A40 -> fn_1_15E764): the timer to
 * 0xFF and a countdown task (fn_1_15E220, task list 13, which leaves 0xFF alone). The game's HUD drawing (fn_1_15EFEC,
 * fn_1_15E7F4), once a displayed frame, finds 0xFF, sends the banner's voice and sets 0x78: the text starts. A rollback
 * from before the step that raised it puts the entry back, the step run again raises it again, and the next drawing
 * started the text and its voice again: BOOST POWER and FINAL LAP said two or three times a lap online. And the
 * countdown task, a presentation task, ran in a frame's last step only: a rollback from after it set the timer back by
 * its depth (the text stayed up, its fades went back).
 *
 * The rule (the image's): each registration marks its countdown task to run in every step (flag bit 1: the steps run
 * again too), and the countdown task starts its banner itself in the step that finds it at 0xFF with no banner before it
 * up (+0xA before +2 before +1, the drawing's order): the voice, behind the drawing's own check (fn_1_3F864), and 0x78.
 * The banner is then a function of the race's steps, the same after a rollback; a step run again sends no voice (the
 * mute, sim_rules_mute.c), so the moment's voice is said once, in the step that first reached it. The drawing finds
 * 0x78, never 0xFF, and its own start is not reached. Presentation only: the entries and the task's node are no part of
 * the checksum or the traced states (sim.md "Exactness"), and a playback (a step a frame) counts as before.
 *
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include "sim_image.h"

#define HUD_ENTRIES 0x8FDA8u   /* main.rel .bss: four ports' entries */
#define HUD_ENTRY 0x34u
#define LIST_13 0x4Cu          /* a task manager's list 13 (head; its first node at +8) */
#define NODE_FLAGS 0x14u
#define TIMER_START 0x78u      /* the drawing's start (fn_1_15EFEC: 120) */

extern uint8_t fn_1_3F864(void);    /* the drawing's check before a banner's voice */
extern void fn_1_A2D84(uint32_t);   /* the game's 2D sound start */

/* bo_1, bo_2, bo_a: at a registration, after its fn_1_3F8C: the newest task of list 13 of the current manager (the one
 * the registration made current, .bss 0xDAC), if it is a banner countdown, runs in every step */
void sim_rule_banner_mark(void)
{
    if (!sim_img_race_on())
        return;
    const uint32_t mgr = sim_g32(SIM_TASKS);
    const uint32_t head = mgr ? sim_g32(mgr + LIST_13) : 0;
    const uint32_t node = head ? sim_g32(head + 8u) : 0;
    if (node && sim_g32(node) == SIM_TEXT(0x15E220))
        sim_s32(node + NODE_FLAGS, sim_g32(node + NODE_FLAGS) | 1u);
}

/* bo_t: the countdown task found its timer at 0xFF: the banner starts here unless one before it in the entry is up
 * (then it waits at 0xFF, as the drawing kept it) */
void sim_rule_banner_start(uint8_t *timer)
{
    if (!sim_img_race_on())
        return;
    const uint32_t at = SIM_A(timer);
    const uint32_t off = (at - SIM_BSS(HUD_ENTRIES)) % HUD_ENTRY, entry = at - off;
    /* where the drawing would not reach the banner, it stays asked, as the drawing left it: the HUD off (G+0x10, the
     * frame's test before fn_1_C7224), the rule word's 0x800 (fn_1_15C36C returns), the entry's bit 4 (fn_1_15C36C
     * skips fn_1_15EFEC). (A recording played back said no banner voice in 0.7.0 and says them now: none of these three
     * is why; measured 2026-12-01, agent_docs/pres-072/STATE.md) */
    if (sim_g8(SIM_BSS(0x3C10)) != 0 || (sim_g32(SIM_R) & 0x800u) != 0 || (sim_g8(entry) & 4u) != 0)
        return;
    if (off != 0xAu && sim_g8(entry + 0xAu) != 0)
        return;
    if (off != 0xAu && off != 2u && sim_g8(entry + 2u) != 0)
        return;
    if (fn_1_3F864()) {
        if (off == 0xAu) {
            fn_1_A2D84(0xA9061A00u);
            fn_1_A2D84(0xA9092800u);
        } else if (off == 2u)
            fn_1_A2D84(0xA9061700u);
        else
            fn_1_A2D84(0xA9061600u);
    }
    sim_s8(at, TIMER_START);
}
