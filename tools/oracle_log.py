"""Summarise an oracle log written by the proxy d3d9.dll (tests/oracle/d3d9_proxy).

  python -I tools/oracle_log.py <tomi_oracle_*.log>                summary + first 40 calls
  python -I tools/oracle_log.py <log> -n 200                       first 200 calls
  python -I tools/oracle_log.py <log> -f AgentFind -f SceneOpen    only these functions
  python -I tools/oracle_log.py <log> --api out/survey/lua_api.tsv adds the iPad collections and
                                                                   lists registered-but-unused

Log lines (tab-separated; '#' lines are comments, '#reg' lines list the registrations):
  >  seq  frame  ms  thread  depth  name  file:line  args
  <  seq  frame  ms  thread  depth  name  nres|yield  results
A call left by a Lua error has no '<' line.
"""
import argparse, collections, sys


def parse(path):
    regs, calls, rets, notes = [], {}, {}, []
    order = []
    with open(path, encoding='latin-1') as f:
        for line in f:
            line = line.rstrip('\n')
            if line.startswith('#reg\t'):
                _, i, name, addr = line.split('\t')
                regs.append((int(i), name, addr))
            elif line.startswith('#'):
                notes.append(line)
            elif line[:2] in ('>\t', '<\t'):
                p = line.split('\t', 8)
                while len(p) < 9: p.append('')
                kind, seq, frame, ms, th, depth, name, a, b = p
                rec = dict(seq=int(seq), frame=int(frame), ms=float(ms), thread=int(th),
                           depth=int(depth), name=name)
                if kind == '>':
                    rec.update(where=a, args=b); calls[rec['seq']] = rec; order.append(rec['seq'])
                else:
                    rec.update(nres=a, results=b); rets[rec['seq']] = rec
    return regs, calls, rets, notes, order


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('log')
    ap.add_argument('-n', type=int, default=40, help='calls to list (default 40)')
    ap.add_argument('-f', action='append', default=[], help='only this function (repeatable)')
    ap.add_argument('--api', help='lua_api.tsv of the iPad build (name, addr, function, collection)')
    ap.add_argument('--top', type=int, default=60, help='functions in the count table (default 60)')
    a = ap.parse_args()

    regs, calls, rets, notes, order = parse(a.log)
    coll = {}
    if a.api:
        for l in open(a.api, encoding='utf-8').read().splitlines()[1:]:
            n, _, _, c = l.split('\t')
            coll[n] = c.lstrip('_').replace('Lua', '', 1)
    out = sys.stdout
    for n in notes: print(n, file=out)
    frames = max((c['frame'] for c in calls.values()), default=0)
    threads = len({c['thread'] for c in calls.values()})
    errors = [s for s in order if s not in rets]
    yields = sum(1 for r in rets.values() if r['nres'] == 'yield')
    print('\n%d functions registered, %d calls (%d distinct functions), %d frames, %d threads, '
          '%d yields, %d without return (Lua error)' % (len(regs), len(order),
          len({calls[s]['name'] for s in order}), frames, threads, yields, len(errors)), file=out)

    cnt = collections.Counter(calls[s]['name'] for s in order)
    first = {}
    for s in order: first.setdefault(calls[s]['name'], s)
    print('\ncalls per function (most first):', file=out)
    for name, k in cnt.most_common(a.top):
        c = calls[first[name]]
        print('  %7d  %-36s %-14s first #%d frame %d %s' % (k, name, coll.get(name, ''),
              c['seq'], c['frame'], c['where']), file=out)
    if len(cnt) > a.top: print('  ... %d more functions' % (len(cnt) - a.top), file=out)

    if regs:
        unused = sorted(n for _, n, _ in regs if n not in cnt)
        print('\nregistered, never called: %d' % len(unused), file=out)
        if a.api:
            missing = sorted(set(coll) - {n for _, n, _ in regs})
            print('in the iPad list, not registered on PC: %s' % ', '.join(missing), file=out)

    if errors:
        print('\ncalls left by an error (first 20):', file=out)
        for s in errors[:20]:
            c = calls[s]
            print('  #%d %s(%s) at %s' % (s, c['name'], c['args'], c['where']), file=out)

    sel = [s for s in order if not a.f or calls[s]['name'] in a.f][:a.n]
    print('\nfirst %d calls%s:' % (len(sel), ' of ' + ', '.join(a.f) if a.f else ''), file=out)
    for s in sel:
        c = calls[s]; r = rets.get(s)
        res = '<error>' if r is None else ('<yield>' if r['nres'] == 'yield' else r['results'])
        print('  #%-6d f%-5d t%-2d %s%s(%s) -> %s   [%s]' % (s, c['frame'], c['thread'],
              '  ' * c['depth'], c['name'], c['args'], res, c['where']), file=out)


if __name__ == '__main__':
    main()
