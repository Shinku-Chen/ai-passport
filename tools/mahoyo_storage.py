"""Offline, bounded-format optimizations. Runtime still uses zlib/TJpgDec."""
import hashlib
import importlib.metadata
from pathlib import Path
import struct
import zlib

import numpy as np
from PIL import Image


class Deflater:
    def __init__(self, cache):
        import zopfli.zlib
        if importlib.metadata.version('zopfli') != '0.4.3':
            raise ValueError('Install zopfli==0.4.3 for reproducible packing')
        self.zopfli = zopfli.zlib
        self.cache = Path(cache) / ('zopfli0.4.3-i10-zlib' + zlib.ZLIB_VERSION)
        self.cache.mkdir(parents=True, exist_ok=True)

    def compress(self, raw):
        raw = bytes(raw)
        path = self.cache / (hashlib.sha256(raw).hexdigest() + '.z')
        if path.exists():
            out = path.read_bytes()
            if zlib.decompress(out) != raw:
                raise ValueError('Invalid compression cache')
            return out
        out = min((zlib.compress(raw, 9), self.zopfli.compress(raw, numiterations=10)), key=len)
        if zlib.decompress(out) != raw:
            raise ValueError('Compression round trip failed')
        path.write_bytes(out)
        return out


def compact_audio(sections):
    """AUDT2: each index is original length:u7 + Opus TOC high bit:u1.

    The only admitted TOCs are 0x78/0xf8 and packet lengths 2..127. The exact
    original packet is reconstructed before Opus. Any other input fails closed.
    """
    table = sections['AUDT']
    version, count = struct.unpack_from('<HH', table)
    if version != 1 or len(table) != 4 + 28 * count:
        raise ValueError('Expected original AUDT1 for compact encoding')
    rows = bytearray(struct.pack('<HH', 2, count))
    index, data = bytearray(), bytearray()
    hashes = []
    for t in range(count):
        off, size, ix, packets, samples, rate, pre = struct.unpack_from('<7I', table, 4+t*28)
        new_off, new_ix = len(data), len(index)
        original = []
        for i in range(packets):
            n = struct.unpack_from('<H', sections['AUDI'], ix+i*2)[0]
            packet = sections['AUDP'][off:off+n]
            if len(packet) != n or not 2 <= n <= 127 or packet[0] not in (0x78, 0xf8):
                raise ValueError('Opus packet does not fit lossless compact envelope')
            index.append(n | (packet[0] & 128))
            data.extend(packet[1:]); off += n; original.append(packet)
        if off != struct.unpack_from('<I', table, 4+t*28)[0] + size:
            raise ValueError('Audio track length mismatch')
        restored = []
        pos = new_off
        for control in index[new_ix:new_ix+packets]:
            n = control & 127
            restored.append(bytes([0x78 | (control & 128)]) + data[pos:pos+n-1])
            pos += n-1
        if restored != original or pos != len(data):
            raise ValueError('Opus packet reconstruction differs')
        hashes.append(hashlib.sha256(b''.join(struct.pack('<H', len(p))+p for p in restored)).hexdigest())
        rows.extend(struct.pack('<7I', new_off, len(data)-new_off, new_ix, packets, samples, rate, pre))
    saved = len(sections['AUDI'])+len(sections['AUDP'])-len(index)-len(data)
    sections['AUDT'], sections['AUDI'], sections['AUDP'] = bytes(rows), bytes(index), bytes(data)
    return {'saved_bytes': saved, 'reconstructed_packet_sha256_by_track': hashes}


