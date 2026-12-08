# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""The name tags over the other racers' machines (app/app_tags.h: the rules, the look's numbers; menu/menu_tags.c draws
them), read from the driver's state `tags` (app_tags_said: the frame's tags and the last request's pictures between).

On a test server of this PC's own (never the live one) with two bots that drive as players do (Online.Bots without
--ai: a player's records, never "the AI drives") and CPUs filling the field, the game (an invented name) joins Quick
Play and races with A held:
- a tag over a bot's machine (a player's seat), never over the game's own machine, never over a CPU's (no name);
- the rules at the distances the race gives: within TAGS_FAR, size TAGS_SIZE_LEAST + (1 - least) x the strength
  (full to TAGS_NEAR, by the squares between), the strength never more than the distance's, TAGS_SHOWN at most;
- high refresh (a 240 Hz screen said, Up to 240): each request's pictures between place each tag between its true
  frames on either side (x0 and x1), at the picture's share: the error to the straight line, and to the tag left
  where it was (no shift, the way before) for comparison;
- the race's recording played from REPLAYS: the tags again (test_replay_tags, after this test: its file).
A game mode's tag: Crown (the service's mode, a minute long), the crown's holder tagged CROWN (a CPU's too, the mode's
word alone), and the same mode with `hud clean`: nothing tagged. The cost: the same race at the owner's settings
with APP_TEST_TAGS=0, not set (a few) and =all (every seat tagged), the renderer's "[vk] walk by kind" lines (GPU a frame)
and "tags:" side by side.
One game a test: run each with -k (online_race_tags first: replay_tags plays its recording).
Where a tag is drawn (tags-2): APP_TEST_TAGS=probe, every seat's probes at the owner's settings: at the point
APP_TAGS_PROBE_UNDER under each machine (under the road it floats on: the scene stands in front of it, as a wall does) a
square tested by a name's rule (at that point's depth: hidden) beside one tested by a mode tag's (the nearest depth: seen),
and one at each anchor (a name's depth: seen where nothing stands in front); APP_TEST_TAGS=cover, one magenta square over the
whole picture where the tags are drawn: what shows through it is drawn after the tags (the game's HUD, the course map, the
frame rate): the world under it.
Split screen is not reached: names exist only online, and an online race is one view.
  TREE_SERVICE=~/projects/rel-server-out/service port/native/driver/drive run \\
      port/native/driver/tests/tree/test_name_tags.py --exe OUT -k NAME   (the hidden window is the screen's size; --size
      swaps in its own old renderer: not with a stage)
Ports: TAGS_PORT (47944) and the next (the relay). TAGS_OUT: the folder the samples and the recording go to."""
import contextlib
import json
import math
import os
import re
import shutil
import statistics
import tempfile

from piconet_driver import Game, expect
from piconet_driver.lobby import SERVICE, Bots, LocalServer, address, build_of

PORT = int(os.environ.get('TAGS_PORT', '47944'))
OUT = os.path.expanduser(os.environ.get('TAGS_OUT', '~/projects/tags-2-out/test'))
QUICKPLAY = os.path.join(SERVICE, 'external/protocol/protocol/quickplay')
BOTS = 5                             # (the game's own READY is ticked: every bot votes too, so the match waits for all)
NAME = 'TAG-TESTER'                  # (an invented name: the game's own)
NEAR, FAR, LEAST, SHOWN = 15.0, 40.0, 0.6, 3   # app_tags.h TAGS_NEAR, TAGS_FAR, TAGS_SIZE_LEAST, TAGS_SHOWN
HFR = {'env': {'APP_TEST_SCREEN_HZ': '240', 'AURORA_MBLUR': '1', 'AURORA_GPU_TIMES': '2'},
       'settings': {'auroraHighRefresh': 240}}
OWNER = {'env': dict(HFR['env'], AURORA_HDR_TEST_ON='1'),   # the owner's: 4x MSAA, HDR (the display taken as one), Motion Blur, Up to 240
         'settings': dict(HFR['settings'], auroraEdges=4, hdr=True, motionBlur=True)}
if os.environ.get('TAGS_HFR_ENV'):   # (another set of switches for the run, JSON: a search for what a start refuses)
    HFR['env'] = json.loads(os.environ['TAGS_HFR_ENV'])


def opts():
    o = json.loads(os.environ.get('DRIVE_START_OPTS') or '{}')
    return {k: v for k, v in o.items() if k not in ('args', 'settings', 'pictures', 'name', 'trace', 'frames', 'cap_s', 'env')}, o


def start(name, env_more=None, settings=None, doc_files=None, cap_s=230.0):
    o, whole = opts()
    env = dict(whole.get('env') or {}, **(env_more or {}))
    return Game.start(name=name, pictures='off', frames=600, cap_s=cap_s, env=env, settings=settings, doc_files=doc_files,
                      args=['--lobby', address(PORT), '--lobby-name', NAME], **o)


def exe_of(g):
    return os.path.join(g.program.dir, 'piconet-native.exe')


def log(g):
    with open(g.trace.log_path, 'rb') as f:
        return f.read().decode('utf-8', 'replace')


def crown_folder(clean):
    """a Quick Play rotation of Crown alone, a minute long, the first crown at 3 s; `hud clean` added when CLEAN"""
    d = tempfile.mkdtemp(prefix='driver-tags-crown-')
    with open(os.path.join(QUICKPLAY, 'crown.fzmode'), encoding='utf-8') as f:
        text = f.read()
    edits = [(r'delay 2min\.\.8min step 30s default 4min', 'delay 1min..8min step 30s default 1min'),
             (r'(param first_crown .*?) default 8s', r'\1 default 3s')]
    if clean:
        edits.append((r'(hud_layout ax;)', r'\1\nhud clean;'))
    for a, b in edits:
        text, n = re.subn(a, b, text)
        assert n == 1, f'crown.fzmode: the test\'s edit {a!r} found {n} times (the service\'s mode file changed?)'
    with open(os.path.join(d, 'crown.fzmode'), 'w', encoding='utf-8') as f:
        f.write(text)
    with open(os.path.join(d, 'quickplay.toml'), 'w', encoding='utf-8') as f:
        f.write('cards = 1\nspicy_cards = 0\nrandom_spicy_chance = 0.0\nleaderboards = false\nshow_laps = true\n'
                'lobby_modes = ["crown.fzmode"]\n\n[normal]\nmode = "crown.fzmode"\n')
    return d


def server(folder=None, laps=1):
    extra = ['--allow-ai-inputs'] + (['--quick-play', folder] if folder else [])
    return LocalServer(PORT, name='driver-tags', laps=None if folder else laps, course=None if folder else 1,
                       vote_seconds=5, choose_seconds=10, voting_minimum=BOTS + 1, cpu_fill='always', straggler_wait_seconds=10,
                       bridge_seconds=300, extra=extra)


def join(g):
    """ONLINE > QUICK PLAY > JOIN: the lobby, before any bot (its READY ticked by default; the match starts at BOTS + 1
    votes: the bots' come with them)"""
    g.wait(page='main', frames=1800)
    g.find(id='main/online').press()
    g.wait(page='online')
    g.find(id='online/quick_play').press(frames=1800)
    g.wait(page='quick', frames=900)
    expect(g.find(id='quick/hero/join')).visible(frames=1200)
    g.find(id='quick/hero/join').press()
    g.wait(page='lobby', frames=1200)
    g.wait(until={'node': {'id': 'lobby/roster'}}, frames=600)


def race(g):
    """the bots' vote: the machine sheet's A; the race loaded, A held"""
    g.wait(until={'node': {'id': 'lobby/machines/grid'}, 'is': ['focused']}, frames=60 * 50)
    g.pad().press('a')
    g.wait(gone={'id': 'lobby/machines'}, frames=60 * 40)
    g.wait(node={'id': 'race/map'}, frames=60 * 60)
    g.wait(state=[('race.online', '==', True), ('scene.loading', '==', False)], frames=60 * 30)
    g.pad().hold('a')


@contextlib.contextmanager
def in_race(g, srv):
    """the game in the lobby, then the bots (players' records, never "the AI drives"), their vote, the race: the body runs
    in it; a failure says the server's and the bots' last lines"""
    join(g)
    with Bots(PORT, build_of(exe_of(g)), count=BOTS, seconds=200, voters=BOTS, ai=False) as bots:
        try:
            race(g)
            yield bots
        except Exception as e:
            raise AssertionError(f'{e}\nthe server said:\n{srv.tail()}\nthe bots said:\n{bots.tail()}') from e


def sample(g, seconds, every=6, shots=None):
    """the state's race and tags every EVERY frames for SECONDS; SHOTS (a dict) gets a picture per kind of moment:
    near, mid, far (the nearest tag's distance), pack (three shown)"""
    seen = []
    for _ in range(int(seconds * 60 / every)):
        g.advance(every)
        st = g.state()
        race, tags = dict(st.get('race') or {}), dict(st.get('tags') or {})
        seen.append((st.get('frame'), race, tags))
        if shots is not None:
            shown = tags.get('shown') or []
            kind = None
            if len(shown) >= 3:
                kind = 'pack'
            elif shown and min(t['alpha'] for t in shown) > 0.5:
                d = min(t['distance'] for t in shown)
                kind = 'near' if d < NEAR else 'mid' if d < 28 else 'far'
            if kind and kind not in shots:
                shots[kind] = (g.shot(f'tags-{kind}'), shown, tags.get('efb'))
            elif kind and len(shots) < 12 and len(seen) % 50 == 0:   # (more, for the road bright and dark behind)
                shots[f'more{len(seen)}'] = (g.shot(f'tags-more{len(seen)}'), shown, tags.get('efb'))
    return seen


def strength(d):
    return max(0.0, min(1.0, (FAR * FAR - d * d) / (FAR * FAR - NEAR * NEAR)))


def check_rules(seen, what):
    """the shown tags: never the followed seat, a name (a player's) or a mode's word, within range, size by the rule"""
    own = {r.get('seat') for _, r, _ in seen if r.get('seat') is not None}
    shown = [(f, t) for f, _, tags in seen for t in (tags.get('shown') or [])]
    assert shown, f'{what}: no tag shown in {len(seen)} reads'
    bad = []
    for f, t in shown:
        if t['seat'] in own:
            bad.append(('over the followed machine', f, t))
        if not t['name'] and not t['mode']:
            bad.append(('nothing to say', f, t))
        if t['name'] and not t['mode']:
            if not t['name'].startswith('BOT'):
                bad.append(('a name not a bot\'s', f, t))
            if not t['distance'] < FAR:
                bad.append(('out of range', f, t))
            want = LEAST + (1 - LEAST) * strength(t['distance'])
            if abs(t['size'] - want) > 0.003:
                bad.append((f'size {t["size"]} not {want:.3f}', f, t))
            if t['alpha'] > strength(t['distance']) + 0.003:
                bad.append((f'alpha {t["alpha"]} over the distance\'s {strength(t["distance"]):.3f}', f, t))
    most = max(sum(1 for _ in (tags.get('shown') or [])) for _, _, tags in seen)
    if most > SHOWN:
        bad.append((f'{most} shown at once', None, None))
    assert not bad, f'{what}: {len(bad)} wrong of {len(shown)} tags shown: {bad[:6]}'
    ds = sorted(t['distance'] for _, t in shown)
    print(f'{what}: {len(shown)} tags shown in {len(seen)} reads (most at once {most}); seats {sorted({t["seat"] for _, t in shown})}; '
          f'distances {ds[0]:.1f}..{ds[-1]:.1f} m; followed seat(s) {sorted(own)}', flush=True)
    return shown


def check_between(seen):
    """each request's pictures between: the tag's place against the straight line from its true place (x0) to the next
    true frame's (x1) at the picture's share; and the error had it not moved (the way before)"""
    errs, stills, steps, seen_req = [], [], [], set()
    fractions = set()
    for _, _, tags in seen:
        b = tags.get('between') or {}
        if not b.get('tags') or b.get('frame') in seen_req:
            continue
        seen_req.add(b['frame'])
        fr = b.get('fractions') or []
        fractions.add(tuple(fr))
        for t in b['tags']:
            if 'x1' not in t:
                continue
            dx, dy = t['x1'] - t['x0'], t['y1'] - t['y0']
            prev = (t['x0'], t['y0'])
            for k, f in enumerate(fr):
                ex, ey = t['x0'] + f * dx, t['y0'] + f * dy
                errs.append(math.hypot(t['x'][k] - ex, t['y'][k] - ey))
                stills.append(math.hypot(f * dx, f * dy))
                steps.append(math.hypot(t['x'][k] - prev[0], t['y'][k] - prev[1]))
                prev = (t['x'][k], t['y'][k])
            steps.append(math.hypot(t['x1'] - prev[0], t['y1'] - prev[1]))
    assert errs, f'no request\'s pictures between with a tag and its next true place ({len(seen_req)} requests read)'
    q = lambda v, p: sorted(v)[min(len(v) - 1, int(p * len(v)))]
    line = (f'pictures between: {len(seen_req)} requests read, fractions {sorted(fractions)[:3]}; the tag off the straight line '
            f'(EFB px): median {statistics.median(errs):.2f}, p95 {q(errs, 0.95):.2f}, most {max(errs):.2f}; left unmoved it '
            f'would be off: median {statistics.median(stills):.2f}, p95 {q(stills, 0.95):.2f}; steps between pictures '
            f'median {statistics.median(steps):.2f}, p95 {q(steps, 0.95):.2f}')
    print(line, flush=True)
    assert statistics.median(errs) <= 2.0 and q(errs, 0.95) <= max(4.0, 0.5 * q(stills, 0.95)), line
    return line


def save(name, seen):
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, name), 'w') as f:
        for fr, race, tags in seen:
            f.write(json.dumps({'frame': fr, 'seat': race.get('seat'), 'tags': tags}) + '\n')


