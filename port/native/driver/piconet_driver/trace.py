# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Traces (handbook/driver.md "Traces"): one folder per test.

  steps.jsonl     one line per request: the step (the test's call and its file:line), the request, frames before and
                  after, wall time, the reply (a tree in it moved to its file), the tree's and the picture's files, the
                  game log's slice (offsets into game.log and its text); then "event" lines and a last "failure" line
  tree-NNNN.json  the tree a request brought back (NNNN: the request's number)
  shot-NNNN.png   a picture (NNNN: the request's number)
  game.log        the game's output, all of it (the runner owns this file: the game keeps no second log)
  report.json     the start report
  result.json     passed or failed, the failure's message, frames, seconds, the end of the game and its sandbox

`drive trace DIR` prints it as text for an agent; `--html` writes trace.html, one page with the pictures inlined."""
import base64
import html
import json
import os
import time

LOG_SLICE_MAX = 6000      # bytes of a request's log slice kept in steps.jsonl (game.log has it all)


class Trace:
    def __init__(self, folder, test='', pictures='step'):
        os.makedirs(folder, exist_ok=True)
        self.dir = folder
        self.test = test
        self.pictures = pictures
        self.steps = open(os.path.join(folder, 'steps.jsonl'), 'a', encoding='utf-8')
        self.log_path = os.path.join(folder, 'game.log')
        self.t0 = time.monotonic()
        self.n = 0                 # requests written
        self.step_no = 0
        self.step_text = ''
        self.step_at = ''

    # --- writing
    def log_size(self):
        try:
            return os.path.getsize(self.log_path)
        except OSError:
            return 0

    def log_slice(self, a, b):
        if b <= a:
            return ''
        try:
            with open(self.log_path, 'rb') as f:
                f.seek(max(a, b - LOG_SLICE_MAX))
                data = f.read(b - max(a, b - LOG_SLICE_MAX))
        except OSError:
            return ''
        text = data.decode('utf-8', 'replace').replace('\r', '')
        return ('[...]\n' if b - a > LOG_SLICE_MAX else '') + text

    def begin_step(self, text, at):
        self.step_no += 1
        self.step_text, self.step_at = text, at

    def path(self, name):
        return os.path.join(self.dir, name)

    def write(self, rec):
        self.steps.write(json.dumps(rec, ensure_ascii=False, separators=(',', ':')) + '\n')
        self.steps.flush()

    def request(self, req, reply, frame_before, wall_s, log_a, log_b, shot=None, error=None):
        self.n += 1
        n = self.n
        rec = {'n': n, 'step': self.step_no, 'call': self.step_text, 'at': self.step_at,
               't': round(time.monotonic() - self.t0, 3), 'cmd': req.get('cmd'), 'request': req,
               'frame_before': frame_before, 'frame_after': reply.get('frame') if reply else None,
               'wall_ms': round(wall_s * 1000, 1)}
        if reply is not None:
            reply = dict(reply)
            tree = reply.get('tree')
            if tree is None and isinstance(reply.get('error'), dict) and 'tree' in reply['error']:
                tree = reply['error']['tree']
                reply['error'] = dict(reply['error'], tree=f'@tree-{n:04d}.json')
            elif tree is not None:
                reply['tree'] = f'@tree-{n:04d}.json'
            if tree is not None:
                with open(self.path(f'tree-{n:04d}.json'), 'w', encoding='utf-8') as f:
                    json.dump(tree, f, ensure_ascii=False, indent=1)
                rec['tree'] = f'tree-{n:04d}.json'
            rec['reply'] = reply
        if error:
            rec['error'] = error
        if shot:
            rec['shot'] = shot
        rec['log'] = [log_a, log_b]
        s = self.log_slice(log_a, log_b)
        if s:
            rec['log_text'] = s
        self.write(rec)
        return n

    def event(self, ev):
        self.write({'event': ev, 't': round(time.monotonic() - self.t0, 3), 'after': self.n})

    def failure(self, message, kind, at, tree_file=None, shot_file=None, log_tail=''):
        self.write({'failure': message, 'kind': kind, 'at': at, 'step': self.step_no, 'call': self.step_text,
                    'tree': tree_file, 'shot': shot_file, 'log_tail': log_tail})

    def close(self):
        try:
            self.steps.close()
        except OSError:
            pass


# --- reading

def load(folder):
    recs = []
    p = os.path.join(folder, 'steps.jsonl')
    if os.path.exists(p):
        with open(p, encoding='utf-8') as f:
            for l in f:
                l = l.strip()
                if l:
                    try:
                        recs.append(json.loads(l))
                    except json.JSONDecodeError:
                        recs.append({'broken': l[:200]})
    res = {}
    rp = os.path.join(folder, 'result.json')
    if os.path.exists(rp):
        with open(rp, encoding='utf-8') as f:
            res = json.load(f)
    return recs, res


def load_tree(folder, name):
    try:
        with open(os.path.join(folder, name), encoding='utf-8') as f:
            return json.load(f)
    except (OSError, json.JSONDecodeError, TypeError):
        return None


def outline(tree, limit=80, mark=None):
    """a tree as an indented text outline: role id "label" = value [states]"""
    if not isinstance(tree, dict):
        return '(no tree)'
    nodes = tree.get('nodes') or []
    ids = {n.get('id') for n in nodes if n.get('id')}      # (an unnamed node has no id: never anyone's parent)
    depth = {}
    lines = [f'page {tree.get("page")!r}' + (' (changing)' if tree.get('changing') else '')
             + f', frame {tree.get("frame")}, {len(nodes)} nodes']
    for nd in nodes:
        par = nd.get('parent')
        d = depth.get(par, 0) + 1 if par and par in ids else 1
        if nd.get('id'):
            depth[nd['id']] = d
        lines.append('  ' * d + node_words(nd) + ('   <-- ' + mark[1] if mark and nd.get('id') == mark[0] else ''))
        if len(lines) > limit:
            lines.append(f'  ... {len(nodes) - limit} more nodes (the tree file has them all)')
            break
    return '\n'.join(lines)


def node_words(nd):
    s = f'{nd.get("role", "?")} {nd.get("id", "(no id)")}'
    if nd.get('label') not in (None, ''):
        s += f' "{nd["label"]}"'
    if nd.get('value') not in (None, ''):
        s += f' = {nd["value"]!r}'
    if nd.get('is'):
        s += ' [' + ' '.join(nd['is']) + ']'
    if nd.get('hit') is not None and not nd.get('id'):
        s += f' hit {nd["hit"]}'
    if nd.get('count') is not None:
        s += f' ({nd.get("count")} rows, first {nd.get("first", 0)})'
    r = nd.get('rect')
    if isinstance(r, list) and len(r) == 4:
        s += ' @' + ','.join(f'{v:.2f}' for v in r)
    return s


def text(folder, all_trees=False):
    """the timeline as plain text: one line per request, the failing step in full (its tree and its log)"""
    recs, res = load(folder)
    out = [f'trace {folder}']
    if res:
        out.append(f'result: {res.get("status", "?").upper()}  {res.get("test", "")}  {res.get("frames", "?")} frames, '
                   f'{res.get("seconds", "?")} s')
        if res.get('start'):
            out.append('start: ' + ', '.join(f'{k} {v}' for k, v in res['start'].items() if k != 'command'))
    fail = next((r for r in recs if 'failure' in r), None)
    fail_step = fail.get('step') if fail else None
    last_step = None
    for r in recs:
        if 'event' in r:
            out.append(f'      event {json.dumps(r["event"])[:200]}')
            continue
        if 'start' in r:
            h = r.get('hello') or {}
            out.append(f'game: {h.get("build")} commit {h.get("commit")} pid {h.get("pid")} ({h.get("platform")}); '
                       f'ready at frame {(r.get("ready") or {}).get("frame")}, clock {(r.get("ready") or {}).get("clock")}')
            continue
        if 'shot_of' in r:
            out.append(f'         picture {r["shot"]}')
            continue
        if 'n' not in r:
            continue
        if r.get('step') != last_step:
            last_step = r.get('step')
            mark = '>>' if last_step == fail_step else '  '
            out.append(f'{mark} step {last_step}: {r.get("call")}  ({r.get("at")})')
        rep = r.get('reply') or {}
        ok = rep.get('ok')
        brief = 'ok' if ok else ('no reply' if not rep else f'ERROR {(rep.get("error") or {}).get("code")}')
        extra = ''
        if rep.get('waited') is not None:
            extra += f' waited {rep["waited"]}'
        if r.get('error'):
            brief = 'FAILED'
            extra += f' ({r["error"][:120]})'
        req = {k: v for k, v in r.get('request', {}).items() if k not in ('id', 'cmd')}
        if r.get('cmd') == 'shot' and isinstance(req.get('file'), str):
            req['file'] = '...' + req['file'].replace('\\', '/').rsplit('/', 1)[-1]
        out.append(f'     #{r["n"]:<4} {r.get("cmd"):<10} {json.dumps(req, ensure_ascii=False)[:110]:<40} -> {brief}'
                   f'  frame {r.get("frame_before")}->{r.get("frame_after")}  {r.get("wall_ms")} ms{extra}')
        if all_trees and r.get('tree'):
            out.append(indent(outline(load_tree(folder, r['tree'])), 9))
    if fail:
        out.append('')
        out.append(f'FAILED at {fail.get("at")} in step {fail.get("step")}: {fail.get("call")}')
        out.append(indent(fail.get('failure', ''), 2))
        step = [r for r in recs if r.get('step') == fail_step and 'n' in r]
        tree_file = fail.get('tree') or next((r['tree'] for r in reversed(step) if r.get('tree')), None)
        if tree_file:
            out.append(f'  the tree at the failure ({tree_file}):')
            out.append(indent(outline(load_tree(folder, tree_file)), 4))
        logs = ''.join(r.get('log_text', '') for r in step)
        if logs.strip():
            out.append('  the game\'s log through the failing step:')
            out.append(indent(tail_lines(logs, 30), 4))
        elif fail.get('log_tail'):
            out.append('  the game\'s last log lines:')
            out.append(indent(fail['log_tail'], 4))
        if fail.get('shot'):
            out.append(f'  picture: {os.path.join(folder, fail["shot"])}')
    if res.get('end'):
        out.append(f'end of the game: {res["end"]}')
    if res.get('sandbox'):
        out.append(f'sandbox: {res["sandbox"]}')
    return '\n'.join(out)


def indent(s, n):
    return '\n'.join(' ' * n + l for l in str(s).splitlines())


def tail_lines(s, n):
    ls = s.rstrip('\n').splitlines()
    return '\n'.join((['[...]'] if len(ls) > n else []) + ls[-n:])


def write_html(folder):
    """trace.html: one self-contained page (pictures inlined, no outside scripts or fonts)"""
    recs, res = load(folder)
    fail = next((r for r in recs if 'failure' in r), None)
    steps = {}
    shots = {}
    for r in recs:
        if 'n' in r:
            steps.setdefault(r['step'], []).append(r)
        elif 'shot_of' in r:
            shots[r.get('step')] = r['shot']
    e = html.escape

    def img(name):
        p = os.path.join(folder, name)
        if not os.path.exists(p):
            return ''
        with open(p, 'rb') as f:
            b = base64.b64encode(f.read()).decode('ascii')
        return f'<img src="data:image/png;base64,{b}" alt="{e(name)}">'

    side, main = [], []
    for k in sorted(steps):
        rs = steps[k]
        bad = fail and fail.get('step') == k
        side.append(f'<a href="#s{k}" class="{"bad" if bad else ""}">{k}. {e(str(rs[0].get("call"))[:60])}</a>')
        body = [f'<section id="s{k}" class="{"bad" if bad else ""}"><h2>{k}. {e(str(rs[0].get("call")))}</h2>'
                f'<p class="at">{e(str(rs[0].get("at")))}</p><table>']
        tree_file = shot_file = None
        for r in rs:
            rep = r.get('reply') or {}
            st = 'ok' if rep.get('ok') else ('no reply' if not rep else 'error ' + str((rep.get('error') or {}).get('code')))
            req = {x: v for x, v in r.get('request', {}).items() if x not in ('id', 'cmd')}
            body.append(f'<tr><td>#{r["n"]}</td><td>{e(str(r.get("cmd")))}</td><td><code>{e(json.dumps(req)[:200])}'
                        f'</code></td><td>{e(st)}</td><td>{r.get("frame_before")}&rarr;{r.get("frame_after")}</td>'
                        f'<td>{r.get("wall_ms")} ms</td></tr>')
            tree_file = r.get('tree') or tree_file
            shot_file = r.get('shot') or shot_file
        body.append('</table>')
        shot_file = shots.get(k) or shot_file
        if bad:
            body.append(f'<pre class="fail">{e(fail.get("failure", ""))}</pre>')
            shot_file = fail.get('shot') or shot_file
            tree_file = fail.get('tree') or tree_file
        if shot_file:
            body.append(img(shot_file))
        if tree_file:
            body.append(f'<details{" open" if bad else ""}><summary>tree ({e(tree_file)})</summary><pre>'
                        f'{e(outline(load_tree(folder, tree_file), limit=400))}</pre></details>')
        logs = ''.join(r.get('log_text', '') for r in rs)
        if logs.strip():
            body.append(f'<details{" open" if bad else ""}><summary>log</summary><pre>{e(logs)}</pre></details>')
        body.append('</section>')
        main.append(''.join(body))
    status = res.get('status', '?')
    head = (f'<header><h1>{e(res.get("test", os.path.basename(folder)))}</h1><p class="{status}">{e(status.upper())}'
            f' &middot; {res.get("frames", "?")} frames &middot; {res.get("seconds", "?")} s</p>'
            + (f'<pre class="fail">{e(res.get("message", ""))}</pre>' if res.get('message') else '') + '</header>')
    page = f'''<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Driver trace</title><style>
:root{{--bg:#fff;--fg:#111;--mut:#666;--line:#ddd;--bad:#c00;--ok:#070;--code:#f4f4f4}}
@media (prefers-color-scheme:dark){{:root{{--bg:#141414;--fg:#eee;--mut:#999;--line:#333;--bad:#f55;--ok:#5c5;--code:#1e1e1e}}}}
body{{margin:0;background:var(--bg);color:var(--fg);font:14px/1.4 system-ui,sans-serif;display:flex}}
nav{{width:280px;flex:none;height:100vh;overflow:auto;position:sticky;top:0;border-right:1px solid var(--line);padding:8px}}
nav a{{display:block;color:var(--fg);text-decoration:none;padding:2px 4px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}}
nav a.bad,section.bad h2{{color:var(--bad)}} main{{flex:1;min-width:0;padding:8px 16px}}
section{{border-bottom:1px solid var(--line);padding:8px 0}} .at{{color:var(--mut);margin:0}}
table{{border-collapse:collapse;font-size:12px}} td{{padding:1px 6px;border-bottom:1px solid var(--line)}}
code,pre{{background:var(--code);font:12px/1.3 ui-monospace,monospace}} pre{{padding:6px;overflow:auto;max-height:480px}}
pre.fail{{color:var(--bad);white-space:pre-wrap}} img{{max-width:100%;border:1px solid var(--line);margin:6px 0}}
.passed{{color:var(--ok)}} .failed{{color:var(--bad)}}
@media (max-width:700px){{body{{display:block}} nav{{width:auto;height:auto;position:static}}}}
</style></head><body><nav>{''.join(side)}</nav><main>{head}{''.join(main)}</main></body></html>'''
    out = os.path.join(folder, 'trace.html')
    with open(out, 'w', encoding='utf-8') as f:
        f.write(page)
    return out
