#!/usr/bin/env python3
"""Buoc 2: du lieu trung gian -> goi ban do (tru file CH do C++ tao).

Ket qua trong thu muc goi:
  seg.bin   bang doan duong (giua 2 nga re)      geom.bin  toa do tung diem (1e-7 do)
  junc.bin  bang nga re + danh sach cung di ra   names.bin ten duong (UTF-8)
  grid.bin  luoi o ~450 m -> doan duong trong o  area.bin  song/ho/cong vien (da don gian)
  ovw.bin   duong lon da don gian (zoom xa)      search.bin tim kiem dia diem / so nha / ten duong
  chnode.bin nut CH -> cung goc                  ebg.bin   do thi theo cung (dau vao cho ch_build)
  manifest.json
Dinh dang chi tiet: firmware/lib/nav/smap_format.h (2 ben phai khop nhau).
"""
import sys, json, math, struct, argparse, unicodedata, os, re
from collections import defaultdict
import numpy as np
import profile as P

E7 = 1e7
R_EARTH = 6371008.8


def hav(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp = p2 - p1; dl = math.radians(lon2 - lon1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * R_EARTH * math.asin(min(1, math.sqrt(a)))


def bearing(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2); dl = math.radians(lon2 - lon1)
    y = math.sin(dl) * math.cos(p2); x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return (math.degrees(math.atan2(y, x)) + 360) % 360


def hilbert(x, y, order=16):
    d = 0; s = 1 << (order - 1)
    while s > 0:
        rx = 1 if (x & s) else 0; ry = 1 if (y & s) else 0
        d += s * s * ((3 * rx) ^ ry)
        if ry == 0:
            if rx == 1:
                x = s - 1 - x; y = s - 1 - y
            x, y = y, x
        s >>= 1
    return d


def norm_vi(s):
    """bo dau tieng Viet de tim kiem: 'Nguyễn Thị Minh Khai' -> 'nguyen thi minh khai'"""
    s = s.replace('đ', 'd').replace('Đ', 'D')
    s = unicodedata.normalize('NFD', s)
    s = ''.join(c for c in s if unicodedata.category(c) != 'Mn')
    s = re.sub(r'[^0-9a-zA-Z ]+', ' ', s).lower()
    return re.sub(r'\s+', ' ', s).strip()


def dp_simplify(pts, tol_m):
    if len(pts) <= 2:
        return pts
    lat0 = math.radians(pts[0][0]); kx = 111320 * math.cos(lat0); ky = 110540
    xy = [((p[1]) * kx, p[0] * ky) for p in pts]
    keep = [False] * len(pts); keep[0] = keep[-1] = True
    st = [(0, len(pts) - 1)]
    while st:
        i, j = st.pop()
        ax, ay = xy[i]; bx, by = xy[j]; dx, dy = bx - ax, by - ay; L = dx * dx + dy * dy
        best, bi = -1, -1
        for k in range(i + 1, j):
            px, py = xy[k]
            if L == 0:
                d = math.hypot(px - ax, py - ay)
            else:
                t = max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / L))
                d = math.hypot(px - ax - t * dx, py - ay - t * dy)
            if d > best:
                best, bi = d, k
        if best > tol_m:
            keep[bi] = True; st.append((i, bi)); st.append((bi, j))
    return [p for p, k in zip(pts, keep) if k]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('extract_dir'); ap.add_argument('out_dir')
    ap.add_argument('--name', default='TP. Hồ Chí Minh'); ap.add_argument('--id', default='hcm')
    ap.add_argument('--osm-date', default='')
    args = ap.parse_args()
    os.makedirs(args.out_dir, exist_ok=True)
    z = np.load(args.extract_dir + '/osm_extract.npz')
    J = json.load(open(args.extract_dir + '/osm_extract.json', encoding='utf-8'))
    node_ids = z['node_ids']; node_ll = z['node_ll']
    way_ids = z['way_ids']; way_lens = z['way_lens']; way_flat = z['way_flat']
    signals = set(np.searchsorted(node_ids, z['signals'][np.isin(z['signals'], node_ids)]).tolist())
    tags = J['way_tags']
    offs = np.concatenate([[0], np.cumsum(way_lens)])
    way_nodes = [np.searchsorted(node_ids, way_flat[offs[i]:offs[i + 1]]).tolist() for i in range(len(way_ids))]
    wid2idx = {int(w): i for i, w in enumerate(way_ids)}
    log = {}

    # ---------- 1. duong xe may di duoc + dieu kien theo gio cua ca con duong ----------
    conds = []          # dieu kien: list cac o 15 phut
    cond_key = {}

    def cond_id(slots):
        k = tuple(sorted(slots))
        if k not in cond_key:
            cond_key[k] = len(conds); conds.append(set(slots))
        return cond_key[k]

    routable = [False] * len(tags); wdir = [0] * len(tags); wcond_off = [None] * len(tags); wcond_on = [None] * len(tags)
    for i, t in enumerate(tags):
        acc = P.moto_access(t)
        cv = t.get('motorcycle:conditional') or t.get('access:conditional')
        if cv:
            for val, sl in P.parse_conditional(cv):
                if val in P.NO and acc:
                    wcond_off[i] = cond_id(sl)          # bi cam trong khung gio nay
                elif val in P.YES and not acc:
                    acc = True; wcond_off[i] = cond_id(set(range(P.NSLOT)) - sl)   # chi mo trong khung gio
        routable[i] = acc
        wdir[i] = P.oneway_dir(t)
    # ---------- 2. nga re (junction) ----------
    use = defaultdict(int)
    for i, ns in enumerate(way_nodes):
        if not routable[i]:
            continue
        for k, n in enumerate(ns):
            use[n] += 2 if (k == 0 or k == len(ns) - 1) else 1
    jset = {n for n, c in use.items() if c >= 2}
    # ---------- 3. cat duong thanh doan ----------
    segs = []   # dict
    for i, ns in enumerate(way_nodes):
        t = tags[i]
        if routable[i]:
            cut = [k for k, n in enumerate(ns) if n in jset]
            if not cut or cut[0] != 0:
                cut = [0] + cut
            if cut[-1] != len(ns) - 1:
                cut.append(len(ns) - 1)
            parts = [(cut[k], cut[k + 1]) for k in range(len(cut) - 1)]
        else:
            parts = [(0, len(ns) - 1)]
        for s, e in parts:
            pts = ns[s:e + 1]
            if len(pts) < 2:
                continue
            segs.append({'way': i, 'nodes': pts, 'rout': routable[i]})
    # thu tu Hilbert theo trung diem doan -> doc the nho gan nhau
    lat_min, lon_min = node_ll[:, 0].min(), node_ll[:, 1].min()
    lat_max, lon_max = node_ll[:, 0].max(), node_ll[:, 1].max()
    def hkey(sg):
        m = sg['nodes'][len(sg['nodes']) // 2]
        la, lo = node_ll[m]
        x = int((lo - lon_min) / (lon_max - lon_min + 1e-9) * 65535); y = int((la - lat_min) / (lat_max - lat_min + 1e-9) * 65535)
        return (0 if sg['rout'] else 1, hilbert(x, y))
    segs.sort(key=hkey)
    nrout = sum(1 for s in segs if s['rout'])
    # nga re: chi cac nut dau/cuoi cua doan xe may di duoc, sap Hilbert
    jl = sorted({sg['nodes'][0] for sg in segs[:nrout]} | {sg['nodes'][-1] for sg in segs[:nrout]},
                key=lambda n: hilbert(int((node_ll[n][1] - lon_min) / (lon_max - lon_min + 1e-9) * 65535),
                                      int((node_ll[n][0] - lat_min) / (lat_max - lat_min + 1e-9) * 65535)))
    jidx = {n: k for k, n in enumerate(jl)}
    # ten duong
    names = ['']; name_id = {'': 0}
    def nid(s):
        if s not in name_id:
            name_id[s] = len(names); names.append(s)
        return name_id[s]
    # ---------- 4. thong tin tung doan ----------
    geom = []
    for sid, sg in enumerate(segs):
        t = tags[sg['way']]; ns = sg['nodes']
        L = 0.0; ll = [node_ll[n] for n in ns]
        for k in range(len(ll) - 1):
            L += hav(ll[k][0], ll[k][1], ll[k + 1][0], ll[k + 1][1])
        sg['len'] = L
        sg['geom_off'] = len(geom); geom.extend((int(round(p[0] * E7)), int(round(p[1] * E7))) for p in ll)
        hw = t.get('highway')
        sg['cls'] = P.CLASS.get(hw, 7)
        nm = t.get('name') or t.get('ref') or ''
        sg['name'] = nid(nm)
        sig_inside = sum(1 for n in ns[1:-1] if n in signals)
        v = P.speed_kmh(t) / 3.6
        tsec = L / v + sig_inside * P.SIGNAL_PENALTY_DS / 10
        d = wdir[sg['way']] if sg['rout'] else 0
        sg['fwd'] = sg['rout'] and d >= 0
        sg['bwd'] = sg['rout'] and d <= 0
        sg['time'] = max(1, int(round(tsec * 10)))
        fl = 0
        if sg['fwd']: fl |= 1
        if sg['bwd']: fl |= 2
        if t.get('bridge') and t.get('bridge') != 'no': fl |= 4
        if t.get('tunnel') and t.get('tunnel') != 'no': fl |= 8
        if t.get('junction') in ('roundabout', 'circular'): fl |= 16
        if hw and hw.endswith('_link'): fl |= 32
        if sg['rout']: fl |= 64
        if not P.moto_access(t) and sg['rout']: fl |= 128   # chi mo theo gio
        sg['flags'] = fl
        try:
            sg['layer'] = max(-5, min(5, int(t.get('layer', '1' if fl & 4 else '0'))))
        except ValueError:
            sg['layer'] = 0
        sg['jA'] = jidx.get(ns[0], 0xFFFFFFFF) if sg['rout'] else 0xFFFFFFFF
        sg['jB'] = jidx.get(ns[-1], 0xFFFFFFFF) if sg['rout'] else 0xFFFFFFFF
        sg['cond_off'] = wcond_off[sg['way']] if sg['rout'] else None
        # huong o 2 dau (de tinh goc re)
        sg['bA'] = bearing(ll[0][0], ll[0][1], ll[min(len(ll) - 1, 1)][0], ll[min(len(ll) - 1, 1)][1])
        sg['bB'] = bearing(ll[-2][0], ll[-2][1], ll[-1][0], ll[-1][1])
        # huong on dinh hon: lay diem cach dau ~15 m
        def far_bearing(seq):
            acc = 0
            for k in range(1, len(seq)):
                acc += hav(seq[k - 1][0], seq[k - 1][1], seq[k][0], seq[k][1])
                if acc >= 15 or k == len(seq) - 1:
                    return bearing(seq[0][0], seq[0][1], seq[k][0], seq[k][1])
        sg['bA'] = far_bearing(ll)
        sg['bB'] = (far_bearing(ll[::-1]) + 180) % 360
    # ---------- 5. cung (arc) va nga re ----------
    NS = len(segs)
    arc_ok = [False] * (2 * NS)
    out_arcs = defaultdict(list); in_arcs = defaultdict(list)
    def tail(a):
        s = segs[a >> 1]; return s['jA'] if (a & 1) == 0 else s['jB']
    def head(a):
        s = segs[a >> 1]; return s['jB'] if (a & 1) == 0 else s['jA']
    def arc_bear_start(a):
        s = segs[a >> 1]; return s['bA'] if (a & 1) == 0 else (s['bB'] + 180) % 360
    def arc_bear_end(a):
        s = segs[a >> 1]; return s['bB'] if (a & 1) == 0 else (s['bA'] + 180) % 360
    for sid in range(nrout):
        s = segs[sid]
        if s['fwd']:
            arc_ok[2 * sid] = True
        if s['bwd']:
            arc_ok[2 * sid + 1] = True
        for a in (2 * sid, 2 * sid + 1):
            if arc_ok[a]:
                out_arcs[tail(a)].append(a); in_arcs[head(a)].append(a)
    # cung cua tung con duong o tung nga re
    way_arcs_in = defaultdict(list); way_arcs_out = defaultdict(list)    # (way, junc) -> arcs
    for sid in range(nrout):
        w = segs[sid]['way']
        for a in (2 * sid, 2 * sid + 1):
            if arc_ok[a]:
                way_arcs_in[(w, head(a))].append(a); way_arcs_out[(w, tail(a))].append(a)
    # ---------- 6. luat cam re ----------
    forbid = defaultdict(list)    # (a,b) -> [cond ids]  (-1 = luon cam)
    ALWAYS = -1
    vw_restr = []
    st = defaultdict(int)
    def applies(tg):
        """-> (kind, cond) ; kind None neu khong ap dung cho xe may"""
        ex = (tg.get('except') or '').lower()
        exm = any(x in ex for x in ('motorcycle', 'moped'))
        if 'restriction:motorcycle' in tg:
            return tg['restriction:motorcycle'], ALWAYS
        if 'restriction' in tg and not exm:
            return tg['restriction'], ALWAYS
        if 'restriction:conditional' in tg and not exm:
            pc = P.parse_conditional(tg['restriction:conditional'])
            if pc:
                return pc[0][0], cond_id(pc[0][1])
            st['dk_khong_doc_duoc'] += 1
        return None, None
    for r in J['restrictions']:
        kind, cnd = applies(r['tags'])
        if not kind:
            st['khong_ap_dung_xe_may'] += 1; continue
        if r['from'] not in wid2idx or r['to'] not in wid2idx:
            st['ngoai_vung'] += 1; continue
        wf, wt = wid2idx[r['from']], wid2idx[r['to']]
        if r['via_node'] is not None:
            vi = np.searchsorted(node_ids, r['via_node'])
            if vi >= len(node_ids) or node_ids[vi] != r['via_node'] or vi not in jidx:
                st['nut_via_loi'] += 1; continue
            jv = jidx[vi]
            A = way_arcs_in.get((wf, jv), []); B = way_arcs_out.get((wt, jv), [])
            if not A or (kind.startswith('only') and not B):
                st['khong_khop'] += 1; continue
            for a in A:
                for b in out_arcs[jv]:
                    hit = (b in B)
                    if (kind.startswith('no') and hit) or (kind.startswith('only') and not hit):
                        forbid[(a, b)].append(cnd)
            st['qua_nut'] += 1
        else:
            vw_restr.append((r, kind, cnd, wf, wt))
    # ---------- 7. danh sach re + chi phi ----------
    turns = defaultdict(list)    # a -> [(b, cost_ds, conds)]
    def turn_cost(a, b, j):
        if (a >> 1) == (b >> 1):
            deg = len({x >> 1 for x in out_arcs[j]} | {x >> 1 for x in in_arcs[j]})
            return 50 if deg <= 1 else 300       # quay dau: cuoi hem 5 s, nga re 30 s
        d = (arc_bear_start(b) - arc_bear_end(a) + 540) % 360 - 180   # >0 re phai
        sig = jl[j] in signals
        if abs(d) < 30:
            c = 0; sp = 150
        elif d > 0:
            c = 30 if d < 135 else 120; sp = 80
        else:
            c = 80 if d > -135 else 150; sp = 200
        return c + (sp if sig else 0)
    nturn = 0
    for j, ins in in_arcs.items():
        for a in ins:
            for b in out_arcs[j]:
                cl = forbid.get((a, b), [])
                if ALWAYS in cl:
                    continue
                turns[a].append((b, turn_cost(a, b, j), sorted(set(cl))))
                nturn += 1
    # ---------- 8. cam re qua doan duong (via way): ban sao cung ----------
    copies = []        # [(arc goc)]
    copy_out = {}      # copy idx -> list (b, cost, conds)
    trie = {}          # (parent_key, arc) -> copy idx ; parent_key = ('A', a) hoac ('C', idx)
    def find_chain(a, wvia, wt):
        """BFS tu head(a) theo cac cung thuoc cac duong via toi khi gap duong 'to'."""
        start = head(a)
        from collections import deque
        q = deque([(start, [])]); seen = {start}
        while q:
            j, path = q.popleft()
            if len(path) > 12:
                continue
            if path and way_arcs_out.get((wt, j)):
                return path, j
            for b in out_arcs[j]:
                if segs[b >> 1]['way'] in wvia and head(b) not in seen:
                    seen.add(head(b)); q.append((head(b), path + [b]))
        return None, None
    for r, kind, cnd, wf, wt in vw_restr:
        wvia = {wid2idx[w] for w in r['via_ways'] if w in wid2idx}
        if len(wvia) != len(r['via_ways']):
            st['via_duong_ngoai_vung'] += 1; continue
        done = False
        for wf_j in {head(x) for x in range(0)}:
            pass
        # cung 'from' di vao duong via
        cand = [a for (w, j), arcs in way_arcs_in.items() if w == wf for a in arcs]
        for a in cand:
            if not any(segs[b >> 1]['way'] in wvia for b in out_arcs[head(a)]):
                continue
            chain, jl_end = find_chain(a, wvia, wt)
            if not chain:
                continue
            B = way_arcs_out[(wt, jl_end)]
            key = ('A', a)
            for k, v in enumerate(chain):
                tk = (key, v)
                if tk not in trie:
                    trie[tk] = len(copies); copies.append(v)
                    copy_out[trie[tk]] = [(b, c, list(cl)) for (b, c, cl) in turns[v]]
                key = ('C', trie[tk])
            last = key[1]
            for idx, (b, c, cl) in enumerate(copy_out[last]):
                hit = b in B
                if (kind.startswith('no') and hit) or (kind.startswith('only') and not hit):
                    copy_out[last][idx] = (b, c, cl + [cnd])
            done = True
        st['qua_duong' if done else 'qua_duong_khong_khop'] += 1
    # noi cac ban sao vao do thi: nut CH = cung hop le + ban sao
    node_arc = [a for a in range(2 * NS) if arc_ok[a]]
    arc2node = {a: i for i, a in enumerate(node_arc)}
    copy_node = [len(node_arc) + i for i in range(len(copies))]
    child = defaultdict(dict)   # parent_key -> {arc: copy}
    for (pk, v), ci in trie.items():
        child[pk][v] = ci
    def arc_time(a):
        return segs[a >> 1]['time']
    edges = []   # (u, v, w, conds)
    def emit(u_node, u_arc, outs, pk):
        for b, c, cl in outs:
            cl = [x for x in cl]
            if -1 in cl:
                continue
            tgt = copy_node[child[pk][b]] if b in child.get(pk, {}) else arc2node[b]
            edges.append((u_node, tgt, arc_time(u_arc) + c, cl))
    for a in node_arc:
        emit(arc2node[a], a, turns[a], ('A', a))
    for ci, v in enumerate(copies):
        emit(copy_node[ci], v, copy_out[ci], ('C', ci))
    # cung bi cam theo gio (ca con duong) -> moi canh di ra tu cung do mang dieu kien
    for k, (u, v, w, cl) in enumerate(edges):
        au = node_arc[u] if u < len(node_arc) else copies[u - len(node_arc)]
        av = node_arc[v] if v < len(node_arc) else copies[v - len(node_arc)]
        extra = [segs[x >> 1]['cond_off'] for x in (au, av) if segs[x >> 1]['cond_off'] is not None]
        if extra:
            edges[k] = (u, v, w, sorted(set(cl + extra)))
    # ---------- 9. dieu kien theo gio: ghi bitmap 672 o / dieu kien (thiet bi tinh tap dang hieu luc) ----------
    used_conds = sorted({c for e in edges for c in e[3]})
    log['dieu_kien_dung'] = len(used_conds)
    log['luot_re_co_dieu_kien'] = sum(1 for e in edges if e[3])
    # ---------- 10. ghi file ----------
    out = args.out_dir
    with open(out + '/seg.bin', 'wb') as f:
        f.write(struct.pack('<4sIII', b'SMSG', 1, NS, nrout))
        for s in segs:
            f.write(struct.pack('<IIIIIHHHBBbBH', s['geom_off'], s['name'], s['jA'], s['jB'], int(round(s['len'] * 10)),
                                len(s['nodes']), min(65535, s['time']) if s['fwd'] else 0xFFFF,
                                min(65535, s['time']) if s['bwd'] else 0xFFFF, s['cls'], s['flags'], s['layer'], 0, 0))
    with open(out + '/geom.bin', 'wb') as f:
        f.write(struct.pack('<4sII', b'SMGM', 1, len(geom)))
        f.write(np.array(geom, dtype=np.int32).tobytes())
    with open(out + '/junc.bin', 'wb') as f:
        f.write(struct.pack('<4sII', b'SMJN', 1, len(jl)))
        outl = []; recs = []
        for j, n in enumerate(jl):
            la, lo = node_ll[n]
            recs.append(struct.pack('<iiIHBB', int(round(la * E7)), int(round(lo * E7)), len(outl), len(out_arcs[j]),
                                    1 if n in signals else 0, 0))
            outl.extend(out_arcs[j])
        f.write(b''.join(recs)); f.write(np.array(outl, dtype=np.uint32).tobytes())
    with open(out + '/names.bin', 'wb') as f:
        blob = b''; offsl = []
        for s in names:
            offsl.append(len(blob)); blob += s.encode('utf-8')
        offsl.append(len(blob))
        f.write(struct.pack('<4sII', b'SMNM', 1, len(names))); f.write(np.array(offsl, dtype=np.uint32).tobytes()); f.write(blob)
    with open(out + '/conds.bin', 'wb') as f:
        f.write(struct.pack('<4sIII', b'SMCD', 1, len(conds), P.SLOT_MIN))
        for c in conds:
            bm = bytearray(P.NSLOT // 8)
            for sl in c:
                bm[sl >> 3] |= 1 << (sl & 7)
            f.write(bytes(bm))
    with open(out + '/chnode.bin', 'wb') as f:
        f.write(struct.pack('<4sIII', b'SMCN', 1, len(node_arc) + len(copies), len(node_arc)))
        f.write(np.array(node_arc + [c | 0x80000000 for c in copies], dtype=np.uint32).tobytes())
        a2n = np.full(2 * NS, 0xFFFFFFFF, dtype=np.uint32)
        for a_, i in arc2node.items():
            a2n[a_] = i
        f.write(a2n.tobytes())
    with open(out + '/ebg.bin', 'wb') as f:
        f.write(struct.pack('<4sIII', b'SMEB', 2, len(node_arc) + len(copies), len(edges)))
        e = np.array([(u, v, w, len(cl)) for u, v, w, cl in edges], dtype=np.uint32)
        f.write(e.tobytes())
        f.write(np.array([c for *_, cl in edges for c in cl], dtype=np.uint32).tobytes())
    # luoi o vuong ~ 0.004 do (~440 m)
    G = 0.004
    glat0 = math.floor(lat_min / G) * G; glon0 = math.floor(lon_min / G) * G
    nr = int((lat_max - glat0) / G) + 1; nc = int((lon_max - glon0) / G) + 1
    cells = defaultdict(set)
    for sid, s in enumerate(segs):
        pts = geom[s['geom_off']:s['geom_off'] + len(s['nodes'])]
        for k in range(len(pts)):
            la, lo = pts[k][0] / E7, pts[k][1] / E7
            cells[(int((la - glat0) / G), int((lo - glon0) / G))].add(sid)
            if k:   # doan dai: them o o giua
                pla, plo = pts[k - 1][0] / E7, pts[k - 1][1] / E7
                nstep = int(max(abs(la - pla), abs(lo - plo)) / (G / 2))
                for q in range(1, nstep):
                    f_ = q / nstep
                    cells[(int((pla + (la - pla) * f_ - glat0) / G), int((plo + (lo - plo) * f_ - glon0) / G))].add(sid)
    with open(out + '/grid.bin', 'wb') as f:
        f.write(struct.pack('<4sIiiiII', b'SMGR', 1, int(round(glat0 * E7)), int(round(glon0 * E7)), int(round(G * E7)), nr, nc))
        offsl = [0]; lst = []
        for r_ in range(nr):
            for c_ in range(nc):
                l_ = sorted(cells.get((r_, c_), ()), key=lambda s: segs[s]['cls'])
                lst.extend(l_); offsl.append(len(lst))
        f.write(np.array(offsl, dtype=np.uint32).tobytes()); f.write(np.array(lst, dtype=np.uint32).tobytes())
    # vung nuoc / cong vien (don gian 5 m), theo luoi
    polys = []
    for cls, arr in ((0, J['water']), (1, J['parks'])):
        for ring in arr:
            sp = dp_simplify(ring, 5.0)
            if len(sp) >= 4:
                polys.append((cls, sp))
    pcells = defaultdict(list)
    for pi, (cls, sp) in enumerate(polys):
        las = [p[0] for p in sp]; los = [p[1] for p in sp]
        for r_ in range(max(0, int((min(las) - glat0) / G)), min(nr - 1, int((max(las) - glat0) / G)) + 1):
            for c_ in range(max(0, int((min(los) - glon0) / G)), min(nc - 1, int((max(los) - glon0) / G)) + 1):
                pcells[(r_, c_)].append(pi)
    with open(out + '/area.bin', 'wb') as f:
        pts_all = []; poff = []
        for cls, sp in polys:
            poff.append((len(pts_all), len(sp), cls)); pts_all.extend((int(round(p[0] * E7)), int(round(p[1] * E7))) for p in sp)
        f.write(struct.pack('<4sIII', b'SMAR', 1, len(polys), len(pts_all)))
        f.write(b''.join(struct.pack('<IHBB', o, n_, c, 0) for o, n_, c in poff))
        f.write(np.array(pts_all, dtype=np.int32).tobytes())
        offsl = [0]; lst = []
        for r_ in range(nr):
            for c_ in range(nc):
                lst.extend(pcells.get((r_, c_), [])); offsl.append(len(lst))
        f.write(np.array(offsl, dtype=np.uint32).tobytes()); f.write(np.array(lst, dtype=np.uint32).tobytes())
    # duong lon cho zoom xa (cap 1..4), don gian 15 m
    ovw = []
    for sid, s in enumerate(segs):
        if s['cls'] <= 4:
            pts = [(g[0] / E7, g[1] / E7) for g in geom[s['geom_off']:s['geom_off'] + len(s['nodes'])]]
            ovw.append((s['cls'], s['name'], dp_simplify(pts, 15.0)))
    with open(out + '/ovw.bin', 'wb') as f:
        allp = []; hdr = []
        for cls, nm, sp in ovw:
            hdr.append(struct.pack('<IIHBB', len(allp), nm, len(sp), cls, 0)); allp.extend((int(round(p[0] * E7)), int(round(p[1] * E7))) for p in sp)
        f.write(struct.pack('<4sIII', b'SMOV', 1, len(ovw), len(allp))); f.write(b''.join(hdr)); f.write(np.array(allp, dtype=np.int32).tobytes())
    # tim kiem: dia diem co ten, so nha, ten duong (diem giua con duong)
    ent = []
    for la, lo, nm, kind, hn, street in J['pois']:
        if nm:
            ent.append((norm_vi(nm), nm, la, lo, 1))
        if hn and street:
            full = f'{hn} {street}'; ent.append((norm_vi(full), full, la, lo, 2))
    street_pts = defaultdict(list)
    for s in segs[:nrout]:
        if s['name']:
            g = geom[s['geom_off'] + len(s['nodes']) // 2]; street_pts[s['name']].append((g[0] / E7, g[1] / E7, s['len']))
    for nm_i, lst in street_pts.items():
        lst.sort(key=lambda x: -x[2]); la, lo, _ = lst[0]
        ent.append((norm_vi(names[nm_i]), names[nm_i], la, lo, 3))
    ent = [e for e in ent if e[0]]
    ent.sort(key=lambda e: e[0])
    with open(out + '/search.bin', 'wb') as f:
        blob = bytearray(); recs = []
        for key, disp, la, lo, kind in ent:
            kb = key.encode(); db = disp.encode('utf-8')
            recs.append(struct.pack('<IiiBBH', len(blob), int(round(la * E7)), int(round(lo * E7)), kind, len(kb), len(db)))
            blob += kb + db
        f.write(struct.pack('<4sII', b'SMSR', 1, len(ent))); f.write(b''.join(recs)); f.write(bytes(blob))
    man = {'format': 'SMAP', 'version': 1, 'id': args.id, 'name': args.name, 'osm_date': args.osm_date,
           'bbox': [lat_min, lon_min, lat_max, lon_max], 'segments': NS, 'routable_segments': nrout,
           'junctions': len(jl), 'arcs': len(node_arc), 'copies': len(copies), 'turns': len(edges),
           'names': len(names), 'search_entries': len(ent), 'areas': len(polys),
           'slot_minutes': P.SLOT_MIN, 'conditions': len(conds), 'restrictions': dict(st), 'log': log,
           'profile': {'speed_kmh': P.SPEED, 'signal_s': P.SIGNAL_PENALTY_DS / 10}}
    json.dump(man, open(out + '/manifest.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    print(json.dumps({k: v for k, v in man.items() if k not in ('profile',)}, ensure_ascii=False))


if __name__ == '__main__':
    main()