def end_lines(text, what):
    for pat in (r'^tags: .*$', r'^\[vk\] walk by kind: .*$', r'^.*\[vk-pace\] the last 10 s.*$'):
        for m in list(re.finditer(pat, text, re.M))[-2:]:
            print(f'{what}: {m[0][:600]}', flush=True)


def recordings(g):
    return {os.path.join(d, f) for d, _, fs in os.walk(g.sandbox.path) for f in fs if f.endswith('.fzrp')}


def test_online_race_tags():
    """the lobby's race at high refresh: who is tagged, the rules, the pictures between; its recording kept"""
    with server(laps=1) as srv:
        with start('tags-online', env_more=HFR['env'], settings=HFR['settings']) as g:
            before = recordings(g)
            with in_race(g, srv):
                shots = {}
                seen = sample(g, 40, shots=shots)
                save('online.jsonl', seen)
                with open(os.path.join(OUT, 'shots.json'), 'w') as f:
                    json.dump({k: {'path': p, 'shown': s, 'efb': e} for k, (p, s, e) in shots.items()}, f, indent=1)
                check_rules(seen, 'online race')
                check_between(seen)
                print(f'pictures: { {k: (p, [(t["name"], t["distance"], t["size"]) for t in s], e) for k, (p, s, e) in shots.items()} }',
                      flush=True)
                g.wait(page='lobby', frames=60 * 120)   # (the race's end: its recording written)
                new = sorted(recordings(g) - before)
                assert len(new) == 1, f'the race left {len(new)} recordings: {new}'
                os.makedirs(OUT, exist_ok=True)
                shutil.copy(new[0], os.path.join(OUT, 'tags-race.fzrp'))
        end_lines(log(g), 'online race')


