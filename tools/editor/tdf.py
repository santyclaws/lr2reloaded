"""LEGO Racers 2 terrain (TERRDATA.TDF) reader: full-detail heights and vertex data. Format: docs/TDF_NOTES.md"""
import struct
import numpy as np

PATCHES = 32                      # patches per side


def load(path):
    """-> dict(w, h, scale, grid): grid[x, z] = 4 x u16 per vertex (height, normal xy, normal z + flags, layer weights)."""
    with open(path, 'rb') as f:
        d = f.read()
    magic, _layers, w, h, scale, _lods, _, _edges = struct.unpack_from('<4sIIIfIII', d, 0)
    if magic != b'TDF1':
        raise ValueError('not a TDF1 terrain file: %s' % path)
    step = (w - 1) // PATCHES     # cells per patch; neighbouring patches repeat their shared border
    n = step + 1
    a = np.frombuffer(d, dtype='<u2', count=PATCHES * PATCHES * n * n * 4, offset=0x20).reshape(PATCHES, PATCHES, n, n, 4)
    g = np.zeros((h, w, 4), dtype=np.uint16)
    for px in range(PATCHES):
        for pz in range(PATCHES):
            g[px * step:px * step + n, pz * step:pz * step + n] = a[px, pz].transpose(1, 0, 2)
    return dict(w=w, h=h, scale=scale, grid=g)
