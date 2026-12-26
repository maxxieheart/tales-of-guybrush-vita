"""Compare the meta-stream class tables of two sets of .ttarch archives (e.g. iPad vs PC Ch. 1):
which serialized types exist in each and whether their version CRCs agree.

  python -I tools/survey/meta_compare.py <dirA> <dirB>
(needs out/meta_names.txt: python -I tools/formats/metastream.py --names <symbols.tsv>)"""
import collections, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'formats'))
from ttarch import TTArch
import metastream as ms

def scan(d):
    ver, ext = collections.defaultdict(set), collections.defaultdict(set)
    for n in sorted(os.listdir(d)):
        if not n.endswith('.ttarch'): continue
        t = TTArch(os.path.join(d, n))
        for name, off, size, z in t.files:
            data = t.read(off, min(size, 4096))
            if data[:4] != b'ERTM': continue
            cls, _ = ms.header(data)
            for c, v in cls:
                ver[c].add(v); ext[c].add(os.path.splitext(name)[1].lower())
    return ver, ext

def main(a, b):
    names = ms.load_names()
    (va, ea), (vb, eb) = scan(a), scan(b)
    rows, cnt = [], collections.Counter()
    for c in set(va) | set(vb):
        n = names.get(c, '#%016x' % c)
        x, y = va.get(c), vb.get(c)
        k = 'same' if x == y else 'DIFF' if x and y else 'A only' if x else 'B only'
        cnt[k] += 1
        if k != 'same': rows.append('%-6s %-50s %s' % (k, n, ' '.join(sorted(ea.get(c, set()) | eb.get(c, set())))))
    print('types:', dict(cnt), ' unresolved names:', sum(1 for c in set(va) | set(vb) if c not in names))
    print('\n'.join(sorted(rows)))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