def test_replay_tags():
    """the online race's recording played from REPLAYS: its players' names tagged again over the other machines"""
    path = os.path.join(OUT, 'tags-race.fzrp')
    assert os.path.isfile(path), f'no recording at {path} (test_online_race_tags makes it)'
    with open(path, 'rb') as f:
        data = f.read()
    with start('tags-replay', doc_files={'Piconet/Replays/tags-race.fzrp': data}, cap_s=170.0) as g:
        g.wait(page='main', frames=1800)
        g.find(id='main/replays').press()
        g.wait(page='replays')
        g.wait(until={'node': {'id': 'replays/list'}, 'not': ['busy']})
        g.find(id='replays/list/tags-race').press()
        g.wait(state=('scene.kind', '==', 'replay'), frames=1800)
        g.wait(state=('scene.loading', '==', False), frames=1800)
        expect(g.find(id='replay/play')).visible(frames=600)   # (a replay opens paused at its GO: played)
        g.find(id='replay/play').click()
        seen = sample(g, 25)
        assert len({round(t['distance']) for _, _, tags in seen for t in (tags.get('shown') or [])}) > 3, \
            'the replay\'s tags never moved (still paused?)'
        save('replay.jsonl', seen)
        check_rules(seen, 'replay')


def crown(clean):
    with server(folder=crown_folder(clean)) as srv:
        with start('tags-crown-clean' if clean else 'tags-crown') as g, in_race(g, srv):
            seen = sample(g, 50)
    return seen