def optimize_indexed(sections, media, methods, compress, stage_w, stage_h):
    ports, faces = media.port_records, media.face_records
    pm = [np.zeros((h, w), bool) for o, n, w, h in ports]
    fm = [np.zeros((h, w), bool) for o, n, w, h in faces]

    def mark(mask, dx, dy, sx=0, sy=0, w=None, h=None):
        ih, iw = mask.shape
        w, h = iw if w is None else w, ih if h is None else h
        lx, ly = max(0, -dx, -sx), max(0, -dy, -sy)
        rx, ry = min(w, stage_w-dx, iw-sx), min(h, stage_h-dy, ih-sy)
        if rx > lx and ry > ly:
            mask[sy+ly:sy+ry, sx+lx:sx+rx] = True

    t = sections['SPCZ']
    count, blocks, per, reserved = struct.unpack_from('<HHHH', t)
    for block in range(blocks):
        off, n, rows, crc = struct.unpack_from('<IHHI', t, 8+block*12)
        raw = zlib.decompress(t[8+blocks*12+off:8+blocks*12+off+n])
        if len(raw) != rows*26 or zlib.crc32(raw) != crc:
            raise ValueError('Sprite block mismatch during indexed optimization')
        for src, w, h, x, y, op, patch, pw, ph, px, py, ix, iy, face in struct.iter_unpack('<HHHhhBBHHhhhhH', raw):
            if not op:
                continue
            mark(pm[src], x, y)
            if patch and face != 65535:
                mark(fm[face], px, py, -ix, -iy, pw, ph)
    stats = {}
    for table, blob, recs, masks, lookup in [
        ('PORT', 'PIMG', ports, pm, media.port_index),
        ('FACE', 'FIMG', faces, fm, media.face_index),
    ]:
        paths = sorted(lookup, key=lookup.get)
        data = bytearray()
        tab = bytearray(struct.pack('<H', len(recs)))
        before = len(sections[blob])
        modes = {}
        max_raw = 0
        for path, (off, n, w, h), mask in zip(paths, recs, masks):
            raw = bytearray(zlib.decompress(sections[blob][off:off+n]))
            if raw[:4] != b'MIR\x10' or len(raw) != 72+w*h:
                raise ValueError('Optimized profile expects MIR16 source')
            palette = np.frombuffer(raw, np.uint8, offset=8, count=64).reshape(16, 4)
            codes = np.frombuffer(raw, np.uint8, offset=72).reshape(h, w)
            aq = ((codes >> 4).astype(np.int32) + palette[codes & 15, 3]) & 15
            aq[~mask] = 0
            mode = methods.get(path, 'base')
            if mode in ('base', 'transpose'):
                zero = ((16-int(palette[0, 3])) & 15) << 4
                codes[~mask] = zero
                header = bytes(raw[:72])
            elif mode in ('fast16', 'median16'):
                im = Image.open(path).convert('RGBA').resize((w, h), Image.Resampling.LANCZOS)
                work = np.asarray(im).copy(); work[~mask] = 0
                if mode == 'fast16':
                    q = Image.fromarray(work).quantize(colors=16, method=Image.Quantize.FASTOCTREE)
                else:
                    visible = work[:, :, :3][(work[:, :, 3] >= 128) & mask]
                    if not len(visible):
                        visible = work[:, :, :3][(work[:, :, 3] > 0) & mask]
                    if not len(visible):
                        visible = np.zeros((1, 3), np.uint8)
                    pal = Image.fromarray(visible[None, :, :]).quantize(colors=16, method=Image.Quantize.MEDIANCUT)
                    q = Image.fromarray(work[:, :, :3]).quantize(palette=pal, dither=Image.Dither.NONE)
                idx = np.asarray(q, np.uint8)
                rgb = np.array(q.getpalette('RGB'), np.uint8).reshape(-1, 3)[:16]
                if len(rgb) < 16:
                    rgb = np.pad(rgb, ((0, 16-len(rgb)), (0, 0)))
                hist = np.bincount((idx.astype(np.int32)*16+aq).ravel(), minlength=256).reshape(16,16)
                pred = hist.argmax(axis=1).astype(np.uint8)
                codes = (idx.astype(np.uint16) | (((aq-pred[idx]) & 15).astype(np.uint16) << 4)).astype(np.uint8)
                header = b'MIR'+struct.pack('<BHH', 16, w, h)+np.concatenate([rgb, pred[:, None]], axis=1).tobytes()
            else:
                raise ValueError('Unknown indexed quality method')
            if mode != 'base':
                encoded = b'MIV'+header[3:]+codes.T.tobytes()
            else:
                encoded = header+codes.tobytes()
            if len(encoded) > 20480:
                raise ValueError('Indexed workspace bound exceeded')
            comp = compress(encoded)
            tab.extend(struct.pack('<IIHH', len(data), len(comp), w, h)); data.extend(comp)
            modes[mode] = modes.get(mode, 0)+1
            max_raw = max(max_raw, len(encoded))
        sections[table], sections[blob] = bytes(tab), bytes(data)
        stats[blob] = {'before': before, 'after': len(data), 'methods': modes, 'max_raw': max_raw}
    return stats
