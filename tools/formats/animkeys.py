"""Decode Telltale's bit-packed animation keys (iPad build): CompressedTransformKeys,
CompressedVector3Keys2 and CompressedPhonemeKeys, and the CompressedTimeKeys that go with them. Found in CompressedTransformKeys::ReadBlock 0x1fd870 /
Initialize 0x1fda08 / ComputeValue 0x1fdd88 and CompressedTimeKeys::Initialize 0x1fd398 /
Advance 0x1fd3dc / DecompressSample 0x1fd338 (layout in docs/formats.md 2.2).

  python -I tools/formats/animkeys.py <archive.ttarch> <file.anm> [value index]   # print keys

The buffers are read as a little-endian bit stream (bit 0 = lowest bit of the first byte;
BitBufferReadOffset reads 32-bit words).
"""
import math, struct

# CompressedTimeKeys::kMaxBounds 0x54acf4, CompressedTransformKeys::kMaxBounds 0x54ad10
TIME_BOUNDS = [0.1, 1 / 6, 1 / 3, 0.5, 2 / 3, 1.0, 2.0]
VEC3_BOUNDS = [0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0, 10.0]  # 0x54ad4c
# CompressedPhonemeKeys::smDefaultPhonemes 0x5f4724 (built at start-up, 0x1b2dc)
PHONEMES = ['AA', 'EE', 'I', 'O', 'U', 'MM', 'FV', 'TH', 'LL', 'NN', 'SH', 'Default', 'Neutral']
XFORM_BOUNDS = [0.01, 0.05, 0.1, 0.5, 0.7, 0.8, 1.0, 1.5, 2.0, 3.0, 4.0, 5.5, 7.0, 8.5, 10.0]
STATS = {}     # bits read / available of the last buffers decoded, quaternion length error
F32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]       # round to float


class Bits:
    def __init__(self, data):
        self.v = int.from_bytes(data, 'little'); self.n = 8 * len(data); self.pos = 0

    def at(self, pos, width):                        # BitBufferReadOffset
        if width == 0: return 0
        if pos + width > self.n + 32: raise ValueError('bit read past end')
        return (self.v >> pos) & ((1 << width) - 1)

    def read(self, width):
        x = self.at(self.pos, width); self.pos += width; return x

    def read_float(self):                            # BitBuffer::ReadFloat
        return struct.unpack('<f', struct.pack('<I', self.read(32)))[0]


def bound(value, width, maxb):
    # DecompressBounds 0x1f71d0: the top code is the maximum, 0 is 0, else value * max / mask
    mask = (1 << width) - 1
    if value == mask: return maxb
    if value == 0: return 0.0
    return F32(min(max(F32(value * maxb) / mask, 0.0), maxb))


def unpack(value, width, b, signed):
    # CompressedTimeKeys::DecompressSample 0x1fd338 (and the quaternion / vector versions,
    # always signed): 0 bits -> 0; else value / mask scaled to [0, b] or [-b, b]
    if width <= 0: return 0.0
    mask = (1 << width) - 1
    t = F32(float(value & mask) / float(mask))
    return F32(F32(t * F32(2 * b)) - b) if signed else F32(t * b)


def time_keys(data, n):
    """The n key times (CompressedTimeKeys: starts at -1/30 with step 1/30)."""
    b = Bits(data)
    w_bits, w_count, w_bound, i_bound = b.at(0, 3), b.at(3, 3) + 1, b.at(6, 4), b.at(10, 3)
    b.pos = 13
    cur, delta, left = F32(-1 / 30), F32(1 / 30), 1
    bits = bnd = 0; signed = False; out = []
    for _ in range(n):
        left -= 1
        if left == 0:                                # a block header
            signed = b.read(1) == 1                  # samples are changes of the step
            bits = b.read(w_bits)
            left = b.read(w_count)
            if bits:
                bnd = b.read_float() if i_bound == 7 else bound(b.read(w_bound), w_bound, TIME_BOUNDS[i_bound])
        s = unpack(b.read(bits), bits, bnd, signed)
        delta = F32(delta + s) if signed else s
        cur = F32(cur + delta)
        out.append(cur)
    STATS['time_bits'] = (b.pos, b.n)
    return out


def qnorm(q):
    l = math.sqrt(sum(F32(c * c) for c in q))
    return [F32(c / l) for c in q] if l > 0 else q


def transform_keys(keys, times):
    """[(time, (qx, qy, qz, qw), (tx, ty, tz), interpolation mode 0..3)] of a
    CompressedTransformKeys value (its two buffers as read from the .anm)."""
    b = Bits(keys)
    n = b.at(0, 14)
    widths = [b.at(14 + 3 * i, 3) for i in range(7)]   # bit-count widths: quat x y z w, pos x y z
    w_bound, i_bound = b.at(35, 4), b.at(39, 4)
    w_len = b.at(43, 3) + 1
    mode = b.at(46, 2)
    block_modes = b.at(48, 1)
    b.pos = 49
    t = time_keys(times, n)
    key = [0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0]            # Transform::kIdentity
    acc = [0.0] * 7                                      # Transform::kZero
    blen, count = 1, 0
    out = []
    for i in range(n):
        count += 1
        if count >= blen:                                # ReadBlock
            second = b.read(1) == 1                      # samples change the step, not the key
            bits = [b.read(w) for w in widths]
            blen = b.read(w_len); count = 0
            if any(bits):
                bnd = b.read_float() if i_bound == 15 else bound(b.read(w_bound), w_bound, XFORM_BOUNDS[i_bound])
            else:
                bnd = 0.0
            if block_modes: mode = b.read(2)
        s = [unpack(b.read(w), w, bnd, True) for w in bits]
        acc = [F32(a + x) for a, x in zip(acc, s)] if second else s
        key = [F32(k + a) for k, a in zip(key, acc)]
        ql = math.sqrt(sum(c * c for c in key[:4]))
        STATS['qlen_dev'] = max(STATS.get('qlen_dev', 0), abs(ql - 1))
        key[:4] = qnorm(key[:4])
        out.append((t[i], tuple(key[:4]), tuple(key[4:]), mode))
    STATS['key_bits'] = (b.pos, b.n)
    return out


