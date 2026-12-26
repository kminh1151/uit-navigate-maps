#!/usr/bin/env python3
"""Tao goi ban do vung tu du lieu OpenStreetMap (Geofabrik), dong goi .zip + danh muc regions.json cho app.

  python3 build_region.py hcm dng                 # chi 2 vung
  python3 build_region.py --all                   # ca nuoc: 34 tinh/thanh + goi TP.HCM noi thanh cu
  python3 build_region.py --all --shard 2/5       # chia viec cho nhieu may (GitHub Actions chay 5 may song song)
  python3 build_region.py --merge dist1/regions.json dist2/regions.json --out dist   # gop danh muc cac may
  python3 build_region.py hcm --pbf vietnam-latest.osm.pbf --out dist --base-url https://github.com/<ban>/<repo>/releases/download/maps-2026-01

Can: Python 3.9+ (pip install osmium numpy), g++. Nen co them osmium-tool (apt install osmium-tool): cat truoc file PBF
ca nuoc thanh tung vung trong 1 lan doc (nhanh hon chuc lan so voi doc ca nuoc bang Python cho tung vung).
Tung buoc moi vung: (khung bao that tu ranh gioi tinh tren OSM) -> cat PBF -> extract.py -> build_graph.py
  -> ch_build (C++, tu kiem 300 truy van) -> pack_region.py -> .zip
Danh muc regions.json: ten, ten cu / noi noi tieng (aliases), khung bao, kich thuoc, SHA-256 -> app tim goi theo ten dia diem.
"""
import argparse, json, os, subprocess, sys, hashlib, datetime, urllib.request, shutil, re, unicodedata, math

HERE = os.path.dirname(os.path.abspath(__file__))
PBF_URL = 'https://download.geofabrik.de/asia/vietnam-latest.osm.pbf'
MARGIN_KM = 3.0      # rong khung bao ra ngoai ranh gioi tinh, de khong cat duong o bien


def run(cmd):
    print('$', ' '.join(cmd), flush=True)
    subprocess.run(cmd, check=True)


def norm_vi(s):
    s = s.replace('đ', 'd').replace('Đ', 'D')
    s = unicodedata.normalize('NFD', s)
    s = ''.join(c for c in s if unicodedata.category(c) != 'Mn')
    s = re.sub(r'[^0-9a-zA-Z ]+', ' ', s).lower()
    s = re.sub(r'^(tinh|thanh pho|tp) ', '', re.sub(r'\s+', ' ', s).strip())
    return s


def osm_date(pbf):
    """ngay du lieu: lay tu header PBF (osmosis_replication_timestamp), du phong = ngay sua file"""
    try:
        import osmium
        h = osmium.io.Reader(pbf, osmium.osm.osm_entity_bits.NOTHING).header()
        ts = h.get('osmosis_replication_timestamp')
        if ts:
            return ts[:10]
    except Exception:
        pass
    return datetime.date.fromtimestamp(os.path.getmtime(pbf)).isoformat()


def admin_bboxes(pbf, work):
    """Khung bao cua tung ranh gioi tinh (boundary=administrative, admin_level=4) tren OSM: {ten da chuan hoa: [lat0,lon0,lat1,lon1]}.
    Dung duoc ca khi OSM con 63 tinh cu hay da 34 tinh moi: regions.json liet ke ca ten moi lan ten cu."""
    import osmium
    src = pbf
    if shutil.which('osmium'):
        src = os.path.join(work, 'admin4.osm.pbf')
        if not os.path.exists(src):
            run(['osmium', 'tags-filter', '--overwrite', '-o', src, pbf, 'r/boundary=administrative'])
    # Luot 1: cac relation ranh gioi tinh + danh sach way thanh vien. Luot 2: khung bao tung way (can toa do node).
    # Khong ghep vong kin (area) vi file da cat theo vung co the thieu vai way o ria -> van lay duoc khung bao.
    rels = []

    class R(osmium.SimpleHandler):
        def relation(self, r):
            t = r.tags
            if t.get('admin_level') == '4' and t.get('boundary') == 'administrative':
                names = [t.get(k) for k in ('name', 'name:vi', 'official_name', 'old_name') if t.get(k)]
                rels.append((names, [m.ref for m in r.members if m.type == 'w']))
    R().apply_file(src)
    need = {w for _, ws in rels for w in ws}
    wb = {}

    class W(osmium.SimpleHandler):
        def way(self, w):
            if w.id not in need:
                return
            la = [n.lat for n in w.nodes if n.location.valid()]; lo = [n.lon for n in w.nodes if n.location.valid()]
            if la:
                wb[w.id] = (min(la), min(lo), max(la), max(lo))
    W().apply_file(src, locations=True)
    out = {}
    for names, ws in rels:
        bs = [wb[w] for w in ws if w in wb]
        if not bs:
            continue
        b = [min(x[0] for x in bs), min(x[1] for x in bs), max(x[2] for x in bs), max(x[3] for x in bs)]
        for v in names:
            key = norm_vi(v); o = out.get(key)
            out[key] = b if o is None else [min(o[0], b[0]), min(o[1], b[1]), max(o[2], b[2]), max(o[3], b[3])]
    print(f'ranh gioi tinh tren OSM: {len(out)} ten', flush=True)
    return out