def test_crown_tag():
    """Crown: the holder tagged CROWN (above its name, or alone over a CPU), its size by the view depth"""
    seen = crown(False)
    save('crown.jsonl', seen)
    shown = check_rules(seen, 'crown')
    tagged = [t for _, t in shown if t['mode']]
    assert tagged, 'no CROWN tag in the race (the game\'s own racer held the crown all the time?)'
    assert all(t['mode'] == 'CROWN' for t in tagged), {t['mode'] for t in tagged}
    by_depth = sorted((t['depth'], t['size']) for t in tagged)
    worse = [(a, b) for a, b in zip(by_depth, by_depth[1:]) if b[1] > a[1] + 0.002]
    assert not worse, f'a CROWN tag larger farther away: {worse[:4]}'
    print(f'crown: {len(tagged)} CROWN tags, seats {sorted({t["seat"] for t in tagged})} (names '
          f'{sorted({t["name"] or "-" for t in tagged})}); depth {by_depth[0][0]:.0f}..{by_depth[-1][0]:.0f} m, size '
          f'{by_depth[0][1]}..{by_depth[-1][1]}', flush=True)


def test_hud_clean_no_tags():
    """the same Crown with `hud clean`: no tag at all (clean_picture.cpp takes the names and the tag bytes out)"""
    seen = crown(True)
    save('crown-clean.jsonl', seen)
    shown = [t for _, _, tags in seen for t in (tags.get('shown') or [])]
    assert not shown, f'hud clean: {len(shown)} tags shown: {shown[:4]}'
    print(f'hud clean: no tag in {len(seen)} reads', flush=True)


