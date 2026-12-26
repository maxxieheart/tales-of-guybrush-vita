"""A small Direct3D 9 shader (SM 1-3) bytecode disassembler, for the oracle proxy's saved shaders
(tmp/oracle/shots/sh_<crc>.bin).  python -I tools/d3d9_disasm.py <file.bin>"""
import struct
import sys

OPS = {0: 'nop', 1: 'mov', 2: 'add', 3: 'sub', 4: 'mad', 5: 'mul', 6: 'rcp', 7: 'rsq', 8: 'dp3', 9: 'dp4', 10: 'min',
       11: 'max', 12: 'slt', 13: 'sge', 14: 'exp', 15: 'log', 16: 'lit', 17: 'dst', 18: 'lrp', 19: 'frc', 20: 'm4x4',
       21: 'm4x3', 22: 'm3x4', 23: 'm3x3', 24: 'm3x2', 25: 'call', 26: 'callnz', 27: 'loop', 28: 'ret', 29: 'endloop',
       30: 'label', 31: 'dcl', 32: 'pow', 33: 'crs', 34: 'sgn', 35: 'abs', 36: 'nrm', 37: 'sincos', 38: 'rep',
       39: 'endrep', 40: 'if', 41: 'ifc', 42: 'else', 43: 'endif', 44: 'break', 45: 'breakc', 46: 'mova', 47: 'defb',
       48: 'defi', 64: 'texcoord', 65: 'texkill', 66: 'texld', 67: 'texbem', 68: 'texbeml', 69: 'texreg2ar',
       70: 'texreg2gb', 71: 'texm3x2pad', 72: 'texm3x2tex', 73: 'texm3x3pad', 74: 'texm3x3tex', 76: 'texm3x3spec',
       77: 'texm3x3vspec', 78: 'expp', 79: 'logp', 80: 'cnd', 81: 'def', 82: 'texreg2rgb', 83: 'texdp3tex',
       84: 'texm3x2depth', 85: 'texdp3', 86: 'texm3x3', 87: 'texdepth', 88: 'cmp', 89: 'bem', 90: 'dp2add', 91: 'dsx',
       92: 'dsy', 93: 'texldd', 94: 'setp', 95: 'texldl', 96: 'breakp', 0xFFFD: 'phase', 0xFFFE: 'comment', 0xFFFF: 'end'}
REG = {0: 'r', 1: 'v', 2: 'c', 3: 't', 4: 'rastout', 5: 'attrout', 6: 'o', 7: 'input', 8: 'oC', 9: 'oDepth',
       10: 's', 11: 'c', 12: 'c', 13: 'c', 14: 'const', 15: 'b', 16: 'aL', 17: 'tempfloat16', 18: 'misctype', 19: 'label',
       20: 'p'}


def regname(tok):
    rtype = ((tok >> 28) & 7) | ((tok >> 8) & 0x18)
    return '%s%d' % (REG.get(rtype, 'reg%d' % rtype), tok & 0x7FF)


def dst(tok):
    s = regname(tok)
    mask = (tok >> 16) & 0xF
    if mask != 0xF:
        s += '.' + ''.join(c for i, c in enumerate('xyzw') if mask & (1 << i))
    mod = (tok >> 20) & 0xF
    if mod & 1:
        s += '_sat'
    return s


def src(tok):
    s = regname(tok)
    sw = (tok >> 16) & 0xFF
    comps = ''.join('xyzw'[(sw >> (2 * i)) & 3] for i in range(4))
    if comps != 'xyzw':
        s += '.' + (comps[0] if len(set(comps)) == 1 else comps)
    mod = (tok >> 24) & 0xF
    pre = {1: '-', 11: 'abs(', 12: '-abs(', 13: '!'}.get(mod, '')
    if mod in (11, 12):
        s = pre + s + ')'
    elif mod:
        s = pre + s if pre else '%s<mod%d>' % (s, mod)
    return s


def main():
    data = open(sys.argv[1], 'rb').read()
    toks = struct.unpack('<%dI' % (len(data) // 4), data[:len(data) // 4 * 4])
    ver = toks[0]
    kind = 'ps' if ver >> 16 == 0xFFFF else 'vs'
    print('%s_%d_%d' % (kind, (ver >> 8) & 0xFF, ver & 0xFF))
    i = 1
    while i < len(toks):
        t = toks[i]
        op = t & 0xFFFF
        if op == 0xFFFF:
            break
        if op == 0xFFFE:
            n = (t >> 16) & 0x7FFF
            i += 1 + n
            continue
        n = (t >> 24) & 0xF
        if ((ver >> 8) & 0xFF) < 2:   # SM 1.x: the length is not in the token
            sm1 = {0: 0, 1: 2, 2: 3, 3: 3, 4: 4, 5: 3, 6: 2, 7: 2, 8: 3, 9: 3, 10: 3, 11: 3, 12: 3, 13: 3, 14: 2, 15: 2,
                   18: 4, 19: 2, 31: 2, 64: 2, 65: 1, 66: 2, 80: 4, 81: 5, 88: 4, 85: 2, 0xFFFD: 0}
            n = sm1.get(op, 0)
        args = toks[i + 1:i + 1 + n]
        name = OPS.get(op, 'op%d' % op)
        if op == 81:   # def
            print('def %s, %s' % (regname(args[0]), ', '.join('%g' % struct.unpack('<f', struct.pack('<I', a))[0] for a in args[1:])))
        elif op == 31:   # dcl
            print('dcl_%08x %s' % (args[0], dst(args[1])))
        elif n:
            print('%s %s' % (name, ', '.join([dst(args[0])] + [src(a) for a in args[1:]])))
        else:
            print(name)
        i += 1 + n


if __name__ == '__main__':
    main()