def region_bbox(r, adm):
    """Khung bao = khung ghi tay, noi rong theo ranh gioi tinh tren OSM (ten moi + ten cu) cong MARGIN_KM neu ranh gioi vuot ra ngoai."""
    got = [adm[norm_vi(n)] for n in r.get('osm', []) if norm_vi(n) in adm]
    if not got:
        return r['bbox'], 'ghi tay'
    la0 = min(b[0] for b in got); lo0 = min(b[1] for b in got); la1 = max(b[2] for b in got); lo1 = max(b[3] for b in got)
    # dao xa lam khung bao qua rong (vd Truong Sa thuoc Khanh Hoa): chan bang khung ghi tay + 0,5 do
    hb = r['bbox']
    la0 = max(la0, hb[0] - 0.5); lo0 = max(lo0, hb[1] - 0.5); la1 = min(la1, hb[2] + 0.5); lo1 = min(lo1, hb[3] + 0.5)
    dlat = MARGIN_KM / 111.0; dlon = MARGIN_KM / (111.0 * math.cos(math.radians((la0 + la1) / 2)))
    la0 -= dlat; lo0 -= dlon; la1 += dlat; lo1 += dlon
    # Chi NOI RONG khung ghi tay (sua cho ghi tay thieu), khong bao gio thu nho: OSM con thieu / con ten tinh cu khac
    # thi van du vung. Doi lai goi co the lon hon can mot chut.
    return [round(min(la0, hb[0]), 5), round(min(lo0, hb[1]), 5), round(max(la1, hb[2]), 5), round(max(lo1, hb[3]), 5)], f'ghi tay + ranh gioi OSM ({len(got)})'


def cut_one(pbf, r, work):
    """Cat PBF ca nuoc lay 1 vung (osmium-tool). Cat TUNG VUNG ngay truoc khi lam (khong cat het mot luc):
    cat 7 vung lon cung luc voi complete_ways ton qua nhieu RAM -> may GitHub Actions bi tat giua chung."""
    if not shutil.which('osmium'):
        return pbf
    b = r['_bbox']; out = os.path.join(work, f"{r['id']}_cut.osm.pbf")
    run(['osmium', 'extract', '--overwrite', '--strategy', 'complete_ways', '-b', f'{b[1]},{b[0]},{b[3]},{b[2]}', '-o', out, pbf])
    return out


def precut(pbf, regions, work):
    """Cat PBF ca nuoc thanh tung vung trong 1 lan doc bang osmium-tool. Tra ve {id: duong dan pbf vung} (rong neu khong co osmium)."""
    if not shutil.which('osmium'):
        return {}
    cfg = {'directory': work, 'extracts': []}
    outs = {}
    for r in regions:
        b = r['_bbox']; p = f"{r['id']}_cut.osm.pbf"
        cfg['extracts'].append({'output': p, 'bbox': [b[1], b[0], b[3], b[2]]})   # osmium: lon0, lat0, lon1, lat1
        outs[r['id']] = os.path.join(work, p)
    cp = os.path.join(work, 'extracts.json'); json.dump(cfg, open(cp, 'w'))
    run(['osmium', 'extract', '--overwrite', '--strategy', 'complete_ways', '-c', cp, pbf])
    return outs


