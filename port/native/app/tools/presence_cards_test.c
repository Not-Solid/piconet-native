/* presence_cards_test.c: app_presence.c's cards over recorded state (the lobby's view values a local server's lobby
 * gave, the board's snapshot a race gave), its JSON and its settings reader: the launcher's PresenceWords tests
 * (Launcher.Tests PresenceTests) in C. Built and run by tools/presence-test.sh; prints a line a check, exit 0 all pass.
 * SPDX-License-Identifier: MPL-2.0
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
 * distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/. */
#define APP_PRESENCE_TEST 1
#include "../app_presence.c"
#include "../../menu/menu_lobby_words.c"   /* (the terms the cards take) */
void app_at_end(void (*fn)(void)) { (void)fn; }   /* (app_launch.c's, which the test does not link: since 465045b the
                                                    * unit's start registers its stop there) */

static int s_fail;

static void expect(const char *what, const presence_in *in, const char *details, const char *state, const char *image,
                   const char *text, int64_t since)
{
    presence_card c;
    presence_card_of(in, &c);
    const int ok = !strcmp(c.details, details) && !strcmp(c.state, state) && !strcmp(c.small_image, image)
                && !strcmp(c.small_text, text) && c.since_ms == since;
    printf("%s %s: \"%s\" / \"%s\" [%s: %s] since %lld\n", ok ? "ok" : "FAILED", what, c.details, c.state, c.small_image,
           c.small_text, (long long)c.since_ms);
    s_fail |= !ok;
}

static void racer(presence_in *in, int seat, int state, int lap, int place, uint32_t total, float distance)
{
    presence_racer *r = &in->racer[in->count++];
    r->seat = seat, r->state = state, r->lap = lap, r->place = place, r->total_ms = total, r->distance = distance;
    in->have = 1;
}

/* --link ENDPOINT SECONDS: the link's own thread against the fake, a new card wanted every 200 ms (as an online race's
 * lap and place change): Discord must get one at most every 5 s, the newest wanted each time, then the clear */
