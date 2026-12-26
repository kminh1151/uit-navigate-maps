#!/usr/bin/env python3
"""Buoc 4: dong goi 1 vung ban do de dua len app / the nho.

  python3 pack_region.py <thu_muc_goi> [--zip <ra.zip>]

- Ghi lai manifest.json: them danh sach file can chep + kich thuoc + CRC-32 (zlib) cua tung file.
  Node 2 kiem CRC TUNG FILE khi nhan qua Wi-Fi (firmware/lib/nav/map_store.cpp) -> file hong bi tu choi.
- Bo ebg.bin (chi la dau vao cua ch_build, thiet bi khong can) khoi danh sach.
- --zip: nen thanh 1 file .zip de dang len GitHub Releases (app tai ve, giai nen roi chep sang man hinh).
Thu tu khoa trong manifest duoc giu co dinh (format, version, id, name, osm_date, bbox, ... , files) vi bo doc JSON
toi gian tren ESP32 tim khoa theo thu tu xuat hien.
"""
import sys, os, json, zlib, zipfile, argparse, hashlib

FILES = ['seg.bin', 'geom.bin', 'junc.bin', 'names.bin', 'grid.bin', 'chnode.bin', 'ch.bin', 'conds.bin',
         'cc.bin', 'search.bin', 'area.bin', 'ovw.bin']


def crc_file(p):
    c = 0
    with open(p, 'rb') as f:
        while True:
            b = f.read(1 << 20)
            if not b:
                return c & 0xFFFFFFFF
            c = zlib.crc32(b, c)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pkg')
    ap.add_argument('--zip')
    a = ap.parse_args()
    man = json.load(open(os.path.join(a.pkg, 'manifest.json'), encoding='utf-8'))
    files = []
    for n in FILES:
        p = os.path.join(a.pkg, n)
        if not os.path.exists(p):
            sys.exit('thieu file ' + n + ' (chay du build_graph.py va ch_build truoc)')
        files.append({'name': n, 'size': os.path.getsize(p), 'crc32': crc_file(p)})
    # ch.bin / cc.bin phai khop chnode.bin (cung so cung) - kiem nhanh header
    import struct
    with open(os.path.join(a.pkg, 'ch.bin'), 'rb') as f:
        hdr = struct.unpack('<8I', f.read(32))
    with open(os.path.join(a.pkg, 'chnode.bin'), 'rb') as f:
        cn = struct.unpack('<3I', f.read(12))
    if hdr[2] != cn[1] and hdr[2] != cn[2]:
        print('CANH BAO: so nut trong ch.bin (%d) khac chnode.bin %s -> chay lai ch_build' % (hdr[2], cn), file=sys.stderr)
    order = ['format', 'version', 'id', 'name', 'osm_date', 'bbox']
    out = {k: man[k] for k in order}
    for k, v in man.items():
        if k not in out and k != 'files':
            out[k] = v
    out['total_bytes'] = sum(f['size'] for f in files)
    out['files'] = files
    txt = json.dumps(out, ensure_ascii=False, indent=1)
    if len(txt.encode('utf-8')) >= 3000:   # bo dem doc manifest tren ESP32 = 3072 byte
        out.pop('restrictions', None); out.pop('log', None); out.pop('profile', None)
        txt = json.dumps(out, ensure_ascii=False, indent=1)
    open(os.path.join(a.pkg, 'manifest.json'), 'w', encoding='utf-8').write(txt)
    print('manifest: %d file, %.1f MB, %d byte JSON' % (len(files), out['total_bytes'] / 1e6, len(txt.encode('utf-8'))))
    if a.zip:
        with zipfile.ZipFile(a.zip, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            z.write(os.path.join(a.pkg, 'manifest.json'), 'manifest.json')
            for f in files:
                z.write(os.path.join(a.pkg, f['name']), f['name'])
        h = hashlib.sha256(open(a.zip, 'rb').read()).hexdigest()
        print('zip: %s %.1f MB sha256 %s' % (a.zip, os.path.getsize(a.zip) / 1e6, h))


if __name__ == '__main__':
    main()