def merge_catalogs(paths, out_dir, order):
    cat = {'version': 1, 'regions': [], 'updated': datetime.date.today().isoformat()}
    for p in paths:
        for e in json.load(open(p, encoding='utf-8')).get('regions', []):
            cat['regions'] = [x for x in cat['regions'] if x['id'] != e['id']] + [e]
    cat['regions'].sort(key=lambda x: order.index(x['id']) if x['id'] in order else 999)
    os.makedirs(out_dir, exist_ok=True)
    json.dump(cat, open(os.path.join(out_dir, 'regions.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print(f'danh muc: {len(cat["regions"])} vung -> {out_dir}/regions.json')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('ids', nargs='*')
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--shard', default='1/1', help='k/n: chi lam phan thu k trong n phan (chia deu theo thu tu trong regions.json)')
    ap.add_argument('--merge', nargs='+', help='gop nhieu regions.json (tu cac may) thanh 1')
    ap.add_argument('--pbf', default='vietnam-latest.osm.pbf')
    ap.add_argument('--out', default='dist')
    ap.add_argument('--work', default='work')
    ap.add_argument('--base-url', default='', help='duong dan thu muc chua cac file .zip tren mang (GitHub Releases)')
    a = ap.parse_args()
    cfg = json.load(open(os.path.join(HERE, 'regions.json'), encoding='utf-8'))['regions']
    order = [c['id'] for c in cfg]
    if a.merge:
        return merge_catalogs(a.merge, a.out, order)
    want = [r for r in cfg if a.all or r['id'] in a.ids]
    k, n = (int(x) for x in a.shard.split('/'))
    want = [r for i, r in enumerate(want) if i % n == k - 1]
    if not want:
        sys.exit('chon vung: ' + ', '.join(order) + '  (hoac --all)')
    os.makedirs(a.out, exist_ok=True); os.makedirs(a.work, exist_ok=True)
    if not os.path.exists(a.pbf):
        print('tai', PBF_URL); urllib.request.urlretrieve(PBF_URL, a.pbf)
    date = osm_date(a.pbf)
    try:
        adm = admin_bboxes(a.pbf, a.work)
    except Exception as e:
        print('khong doc duoc ranh gioi tinh, dung khung ghi tay:', e); adm = {}
    for r in want:
        r['_bbox'], src = region_bbox(r, adm)
        print(f"{r['id']:7s} khung bao {r['_bbox']} ({src})", flush=True)
    cuts = {}
    chb = os.path.join(a.work, 'ch_build')
    if not os.path.exists(chb):
        run(['g++', '-O3', '-march=native', '-std=c++17', os.path.join(HERE, 'ch_build.cpp'), '-o', chb])
    cat_path = os.path.join(a.out, 'regions.json')
    failed = []
    for r in want:
        try:
            build_one(a, r, cuts, chb, cat_path, order, date)
        except Exception as e:   # 1 vung loi khong lam hong ca phan viec
            print(f"LOI vung {r['id']}: {e}", flush=True); failed.append(r['id'])
            shutil.rmtree(os.path.join(a.work, r['id']), ignore_errors=True); shutil.rmtree(os.path.join(a.work, r['id'] + '_extract'), ignore_errors=True)
            c = cuts.get(r['id'])
            if c and c != a.pbf and os.path.exists(c): os.remove(c)
    if failed: print('CAC VUNG LOI:', ', '.join(failed), flush=True)
    if len(failed) == len(want): sys.exit(1)


def build_one(a, r, cuts, chb, cat_path, order, date):
    rid = r['id']; ex = os.path.join(a.work, rid + '_extract'); pkg = os.path.join(a.work, rid)
    shutil.rmtree(pkg, ignore_errors=True)
    catalog = json.load(open(cat_path, encoding='utf-8')) if os.path.exists(cat_path) else {'version': 1, 'regions': []}
    b = r['_bbox']
    cuts[rid] = cut_one(a.pbf, r, a.work)
    run([sys.executable, os.path.join(HERE, 'extract.py'), cuts[rid], ex, '--bbox', ','.join(str(x) for x in b)])
    run([sys.executable, os.path.join(HERE, 'build_graph.py'), ex, pkg, '--id', rid, '--name', r['name'], '--osm-date', date])
    run([chb, pkg, '300'])     # xay CH + tu kiem 300 truy van ngau nhien so voi Dijkstra (phai 0 sai)
    os.remove(os.path.join(pkg, 'ebg.bin')) if os.path.exists(os.path.join(pkg, 'ebg.bin')) else None
    z = os.path.join(a.out, f'{rid}.zip')
    run([sys.executable, os.path.join(HERE, 'pack_region.py'), pkg, '--zip', z])
    man = json.load(open(os.path.join(pkg, 'manifest.json'), encoding='utf-8'))
    # file tim kiem rieng (vai MB): app tai ve dien thoai de tim dia diem offline cho ban do DA CO tren the man hinh,
    # khong phai tai lai ca goi / cam the vao dien thoai
    sb = os.path.join(a.out, f'{rid}.search.bin'); shutil.copyfile(os.path.join(pkg, 'search.bin'), sb)
    ent = {'id': rid, 'name': r['name'], 'osm_date': date, 'bbox': man['bbox'], 'total_bytes': man['total_bytes'],
           'zip_bytes': os.path.getsize(z), 'sha256': hashlib.sha256(open(z, 'rb').read()).hexdigest(),
           'zip_url': (a.base_url.rstrip('/') + '/' if a.base_url else '') + f'{rid}.zip', 'note': r.get('note', ''),
           'aliases': r.get('aliases', []),
           'search_url': (a.base_url.rstrip('/') + '/' if a.base_url else '') + f'{rid}.search.bin', 'search_bytes': os.path.getsize(sb),
           'search_sha256': hashlib.sha256(open(sb, 'rb').read()).hexdigest()}
    catalog['regions'] = [x for x in catalog['regions'] if x['id'] != rid] + [ent]
    catalog['regions'].sort(key=lambda x: order.index(x['id']) if x['id'] in order else 999)
    catalog['updated'] = datetime.date.today().isoformat()
    json.dump(catalog, open(cat_path, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    shutil.rmtree(pkg, ignore_errors=True); shutil.rmtree(ex, ignore_errors=True)   # GitHub Actions chi co ~14 GB dia
    if cuts.get(rid) not in (None, a.pbf) and os.path.exists(cuts[rid]): os.remove(cuts[rid])
    print(f'XONG {rid}: {ent["total_bytes"]/1e6:.0f} MB tren the, {ent["zip_bytes"]/1e6:.0f} MB tai ve', flush=True)


if __name__ == '__main__':
    main()