def cost(word):
    """the race at the owner's settings with APP_TEST_TAGS=WORD ('few': not set, the bots' tags as the rules give them)"""
    env = dict(OWNER['env'], **({} if word == 'few' else {'APP_TEST_TAGS': word}))
    with server(laps=1) as srv:
        with start(f'tags-cost-{word}', env_more=env, settings=OWNER['settings']) as g, in_race(g, srv):
            seen = sample(g, 30, every=30)
            if word == 'all':
                g.shot('tags-all')
    n = [len(tags.get('shown') or []) for _, _, tags in seen]
    print(f'cost APP_TEST_TAGS={word}: tags shown a read {n}', flush=True)
    end_lines(log(g), f'cost {word}')
    return n


def test_cost_none():
    """the race with no tags (APP_TEST_TAGS=0): the renderer's GPU a frame, beside test_cost_all's (a game each)"""
    n = cost('0')
    assert max(n) == 0, n


def test_cost_few():
    """the same race with the tags the rules give (the bots' names: a few)"""
    n = cost('few')
    assert max(n) >= 1, n


def test_cost_all():
    """the same race with every seat but the followed one tagged (APP_TEST_TAGS=all: the cost of thirty)"""
    n = cost('all')
    assert max(n) >= 8, f'APP_TEST_TAGS=all: at most {max(n)} tags a read (the seats on the screen)'


