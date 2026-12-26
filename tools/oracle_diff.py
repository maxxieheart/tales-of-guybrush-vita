"""Compare two script-API logs: the PC game's (oracle, tests/oracle/d3d9_proxy) and the port's
(TOMI_API_LOG, src/engine/script/api_log.cpp). Same line format; see tools/oracle_log.py.

  python -I tools/oracle_diff.py <oracle.log> <port.log> [options]
    --after NAME      start each log at its first call of NAME (e.g. --after Game_New, or the
                      first call made after the new game: --after Game_StartScene)
    --ignore NAME     leave a function out (repeatable), e.g. platform checks that differ by design
    --keep-timing     keep the calls that depend on loading time (left out by default: the
                      loading call, run once per drawn frame while the PC loads - see TIMING)
    -k N              mismatches shown per function (default 3)
    --window N        calls aligned for the first divergence (default 4000)

The frame rates differ (PC 60, port 30) and the PC runs its own (.lenc) scripts while the port
runs the iPad's, so calls are matched by order, not frame, and the script line is reported but
not required to match. Three reports:
  1. calls per function, oracle vs port, largest differences first;
  2. per function, its n-th call in both logs: arguments and results compared (numbers to 1e-5
     relative), the first mismatches with where they were called;
  3. the call sequence (name + script file), aligned with difflib: where it first diverges.
"""
import argparse, collections, difflib, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from oracle_log import parse  # noqa: E402

# Calls whose number depends on how long the PC took to load: ResourceSetLoadingCall's code
# (System_Loading, _system.lua) runs as a new thread every frame drawn during a load.
TIMING = ('[string "_system.lua"]:40',)

WHERE = re.compile(r'^\[string "(.*)"\]:(-?\d+)$')
NUM = re.compile(r'^-?(\d+\.?\d*|\.\d+)(e[-+]?\d+)?$|^-?(inf|nan)$', re.I)


def file_of(where):
    m = WHERE.match(where)
    return (m.group(1) if m else where.rsplit(':', 1)[0]).lower()


def split_values(s):
    """'1, "a, b", table' -> ['1', '"a, b"', 'table'] (commas inside strings kept)."""
    out, cur, q, esc = [], [], False, False
    for ch in s:
        if q:
            cur.append(ch)
            if esc: esc = False
            elif ch == '\\': esc = True
            elif ch == '"': q = False
        elif ch == '"':
            q = True; cur.append(ch)
        elif ch == ',':
            out.append(''.join(cur).strip()); cur = []
        else:
            cur.append(ch)
    if cur or out: out.append(''.join(cur).strip())
    return out


def same_value(a, b):
    if a == b: return True
    if NUM.match(a) and NUM.match(b):
        x, y = float(a), float(b)
        return abs(x - y) <= 1e-5 * max(1.0, abs(x), abs(y))
    return a.lower() == b.lower() if a.startswith('"') and b.startswith('"') else False


def same_list(a, b):
    a, b = split_values(a), split_values(b)
    return len(a) == len(b) and all(same_value(x, y) for x, y in zip(a, b))


