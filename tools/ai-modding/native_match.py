"""Map functions of one Settlers 7 executable to another edition (read-only).

Both inputs are indexes written by native_map.py. Three kinds of evidence:

  vtable   same RTTI class, same subobject, same number of entries
  string   the only function that uses a certain set of strings
  call     the n-th call inside two functions that already match; with a different
           number of calls only between calls that are already paired

A pair is dropped when two sources disagree. The result is a candidate list for
reading; it does not prove that both functions behave the same.

    python tools/ai-modding/native_match.py work/ai-re/gold.idx work/ai-re/ubi.idx \
        work/ai-re/gold-ubi.json --range 0xae7000 0xb8f000 --names work/ai-re/names.json
"""
import argparse
import json
import sys
from collections import Counter, defaultdict
from difflib import SequenceMatcher
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from native_map import Index  # noqa: E402


def unique_tables(ix):
    rows = defaultdict(list)
    for va, (name, off, _) in ix.tables.items():
        rows[name, off].append(va)
    return {k: v[0] for k, v in rows.items() if len(v) == 1}


def string_keys(ix):
    """{function: frozenset of strings}, only strings of 5 or more characters."""
    out = defaultdict(set)
    for va, places in ix.refs.items():
        if ix.img.is_code(va):
            continue
        text = ix.img.text(va)
        if text and len(text) >= 5:
            for p in places:
                out[ix.start(p)].add(text)
    return {f: frozenset(s) for f, s in out.items()}


def calls_of(ix, va, cache):
    if va not in cache:
        seen, _ = ix.walk(va)
        cache[va] = [seen[p].operands[0].imm & 0xffffffff for p in sorted(seen)
                     if seen[p].mnemonic == 'call' and seen[p].operands[0].type == 2]
    return cache[va]


def aligned(x, y, pairs):
    """Yield call pairs; equal lengths directly, otherwise gaps between known pairs."""
    if len(x) == len(y):
        yield from zip(x, y)
        return
    keys = [pairs.get(f, -1 - i) for i, f in enumerate(x)]
    blocks = SequenceMatcher(None, keys, y, autojunk=False).get_matching_blocks()
    if len(blocks) < 2:
        return
    i = j = 0
    for block in blocks:
        if block.a - i == block.b - j:
            yield from zip(x[i:block.a], y[j:block.b])
        i, j = block.a + block.size, block.b + block.size


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('left')
    p.add_argument('right')
    p.add_argument('out')
    p.add_argument('--range', nargs=2, type=lambda s: int(s, 16), help='report coverage for these left addresses')
    p.add_argument('--names', action='append', default=[])
    a = p.parse_args()
    left, right = Index(a.left, a.names), Index(a.right)

    votes = defaultdict(Counter)
    lt, rt = unique_tables(left), unique_tables(right)
    different = []
    for key in lt.keys() & rt.keys():
        x, y = left.entries[lt[key]], right.entries[rt[key]]
        if len(x) != len(y):
            different.append((key[0], len(x), len(y)))
            continue
        for f, g in zip(x, y):
            votes[f][g, 'vtable'] += 1

    ls, rs = string_keys(left), string_keys(right)
    lc, rc = Counter(ls.values()), Counter(rs.values())
    back = {s: f for f, s in rs.items() if rc[s] == 1}
    for f, s in ls.items():
        if lc[s] == 1 and s in back:
            votes[f][back[s], 'string'] += 1

    def settle():
        pairs, used = {}, defaultdict(set)
        for f, c in votes.items():
            targets = Counter()
            for (g, _), n in c.items():
                targets[g] += n
            (best, n), *rest = targets.most_common(2)
            if not rest or n >= 3 * rest[0][1]:
                pairs[f] = best
                used[best].add(f)
        return {f: g for f, g in pairs.items() if len(used[g]) == 1}

    pairs, lcache, rcache = settle(), {}, {}
    base = {f: Counter(c) for f, c in votes.items()}
    for _ in range(40):
        votes.clear()
        votes.update({f: Counter(c) for f, c in base.items()})
        for f, g in pairs.items():
            for x, y in aligned(calls_of(left, f, lcache), calls_of(right, g, rcache), pairs):
                votes[x][y, 'call'] += 1
        before, pairs = pairs, settle()
        if pairs == before:
            break

    result = {}
    for f, g in sorted(pairs.items()):
        kinds = sorted({k for (t, k) in votes[f] if t == g})
        result['0x%x' % f] = {'to': '0x%x' % g, 'by': kinds, 'name': left.label(f) or ''}
    Path(a.out).write_text(json.dumps(result, indent=1), 'utf-8')
    print(len(result), 'pairs;', len(different), 'classes with a different number of entries')
    if a.range:
        lo, hi = a.range
        inside = [f for f in left.functions if lo <= f < hi]
        hit = [f for f in inside if f in pairs]
        print('range: %d of %d functions' % (len(hit), len(inside)))
        named = [f for f in left.names if lo <= f < hi and f in set(inside)]
        print('named: %d of %d' % (sum(f in pairs for f in named), len(named)))


if __name__ == '__main__':
    main()