def test_pictures():
    """pictures for the owner's look (no check beyond a tag shown), at the owner's settings: a picture every 12 frames while
    a tag is shown, TAGS_PICTURES_MOST (16) at most, each with the frame's tags beside it (TAGS_OUT/pictures.json);
    TAGS_PICTURES_WORD=all: every seat tagged, a pack (made-up names); TAGS_PICTURES_CROWN=1: the Crown race (its CROWN tags)"""
    word = os.environ.get('TAGS_PICTURES_WORD', '')
    crowned = os.environ.get('TAGS_PICTURES_CROWN') == '1'
    most = int(os.environ.get('TAGS_PICTURES_MOST', '16'))
    env = dict(OWNER['env'], **({'APP_TEST_TAGS': word} if word else {}))
    tag = ('-crown' if crowned else '') + ('-' + word if word else '')
    got = []
    with server(folder=crown_folder(False)) if crowned else server(laps=1) as srv:
        with start(f'tags-pictures{tag}', env_more=env, settings=OWNER['settings']) as g, in_race(g, srv):
            for _ in range(int((50 if crowned else 40) * 60 / 12)):
                g.advance(12)
                tags = dict(g.state().get('tags') or {})
                shown = tags.get('shown') or []
                if shown and max(t['alpha'] for t in shown) > 0.6 and (not crowned or any(t['mode'] for t in shown)):
                    got.append({'path': g.shot(f'tags-pic{len(got)}'), 'shown': shown, 'efb': tags.get('efb')})
                    if len(got) >= most:
                        break
        end_lines(log(g), f'pictures{tag}')
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, f'pictures{tag}.json'), 'w') as f:
        json.dump(got, f, indent=1)
    assert got, 'no tag shown strongly enough for a picture'
    print(f'pictures: {len(got)}: {[(os.path.basename(p["path"]), [(t["name"], t["distance"]) for t in p["shown"]]) for p in got]}',
          flush=True)


# ---- where a tag is drawn: the walls' probes and the HUD's order (APP_TEST_TAGS=probe, =cover) ----
def colours(path, rects=()):
    """the shot's pixels of each test colour (menu_tags.c PROBE_*: magenta, green, blue, kept clear of the picture's own by
    their strength), in all and inside each of RECTS (0..1 of the window, with its area)"""
    from PIL import Image, ImageChops
    im = Image.open(path).convert('RGB')
    w, h = im.size
    r, g, b = im.split()
    hi = lambda band: band.point(lambda v: 255 if v > 180 else 0)
    lo = lambda band: band.point(lambda v: 255 if v < 90 else 0)
    both = lambda *m: m[0] if len(m) == 1 else ImageChops.multiply(m[0], both(*m[1:]))
    count = lambda m: m.histogram()[255]
    masks = {'magenta': both(hi(r), hi(b), lo(g)), 'green': both(hi(g), lo(r), lo(b)), 'blue': both(hi(b), lo(r), lo(g))}
    n = {k: count(m) for k, m in masks.items()}
    n.update({'all': w * h, 'size': (w, h), 'in': []})
    for rc in rects:
        box = (max(0, int(rc[0] * w)), max(0, int(rc[1] * h)), min(w, int(rc[2] * w)), min(h, int(rc[3] * h)))
        area = max(0, box[2] - box[0]) * max(0, box[3] - box[1])
        n['in'].append(dict({k: count(m.crop(box)) if area else 0 for k, m in masks.items()}, area=area))
    return n