def vector3_keys(keys, times):
    """[(time, (x, y, z), mode)] of a CompressedVector3Keys2 value: the transform scheme with 3
    components (Initialize 0x1fee2c, ReadBlock 0x1fefa4, ComputeValue 0x1ff2ec). Header: 0-13 n,
    14/17/20 widths, 23-26 bound width, 27-30 bound index (15 = float), 31-33 block count width - 1,
    34-35 mode, 36 per-block modes; blocks from bit 37. Start: Vector3::Zero."""
    b = Bits(keys)
    n = b.at(0, 14)
    widths = [b.at(14 + 3 * i, 3) for i in range(3)]
    w_bound, i_bound = b.at(23, 4), b.at(27, 4)
    w_len = b.at(31, 3) + 1
    mode = b.at(34, 2)
    block_modes = b.at(36, 1)
    b.pos = 37
    t = time_keys(times, n)
    key = [0.0] * 3; acc = [0.0] * 3
    blen, count = 1, 0; out = []
    for i in range(n):
        count += 1
        if count >= blen:
            second = b.read(1) == 1
            bits = [b.read(w) for w in widths]
            blen = b.read(w_len); count = 0
            if any(bits):
                bnd = b.read_float() if i_bound == 15 else bound(b.read(w_bound), w_bound, VEC3_BOUNDS[i_bound])
            else:
                bnd = 0.0
            if block_modes: mode = b.read(2)
        s = [unpack(b.read(w), w, bnd, True) for w in bits]
        acc = [F32(a + x) for a, x in zip(acc, s)] if second else s
        key = [F32(k + a) for k, a in zip(key, acc)]
        out.append((t[i], tuple(key), mode))
    STATS['key_bits'] = (b.pos, b.n)
    return out


def phoneme_keys(keys, times):
    """[(time, phoneme, fade in, hold, fade out, contribution)] of a CompressedPhonemeKeys value
    (Initialize 0x1fb8f8, ReadBlock 0x1fbb28, ComputeValue 0x1fbc34, DecompressSample 0x1fb7b0).
    Header: 0-13 n, 14/17/20/23 widths of the four sample sizes, 26-28 block count width - 1,
    29-31 width of the phoneme index; blocks from bit 32: the four sizes, key count, a float
    bound. Keys are absolute, not deltas: times in [0, bound] (default bound, hold 0), the
    contribution in [0, 1] (default 1)."""
    b = Bits(keys)
    n = b.at(0, 14)
    widths = [b.at(14 + 3 * i, 3) for i in range(4)]
    w_len = b.at(26, 3) + 1
    w_ph = b.at(29, 3)
    b.pos = 32
    t = time_keys(times, n)
    blen, count = 1, 0; out = []
    for i in range(n):
        count += 1
        if count >= blen:
            bits = [b.read(w) for w in widths]
            blen = b.read(w_len); count = 0
            bnd = b.read_float()
        ph = b.read(w_ph)
        v = [b.read(w) for w in bits]
        fin = unpack(v[0], bits[0], bnd, False) if bits[0] else bnd
        hold = unpack(v[1], bits[1], bnd, False)
        fout = unpack(v[2], bits[2], bnd, False) if bits[2] else bnd
        con = unpack(v[3], bits[3], 1.0, False) if bits[3] else 1.0
        out.append((t[i], PHONEMES[ph] if ph < len(PHONEMES) else '#%d' % ph, fin, hold, fout, con))
    STATS['key_bits'] = (b.pos, b.n)
    return out


if __name__ == '__main__':
    import os, sys
    sys.path.insert(0, os.path.dirname(__file__))
    import metaread as mr
    from ttarch import TTArch
    s = mr.Schema(); names = mr.load_names(s)
    v, probs = mr.parse(s, names, TTArch(sys.argv[1]).get(sys.argv[2]), 'Animation')
    print('mLength', v['mLength'], 'values', len(v['values']), probs)
    for k, val in enumerate(v['values']):
        if len(sys.argv) > 3 and k != int(sys.argv[3]): continue
        name = (v.get('value_names') or ['?'] * len(v['values']))[k]
        if val[0] == 'CompressedTransformKeys':
            ks = transform_keys(val[1], val[2])
            print(k, name, val[0], len(ks), 'keys')
            for key in ks[:4] + ks[-1:]:
                print('   t=%.4f q=(%.4f %.4f %.4f %.4f) p=(%.4f %.4f %.4f) mode %d' % (key[0], *key[1], *key[2], key[3]))
        elif val[0] in ('CompressedPhonemeKeys', 'CompressedVector3Keys2'):
            ks = (phoneme_keys if val[0] == 'CompressedPhonemeKeys' else vector3_keys)(val[1], val[2])
            print(k, name, val[0], len(ks), 'keys')
            for key in ks[:6] + ks[-1:]:
                print('   ', ' '.join('%.4f' % x if isinstance(x, float) else str(x) for x in key))
        else:
            print(k, name, val[0], repr(val[1])[:80])