static int link_test(const char *endpoint, int seconds)
{
    snprintf(s_test_endpoint, sizeof s_test_endpoint, "%s", endpoint);
    if (link_start() != 0)
        return 1;
    for (int k = 0; k < seconds * 5; k++) {
        presence_card c;
        char line[32];
        snprintf(line, sizeof line, "Lap %d", k);
        card_set(&c, "Big Blue: Drift Highway", line, IMG_RACE, W_RACING, 0);
        lock_take();
        s_wanted = c, s_have_wanted = 1;
        lock_give();
        link_wake();
        printf("%llu wanted Lap %d\n", (unsigned long long)mono_ms(), k);
        nap_ms(200);
    }
    app_presence_stop();
    printf("stopped: the thread %s\n", __atomic_load_n(&s_done, __ATOMIC_ACQUIRE) ? "ended" : "still running");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--link"))
        return link_test(argv[2], atoi(argv[3]));
    presence_in in;
    memset(&in, 0, sizeof in);
    expect("menus", &in, "In the menus", "", "", "", 0);

    in.game = PR_REPLAY;
    expect("replay", &in, "Watching a replay", "", "watch", "Watching", 0);

    memset(&in, 0, sizeof in);
    in.game = PR_PRACTICE, in.since_ms = 1763380000000LL;
    snprintf(in.course, sizeof in.course, "Mute City: Twist Road");
    expect("practice", &in, "Practising", "Mute City: Twist Road", "practice", "Practising", 1763380000000LL);

    in.game = PR_SOLO;   /* a Solo race from the menu: its own words, the race's picture */
    expect("solo", &in, "Racing solo", "Mute City: Twist Road", "race", "Racing", 1763380000000LL);

    /* the lobby: a local server's lobby as the view gave it (stage, members, seats, the course vote) */
    memset(&in, 0, sizeof in);
    in.game = PR_LOBBY, in.you = LW_GATHERING, in.players = 10, in.capacity = 30;
    expect("lobby gathering", &in, "In a lobby", "10/30 \xC2\xB7 Gathering", "", "", 0);
    in.you = LW_NEXT_RACE;
    expect("lobby start countdown", &in, "In a lobby", "10/30 \xC2\xB7 Next race", "", "", 0);
    in.you = LW_COURSE_VOTE;
    expect("lobby voting", &in, "In a lobby", "10/30 \xC2\xB7 Course vote", "", "", 0);
    in.you = LW_MACHINES;
    expect("lobby choosing", &in, "In a lobby", "10/30 \xC2\xB7 Machines", "", "", 0);
    in.you = LW_NEXT_RACE;
    snprintf(in.course, sizeof in.course, "Port Town: Aero Dive");
    expect("lobby racing (not in it, the menu's race)", &in, "In a lobby", "10/30 \xC2\xB7 Next race", "", "", 0);
    in.you = LW_SPECTATING;
    expect("lobby racing (spectating it)", &in, "Spectating", "Port Town: Aero Dive", "watch", "Spectating", 0);

    /* the race: no snapshot yet, then racing (places by distance), the mode's places, finished, knocked out */
    memset(&in, 0, sizeof in);
    in.game = PR_RACE, in.laps = 3, in.local_seat = 0, in.since_ms = 1763380001234LL;
    snprintf(in.course, sizeof in.course, "Big Blue: Drift Highway");
    expect("race starting", &in, "Big Blue: Drift Highway", "Race starting", "race", "Racing", 0);
    racer(&in, 1, PR_RACER_RACING, 1, 0, 61000, 9000.f);
    racer(&in, 0, PR_RACER_RACING, 1, 0, 61000, 8000.f);
    racer(&in, 2, PR_RACER_OUT, 0, 0, 30000, 9500.f);
    racer(&in, 3, PR_RACER_RACING, 0, 0, 61000, 3000.f);
    expect("race lap 2, 2nd of 4", &in, "Big Blue: Drift Highway", "Lap 2 / 3 \xC2\xB7 2nd of 4", "race", "Racing", 1763380001234LL);
    in.racer[1].lap = 5;
    expect("race lap past the last", &in, "Big Blue: Drift Highway", "Lap 3 / 3 \xC2\xB7 2nd of 4", "race", "Racing", 1763380001234LL);
    in.laps = 0, in.racer[1].lap = 1;
    expect("race laps unknown", &in, "Big Blue: Drift Highway", "Lap 2 \xC2\xB7 2nd of 4", "race", "Racing", 1763380001234LL);
    in.laps = 3;
    in.racer[2].place = 1, in.racer[1].place = 3, in.racer[0].place = 2, in.racer[3].place = 4;   /* the mode's places */
    expect("race with the mode's places", &in, "Big Blue: Drift Highway", "Lap 2 / 3 \xC2\xB7 3rd of 4", "race", "Racing", 1763380001234LL);
    memset(in.racer, 0, sizeof in.racer), in.count = 0;
    racer(&in, 0, PR_RACER_FINISHED, 3, 0, 150000, 30000.f);
    racer(&in, 1, PR_RACER_FINISHED, 3, 0, 149000, 30000.f);
    expect("race finished", &in, "Big Blue: Drift Highway", "Finished \xC2\xB7 2nd of 2", "race", "Racing", 1763380001234LL);
    in.count = 0;
    for (int s = 0; s < 13; s++)
        racer(&in, s, PR_RACER_RACING, 0, 0, 1000, 1000.f - (float)s);
    expect("race 11th", &in, "Big Blue: Drift Highway", "Lap 1 / 3 \xC2\xB7 1st of 13", "race", "Racing", 1763380001234LL);
    in.local_seat = 10;
    expect("race 11th (teens)", &in, "Big Blue: Drift Highway", "Lap 1 / 3 \xC2\xB7 11th of 13", "race", "Racing", 1763380001234LL);
    in.local_seat = 1, in.racer[1].state = PR_RACER_OUT;
    expect("race knocked out", &in, "Spectating", "Big Blue: Drift Highway", "watch", "Spectating", 0);

    /* the JSON Discord gets */
    char text[4096];
    presence_card c;
    memset(&in, 0, sizeof in);
    in.game = PR_PRACTICE, in.since_ms = 1763380000000LL;
    snprintf(in.course, sizeof in.course, "Say \"hi\"\\");
    presence_card_of(&in, &c);
    activity_json(&c, 42, 7, text, sizeof text);
    const char *want = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":42,\"activity\":{\"details\":\"Practising\",\"state\":\"Say \\\"hi\\\"\\\\\","
                       "\"timestamps\":{\"start\":1763380000000},\"assets\":{\"large_image\":\"logo\",\"large_text\":\"Piconet\","
                       "\"small_image\":\"practice\",\"small_text\":\"Practising\"},\"buttons\":[{\"label\":\"Get Piconet\","
                       "\"url\":\"https://piconet.live\"}]}},\"nonce\":\"7\"}";
    printf("%s the activity's JSON: %s\n", strcmp(text, want) ? "FAILED" : "ok", text);
    s_fail |= strcmp(text, want) != 0;
    activity_json(NULL, 42, 8, text, sizeof text);
    want = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":42},\"nonce\":\"8\"}";
    printf("%s the clear's JSON: %s\n", strcmp(text, want) ? "FAILED" : "ok", text);
    s_fail |= strcmp(text, want) != 0;

    /* settings.json's member */
    struct {
        const char *text;
        int want;
    } st[] = {
        {"{}", -1},
        {"{\"showOnDiscord\": false}", 0},
        {"{\"showOnDiscord\":true}", 1},
        {"{\"racer\":{\"showOnDiscord\":false},\"name\":\"a\\\"b\",\"list\":[1,{\"x\":\"}\"}],\"showOnDiscord\" : false }", 0},
        {"{\"racer\":{\"showOnDiscord\":false}}", -1},
        {"{\"showOnDiscord\":\"no\"}", -1},
        {"not json", -1},
    };
    for (unsigned k = 0; k < sizeof st / sizeof st[0]; k++) {
        const int got = json_top_bool(st[k].text, "showOnDiscord");
        printf("%s settings %s: %d\n", got == st[k].want ? "ok" : "FAILED", st[k].text, got);
        s_fail |= got != st[k].want;
    }
    printf("%s\n", s_fail ? "FAIL" : "PASS");
    return s_fail;
}