def blobs(mask):
    """the 8-connected pieces of a 0/255 mask (a PIL 'L' image): (centre x, centre y, width, height, pixels) each"""
    w, _ = mask.size
    on = {k for k, v in enumerate(mask.getdata()) if v}
    out = []
    while on:
        stack, xs, ys = [on.pop()], [], []
        while stack:
            k = stack.pop()
            x, y = k % w, k // w
            xs.append(x), ys.append(y)
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    n = k + dy * w + dx
                    if n in on and 0 <= x + dx < w:
                        on.remove(n)
                        stack.append(n)
        out.append(((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2, max(xs) - min(xs) + 1, max(ys) - min(ys) + 1, len(xs)))
    return out


def probe_pairs(path, efb):
    """the probes found in the shot by their colour (the state's places are a frame or two before the shot's picture): each
    magenta square (the mode rule's, under a machine) the size of a probe's, and the green (the name rule's) in the place
    of its pair, 1.5 sides to its left; the blue squares (the anchors) the size of a probe's"""
    from PIL import Image, ImageChops
    im = Image.open(path).convert('RGB')
    w, h = im.size
    sx, sy = 12.0 / (efb[0] * 2 + efb[2]) * w, 12.0 / (efb[1] * 2 + efb[3]) * h   # (APP_TAGS_PROBE_PX on the shot)
    r, g, b = im.split()
    hi = lambda band: band.point(lambda v: 255 if v > 180 else 0)
    lo = lambda band: band.point(lambda v: 255 if v < 90 else 0)
    mag = ImageChops.multiply(ImageChops.multiply(hi(r), hi(b)), lo(g))
    green = ImageChops.multiply(ImageChops.multiply(hi(g), lo(r)), lo(b))
    blue = ImageChops.multiply(ImageChops.multiply(hi(b), lo(r)), lo(g))
    square = lambda bl: bl[2] <= 1.3 * sx and bl[3] <= 1.3 * sy and bl[4] >= 0.2 * sx * sy
    pairs = []
    for cx, cy, bw, bh, n in blobs(mag):
        if not square((cx, cy, bw, bh, n)):
            continue
        gx = cx - 1.5 * sx
        box = (int(gx - 0.75 * sx), int(cy - 0.75 * sy), int(gx + 0.75 * sx), int(cy + 0.75 * sy))
        if box[0] < 0:
            continue
        pairs.append({'x': cx, 'y': cy, 'magenta': n, 'green': green.crop(box).histogram()[255]})
    anchors = [bl for bl in blobs(blue) if square(bl)]
    return pairs, anchors, sx * sy


def test_walls_probe():
    """APP_TEST_TAGS=probe at the owner's settings (4x MSAA, HDR, Motion Blur, Up to 240 on a 240 Hz screen: the pictures
    between too): under every machine the name's rule's square (green) hidden by the road in front of it, the mode tag's
    (magenta) beside it seen; the anchors' squares (blue) counted"""
    rows = []
    with server(laps=1) as srv:
        with start('tags-probe', env_more=dict(OWNER['env'], APP_TEST_TAGS='probe'), settings=OWNER['settings']) as g, \
                in_race(g, srv):
            for i in range(24):
                g.advance(45)
                tags = dict(g.state().get('tags') or {})
                shown = tags.get('shown') or []
                if sum(1 for t in shown if t.get('bx', -1e4) > -1e3):
                    rows.append({'path': g.shot(f'tags-probe{i}'), 'tags': len(shown), 'efb': tags.get('efb')})
        end_lines(log(g), 'walls probe')
    tot = {'pairs': 0, 'magenta': 0, 'green': 0, 'anchors': 0, 'tags': 0}
    for r in rows:
        efb = r['efb'] if r['efb'] and r['efb'][2] > 0 else [0, 0, 640, 448, 0, 1]
        pairs, anchors, sq = probe_pairs(r['path'], efb)
        r.update({'pairs': pairs, 'anchors': len(anchors), 'square': sq})
        tot['pairs'] += len(pairs)
        tot['magenta'] += sum(p['magenta'] for p in pairs)
        tot['green'] += sum(p['green'] for p in pairs)
        tot['anchors'] += len(anchors)
        tot['tags'] += r['tags']
        print(f'probe {os.path.basename(r["path"])}: {r["tags"]} tags; {len(pairs)} mode-rule squares (magenta) under machines, '
              f'their pixels {[p["magenta"] for p in pairs]}, the name rule\'s beside each (green) {[p["green"] for p in pairs]}; '
              f'{len(anchors)} anchors\' squares seen (blue); a square ~{sq:.0f} px', flush=True)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'probe.json'), 'w') as f:
        json.dump(rows, f, indent=1)
    hidden = sum(1 for r in rows for p in r['pairs'] if p['green'] <= 0.05 * p['magenta'])
    line = (f'walls probe (owner settings, {len(rows)} pictures): {tot["pairs"]} points under machines seen by the mode rule '
            f'(magenta {tot["magenta"]} px); the name rule beside them (green) {tot["green"]} px = '
            f'{tot["green"] / max(1, tot["magenta"]):.3f} of it, hidden (under 5%) at {hidden} of {tot["pairs"]}; anchors\' '
            f'squares seen {tot["anchors"]} of {tot["tags"]} tags')
    print(line, flush=True)
    assert tot['pairs'] >= 8, line                       # (enough points under machines on the screen)
    assert tot['green'] <= 0.05 * tot['magenta'], line   # (the name rule's square: hidden by the road in front of it)
    assert hidden >= 0.85 * tot['pairs'], line
    assert tot['anchors'] >= 0.2 * tot['tags'], line     # (the anchors: mostly in the open)


