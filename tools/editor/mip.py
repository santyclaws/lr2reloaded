#!/usr/bin/env python3
"""LEGO Racers 2 .MIP texture reader (8-bit palettised, 'AIF1' header) and PNG converter.
Layout (empirical, validated by exact file size): 0x26-byte header (u16 w,h @0x0c; u16 bpp @0x10 = 8 or 32; 'AIF1' @0x12; u32 mip count @0x16);\nbpp 24: BGR levels. bpp 8: 256x4-byte palette (B,G,R,A) then `mips` levels of indices; bpp 32: `mips` levels of BGRA."""
import struct, sys, zlib

def parse(b):
    w, h = struct.unpack_from('<HH', b, 0x0c)
    bpp = struct.unpack_from('<H', b, 0x10)[0]          # 8 = palettised, 24 = BGR, 32 = BGRA
    tag = b[0x12:0x16]; mips = struct.unpack_from('<I', b, 0x16)[0]
    o = 0x26; pal = None
    if bpp == 8:
        pal = [(b[o + 4*i + 2], b[o + 4*i + 1], b[o + 4*i], b[o + 4*i + 3]) for i in range(256)]  # RGBA
        o += 1024
    elif bpp not in (24, 32): raise ValueError('bpp %d' % bpp)
    levels = []; lw, lh = w, h
    for _ in range(mips):
        n = lw * lh * (bpp // 8)
        levels.append((lw, lh, b[o:o + n])); o += n
        lw = max(1, lw >> 1); lh = max(1, lh >> 1)
    if o != len(b): raise ValueError('size mismatch: parsed to %d of %d' % (o, len(b)))
    return dict(width=w, height=h, mips=mips, bpp=bpp, tag=tag, palette=pal, levels=levels, header=b[:0x26])

def to_png(w, h, rgba):
    raw = b''.join(b'\0' + rgba[y*w*4:(y+1)*w*4] for y in range(h))
    def ch(t, d): c = struct.pack('>I', len(d)) + t + d; return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 6)) + ch(b'IEND', b'')

def level_png(t, lvl=0):
    w, h, idx = t['levels'][lvl]
    if t['bpp'] == 8: rgba = b''.join(bytes(t['palette'][i]) for i in idx)
    elif t['bpp'] == 24: rgba = b''.join(bytes((idx[i+2], idx[i+1], idx[i], 255)) for i in range(0, len(idx), 3))
    else: rgba = b''.join(bytes((idx[i+2], idx[i+1], idx[i], idx[i+3])) for i in range(0, len(idx), 4))
    return to_png(w, h, rgba)

if __name__ == '__main__':
    t = parse(open(sys.argv[1], 'rb').read())
    open(sys.argv[2], 'wb').write(level_png(t, 0))
    print('%dx%d, %d mips' % (t['width'], t['height'], t['mips']))
