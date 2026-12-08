/* host.c: the game program's own functions that the generated tree's site rows call (app/app-sites.tsv, the drawing's
 * hooks), for the bench (README.md here). sim/build.sh's library stubs them loudly; a step of the demo race reaches a
 * few. Here each is neutral (returns 0: "nothing of the program's") and counted, so a run says which it met; the
 * aspect word is read from the arena as app_main.c reads it. The same in every form, so the forms compare alike.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#include <stdint.h>
#include <stdio.h>
#include "sim_mem.h"
#include "sim_facts.h"   /* SIM_IMG_TRUE_ASPECT (sim/gen_facts.py) */

#define HB_N 64
static const char *s_name[HB_N];
static unsigned long s_calls[HB_N];
static void called(int i, const char *name) { s_name[i] = name, s_calls[i]++; }
void hotbench_host_report(void)
{
    for (int i = 0; i < HB_N; i++)
        if (s_calls[i])
            printf("host hook %s: %lu calls\n", s_name[i], s_calls[i]);
}
#define HB(i, name) long name() { called(i, #name); return 0; }
HB(0, app_capture_word) HB(1, app_card_save_held) HB(2, app_core_hfr_site) HB(3, app_demo_attract_setup)
HB(4, app_demo_place_icons_off) HB(5, app_demo_title_music) HB(6, app_fade_hidden) HB(7, app_game_vsnprintf)
HB(8, app_gx_ready) HB(9, app_intro_skip) HB(10, app_mode_hold) HB(11, app_mode_hook) HB(12, app_music_race_begin)
HB(13, app_music_race_part1) HB(14, app_music_race_part2) HB(15, app_music_race_seq) HB(16, app_music_race_switch)
HB(17, app_pad_throttle) HB(18, app_phase_site) HB(19, app_present_depth) HB(20, app_present_draw)
HB(21, app_present_overlay_off) HB(22, app_present_skip) HB(23, app_seats_list) HB(24, app_sound_tick)
HB(25, app_step_site) HB(26, gfx_hud_hidden) HB(27, gfx_hud_layer_begin) HB(28, gfx_hud_layer_end)
HB(29, gfx_run_frame_layers) HB(30, gfx_run_overlay_hook) HB(31, gfx_run_post_point) HB(32, gfx_run_view_hook)
HB(33, menu_time_base)
uint32_t app_true_aspect_word(void)
{
    called(34, "app_true_aspect_word");
    return sim_ld32(ppc_mem_bias + SIM_IMG_TRUE_ASPECT);
}