def load(path, after, ignore, timing=TIMING):
    regs, calls, rets, notes, order = parse(path)
    if after:
        i = next((k for k, s in enumerate(order) if calls[s]['name'] == after), None)
        if i is None: sys.exit('%s: no call of %s' % (path, after))
        order = order[i:]
    seq = []
    for s in order:
        c = calls[s]
        if c['name'] in ignore or c['where'] in timing: continue
        r = rets.get(s)
        res = '<error>' if r is None else ('<yield>' if r['nres'] == 'yield' else r['results'])
        seq.append(dict(seq=s, name=c['name'], where=c['where'], file=file_of(c['where']),
                        args=c['args'], res=res, depth=c['depth'], frame=c['frame']))
    return regs, seq


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('oracle'); ap.add_argument('port')
    ap.add_argument('--after'); ap.add_argument('--ignore', action='append', default=[])
    ap.add_argument('--keep-timing', action='store_true')
    ap.add_argument('-k', type=int, default=3)
    ap.add_argument('--window', type=int, default=4000)
    ap.add_argument('--top', type=int, default=40)
    a = ap.parse_args()
    timing = () if a.keep_timing else TIMING
    ra, A = load(a.oracle, a.after, set(a.ignore), timing)
    rb, B = load(a.port, a.after, set(a.ignore), timing)
    print('oracle %s: %d calls   port %s: %d calls' % (a.oracle, len(A), a.port, len(B)))
    stubs = {n for _, n, kind in rb if kind == 'stub'}

    # 1. counts
    ca = collections.Counter(c['name'] for c in A); cb = collections.Counter(c['name'] for c in B)
    names = sorted(set(ca) | set(cb), key=lambda n: (-abs(ca[n] - cb[n]), n))
    print('\n1. calls per function (oracle / port), largest differences first; * = a stub in the port')
    for n in names[:a.top]:
        if ca[n] == cb[n]: break
        print('  %7d %7d  %+7d  %s%s' % (ca[n], cb[n], cb[n] - ca[n], n, ' *' if n in stubs else ''))
    same = sum(1 for n in names if ca[n] == cb[n])
    print('  (%d functions with the same count, %d only in the oracle, %d only in the port)' % (
        same, sum(1 for n in names if cb[n] == 0), sum(1 for n in names if ca[n] == 0)))

    # 2. per function, call by call
    by_a = collections.defaultdict(list); by_b = collections.defaultdict(list)
    for c in A: by_a[c['name']].append(c)
    for c in B: by_b[c['name']].append(c)
    print('\n2. arguments / results, n-th call of each function (first %d mismatches each)' % a.k)
    bad_fns = 0
    for n in sorted(set(by_a) & set(by_b)):
        bad = []
        for i, (x, y) in enumerate(zip(by_a[n], by_b[n])):
            da, dr = not same_list(x['args'], y['args']), not same_list(x['res'], y['res'])
            if da or dr: bad.append((i, x, y, da, dr))
        if not bad: continue
        bad_fns += 1
        m = min(len(by_a[n]), len(by_b[n]))
        print('  %s%s: %d of %d compared calls differ' % (n, ' *' if n in stubs else '', len(bad), m))
        for i, x, y, da, dr in bad[:a.k]:
            print('    #%d %s' % (i + 1, 'args' if da and not dr else 'results' if dr and not da else 'args+results'))
            print('      oracle %s(%s) -> %s   [%s]' % (n, x['args'], x['res'], x['where']))
            print('      port   %s(%s) -> %s   [%s]' % (n, y['args'], y['res'], y['where']))
    print('  (%d functions with differences, %d compared)' % (bad_fns, len(set(by_a) & set(by_b))))

    # 3. sequence
    ka = [(c['name'], c['file']) for c in A[:a.window]]
    kb = [(c['name'], c['file']) for c in B[:a.window]]
    sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
    ops = [op for op in sm.get_opcodes() if op[0] != 'equal']
    print('\n3. call sequence (first %d calls): %.1f %% matched, %d differing stretches' % (
        a.window, 100.0 * sum(b.size for b in sm.get_matching_blocks()) / max(1, max(len(ka), len(kb))), len(ops)))
    for tag, i1, i2, j1, j2 in ops[:a.k * 4]:
        print('  %s oracle[%d:%d] port[%d:%d]' % (tag, i1, i2, j1, j2))
        for c in A[i1:min(i2, i1 + 4)]: print('    - %s(%s)  [%s]' % (c['name'], c['args'][:80], c['where']))
        if i2 - i1 > 4: print('    - ... %d more' % (i2 - i1 - 4))
        for c in B[j1:min(j2, j1 + 4)]: print('    + %s(%s)  [%s]' % (c['name'], c['args'][:80], c['where']))
        if j2 - j1 > 4: print('    + ... %d more' % (j2 - j1 - 4))


if __name__ == '__main__':
    main()
