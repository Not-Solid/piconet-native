# SPDX-License-Identifier: MPL-2.0
# This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
# distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""Locators matched against a tree, as PROTOCOL.md "Conditions" says the game matches them (so the client can explain
a miss), the nearest-match ranking for failure messages, and the small read-only views of replies."""

KEYS = ('id', 'role', 'label', 'label_has', 'under')


class View(dict):
    """a reply's object read as attributes too: state().race.lap, report()["updates"].decided"""

    def __getattr__(self, k):
        try:
            v = self[k]
        except KeyError:
            raise AttributeError(f'{k!r} is not in this object; it has: {", ".join(sorted(self)) or "nothing"}')
        return view(v)

    def __getitem__(self, k):
        return view(dict.__getitem__(self, k))


def view(v):
    if isinstance(v, dict) and not isinstance(v, View):
        return View(v)
    if isinstance(v, list):
        return [view(x) for x in v]
    return v


def query(id=None, role=None, label=None, label_has=None, under=None):
    q = {k: v for k, v in (('id', id), ('role', role), ('label', label), ('label_has', label_has), ('under', under))
         if v is not None}
    if not q:
        raise ValueError('a locator needs at least one of id, role, label, label_has, under')
    for k, v in q.items():
        if not isinstance(v, str):
            raise ValueError(f'a locator\'s {k} is a string, not {v!r}')
    return q


def words(q):
    """a locator as the test wrote it: find(role="row", label="ONLINE")"""
    return 'find(' + ', '.join(f'{k}={v!r}' for k, v in q.items()) + ')'


def ancestors(nodes_by_id, nd):
    seen = set()
    p = nd.get('parent')
    while p and p not in seen:
        seen.add(p)
        yield p
        p = (nodes_by_id.get(p) or {}).get('parent')


def matches(tree, q):
    nodes = (tree or {}).get('nodes') or []
    by_id = {n.get('id'): n for n in nodes}
    out = []
    for nd in nodes:
        if 'id' in q and nd.get('id') != q['id']:
            continue
        if 'role' in q and nd.get('role') != q['role']:
            continue
        if 'label' in q and nd.get('label') != q['label']:
            continue
        if 'label_has' in q and q['label_has'] not in (nd.get('label') or ''):
            continue
        if 'under' in q and q['under'] not in ancestors(by_id, nd):
            continue
        out.append(nd)
    return out


def distance(a, b):
    """Levenshtein distance, case kept"""
    if a == b:
        return 0
    if len(a) < len(b):
        a, b = b, a
    prev = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        cur = [i]
        for j, cb in enumerate(b, 1):
            cur.append(min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (ca != cb)))
        prev = cur
    return prev[-1]


def score(q, nd):
    """how far a node is from a locator (smaller is nearer): the words compared case-folded, a role miss costs"""
    s = 0.0
    lab = (nd.get('label') or '')
    if 'id' in q:
        nid = nd.get('id') or ''
        s += min(distance(q['id'].lower(), nid.lower()) / max(len(q['id']), 1),
                 distance(q['id'].lower(), nid.rsplit('/', 1)[-1].lower()) / max(len(q['id']), 1) + 0.1)
    for k in ('label', 'label_has'):
        if k in q:
            want = q[k].lower()
            got = lab.lower()
            if k == 'label_has' and want in got:
                d = 0
            else:
                d = min(distance(want, got), distance(want, (nd.get('id') or '').rsplit('/', 1)[-1].lower()) + 1)
            s += d / max(len(want), 1)
    if 'role' in q and nd.get('role') != q['role']:
        s += 0.5
    return s


def nearest(tree, q, n=5):
    frames_ = ('page', 'list', 'panel', 'unnamed')     # (containers are named only when they are asked for)
    nodes = [nd for nd in (tree or {}).get('nodes') or [] if nd.get('role') not in frames_ or nd.get('role') == q.get('role')]
    ranked = sorted(nodes, key=lambda nd: score(q, nd))
    return ranked[:n]


def deepest_focused(tree):
    """the focused node the pad moves: the last focused one whose children are not focused"""
    nodes = (tree or {}).get('nodes') or []
    foc = [nd for nd in nodes if 'focused' in (nd.get('is') or [])]
    if not foc:
        return None
    parents = {nd.get('parent') for nd in foc}
    leaves = [nd for nd in foc if nd.get('id') not in parents]
    return (leaves or foc)[-1]


def centre(nd):
    r = nd.get('rect') or [0, 0, 0, 0]
    return ((r[0] + r[2]) / 2, (r[1] + r[3]) / 2)


def where(a, b):
    """where node B is, seen from node A (the focus), in words"""
    (ax, ay), (bx, by) = centre(a), centre(b)
    v = 'below' if by > ay + 1e-6 else 'above' if by < ay - 1e-6 else ''
    h = 'to the right of' if bx > ax + 1e-6 else 'to the left of' if bx < ax - 1e-6 else ''
    if not v and not h:
        return 'at the same place as the focus'
    return (f'{v} and {h}' if v and h else v or h) + ' the focus'
