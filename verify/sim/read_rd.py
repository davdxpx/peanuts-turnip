# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 davdxpx
"""read_rd.py <file.rd>: lists the draws and the draw parameter registers of a recorded Turnip command stream."""
import struct, sys, gzip
raw = open(sys.argv[1], 'rb').read()
if raw[:2] == b'\x1f\x8b': raw = gzip.decompress(raw)
par = lambda x: bin(x).count('1') & 1 ^ 1
p7 = lambda op: 0x70000000 | par(op) << 23 | op << 16
def is7(d, op): return (d & 0xffff8000 & ~(1 << 15)) == (p7(op) & ~0x7fff & ~(1 << 15)) and (d >> 15 & 1) == par(d & 0x3fff)
def is4(d, reg, n): return d == (0x40000000 | n | par(n) << 7 | reg << 8 | par(reg) << 27)
bufs, o, addr = [], 0, None
while o + 8 <= len(raw):
    t, n = struct.unpack_from('<II', raw, o); o += 8
    if t == 0xffffffff and n == 0xffffffff: continue
    b = raw[o:o + n]; o += n
    if t == 3: lo, sz = struct.unpack_from('<II', b); hi = struct.unpack_from('<I', b, 8)[0] if n >= 12 else 0; addr = (hi << 32 | lo, sz)
    elif t == 12 and addr: bufs.append((addr[0], b)); addr = None
def mem(a, n):
    for s, b in bufs:
        if s <= a and a + 4 * n <= s + len(b): return struct.unpack_from(f'<{n}I', b, a - s)
regs, c6, seen = {}, {}, set()
for s, b in bufs:
    if s in seen: continue
    seen.add(s); w = struct.unpack(f'<{len(b) // 4}I', b[:len(b) // 4 * 4])
    for i, d in enumerate(w):
        if is4(d, 0xa00a, 1): regs[w[i + 1]] = regs.get(w[i + 1], 0) + 1
        if is4(d, 0xa006, 1): c6[w[i + 1]] = c6.get(w[i + 1], 0) + 1
        if is7(d, 0x38) and (d & 0x3fff) in (3, 7): print(f'  direct    instances {w[i+2]} count {w[i+3]}')
        if is7(d, 0x2a) and (d & 0x3fff) in (6, 8, 9, 11):
            n = d & 0x3fff; op, dst = w[i + 2] & 0xf, w[i + 2] >> 8 & 0x3fff; k = 7 if n in (9, 11) else 4; a = w[i + k] | w[i + k + 1] << 32
            m = mem(a, 5 if n in (9, 11) else 4); print(f'  indirect  opcode {op} dst_off {dst} draws {w[i+3]} args {m}')
print('  0xa00a', {hex(k): v for k, v in regs.items()}, ' VFD_CNTL_6', {hex(k): v for k, v in c6.items()})
