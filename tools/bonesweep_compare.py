"""Compares a bone sweep of the real game with the port's.

Real: tests/oracle/bonesweep.txt lines 'BS <op> Agent:bone x y z ...' (oracle_run output).
Port: render_shot --scan 15 with TOMI_BONE_LOG=<the same agent:bone list>, its '[info] bone
Agent:bone: x y z ...' and 'SCAN frame N (t s)' lines; the opening's clock is (N - 335.1) / 30.

Prints, per character, the stretches where a point is off by more than a limit: the root
(placement) and each point relative to the root (the pose, free of the ship's rocking).

  python -I tools/bonesweep_compare.py real.txt port_raw.txt [limit=0.12] [zero frame=335.1]
(the deck after the opening: tests/oracle/decksweep.txt, zero frame 3873 - the opening's end)
"""
import re
import sys
from collections import defaultdict


ZERO = 335.1   # the port's frame of time 0 (the opening's start; argument 4 to change)


def read_real(path):
    data = defaultdict(dict)  # (agent, bone) -> {op: (x, y, z)}
    for line in open(path, encoding='utf-8', errors='replace'):
        f = line.split()
        if len(f) < 3 or f[0] not in ('BS', 'DS') or f[1] == 'end' or f[2] == 'cam':
            continue
        op = float(f[1])
        for i in range(2, len(f) - 3, 4):
            agent, bone = f[i].split(':', 1)
            data[(agent, bone)][op] = tuple(float(v) for v in f[i + 1:i + 4])
    return data


def read_port(path):
    data = defaultdict(dict)
    pending = []
    bone_re = re.compile(r'\] bone ([^:]+):([^:]+): (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)')
    scan_re = re.compile(r'^SCAN frame (\d+)')
    for line in open(path, encoding='utf-8', errors='replace'):
        m = bone_re.search(line)
        if m:
            pending.append((m.group(1), m.group(2), tuple(float(m.group(k)) for k in (3, 4, 5))))
            continue
        m = scan_re.match(line)
        if m:
            op = (int(m.group(1)) - ZERO) / 30.0
            for agent, bone, p in pending:
                data[(agent, bone)][round(op, 2)] = p
            pending = []
    return data


def interp(series, t):
    keys = sorted(series)
    if not keys or t < keys[0] or t > keys[-1]:
        return None
    lo = max(k for k in keys if k <= t)
    hi = min(k for k in keys if k >= t)
    if hi - lo > 0.8:
        return None
    if hi == lo:
        return series[lo]
    if dist(series[lo], series[hi]) > 0.3:   # a jump (a cut) or fast travel between the samples
        return None
    a = (t - lo) / (hi - lo)
    return tuple(series[lo][i] + (series[hi][i] - series[lo][i]) * a for i in range(3))


def dist(a, b):
    return sum((a[i] - b[i]) ** 2 for i in range(3)) ** 0.5


def main():
    global ZERO
    limit = float(sys.argv[3]) if len(sys.argv) > 3 else 0.12
    if len(sys.argv) > 4:
        ZERO = float(sys.argv[4])
    real = read_real(sys.argv[1])
    port = read_port(sys.argv[2])
    agents = sorted({a for a, _ in real})
    for agent in agents:
        bones = sorted({b for a, b in real if a == agent})
        if (agent, 'root') not in port:
            print(f'{agent}: not in the port log')
            continue
        bad = defaultdict(list)  # what -> [(op, err)]
        for op in sorted(port[(agent, 'root')]):
            r_root = interp(real[(agent, 'root')], op)
            p_root = port[(agent, 'root')][op]
            if r_root is None:
                continue
            e = dist(r_root, p_root)
            if e > limit:
                bad['root (placement)'].append((op, e))
            for b in bones:
                if b == 'root' or (agent, b) not in port or op not in port[(agent, b)]:
                    continue
                r = interp(real[(agent, b)], op)
                if r is None:
                    continue
                p = port[(agent, b)][op]
                rr = tuple(r[i] - r_root[i] for i in range(3))
                pr = tuple(p[i] - p_root[i] for i in range(3))
                e = dist(rr, pr)
                if e > limit:
                    bad[b + ' (pose)'].append((op, e))
        if not bad:
            print(f'{agent}: within {limit} all along')
            continue
        print(f'{agent}:')
        for what, lst in sorted(bad.items()):
            # stretches of consecutive samples
            runs, cur = [], [lst[0]]
            for x in lst[1:]:
                if x[0] - cur[-1][0] <= 0.51:
                    cur.append(x)
                else:
                    runs.append(cur)
                    cur = [x]
            runs.append(cur)
            desc = ', '.join(f'{r[0][0]:.1f}-{r[-1][0]:.1f} (max {max(e for _, e in r):.2f})' for r in runs)
            print(f'  {what}: {desc}')


if __name__ == '__main__':
    main()