def test_hud_over_tags():
    """APP_TEST_TAGS=cover at the owner's settings: one magenta square over the whole picture where the tags are drawn; the
    world under it (most of the picture magenta), the course map over it (our HUD), and the game's own HUD over it"""
    with server(laps=1) as srv:
        with start('tags-cover', env_more=dict(OWNER['env'], APP_TEST_TAGS='cover'), settings=OWNER['settings']) as g, \
                in_race(g, srv):
            g.advance(240)
            ours = [n for n in g.tree().nodes if n.get('rect') and str(n.get('id', '')).startswith('race/')]
            path = g.shot('tags-cover')
        end_lines(log(g), 'hud over tags')
    # where the HUD stands at 16:9 (the race/map node has no place in the tree): the lap's and time's numbers top right,
    # the course map bottom right, the racers' portraits and places down the left
    parts = {'lap and time (game)': [0.69, 0.04, 0.94, 0.31], 'course map (ours)': [0.82, 0.58, 0.97, 0.83],
             'places (game)': [0.05, 0.04, 0.16, 0.9]}
    c = colours(path, list(parts.values()))
    share = c['magenta'] / c['all']
    over = {k: (r['area'] - r['magenta']) / max(1, r['area']) for k, r in zip(parts, c['in'])}
    line = (f'hud over tags: {os.path.basename(path)}: magenta (the tags\' place, no depth test) {share:.3f} of the picture; not '
            f'magenta (drawn after the tags) in ' + ', '.join(f'{k} {v:.2f}' for k, v in over.items()) +
            f'; our race nodes {[n["id"] for n in ours]}')
    print(line, flush=True)
    assert share >= 0.5, line                                  # (the world under the tags)
    assert all(v >= 0.05 for v in over.values()), line         # (the game's HUD and our course map over them)
