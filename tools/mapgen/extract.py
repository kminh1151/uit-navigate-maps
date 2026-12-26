#!/usr/bin/env python3
"""Buoc 1 cua bo tao ban do: doc file OSM (.osm.pbf) -> du lieu trung gian (.npz + .json).

Chi lay nhung gi thiet bi can:
  * duong (highway=*) kem the anh huong toi xe may (mot chieu, cam xe may, cao toc...)
  * luat cam re (ke ca co dieu kien theo gio va 'tru xe may')
  * vung nuoc + cong vien (de ve ban do de nhin)
  * diem ten (cho, truong, benh vien, cay xang...) + so nha (de tim dia chi offline)
Chay: python3 extract.py vietnam-latest.osm.pbf out_dir [--bbox lat0,lon0,lat1,lon1]
"""
import sys, json, argparse, math
import numpy as np
import osmium

WAY_KEYS = ('highway', 'name', 'ref', 'oneway', 'oneway:motorcycle', 'motorcycle', 'motor_vehicle',
            'vehicle', 'access', 'junction', 'maxspeed', 'maxspeed:motorcycle', 'bridge', 'tunnel', 'layer',
            'service', 'area', 'motorroad', 'lanes', 'motorcycle:conditional', 'access:conditional',
            'oneway:conditional', 'construction')
# loai duong giu lai (ca loai xe may khong di duoc, de ve ban do cho day du)
HW_KEEP = {'motorway', 'motorway_link', 'trunk', 'trunk_link', 'primary', 'primary_link', 'secondary',
           'secondary_link', 'tertiary', 'tertiary_link', 'unclassified', 'residential', 'living_street',
           'service', 'road', 'track', 'pedestrian', 'footway', 'path', 'cycleway', 'busway'}
POI_KEYS = ('amenity', 'shop', 'tourism', 'leisure', 'office', 'healthcare', 'railway', 'public_transport',
            'historic', 'place', 'building', 'landuse')


class Extract(osmium.SimpleHandler):
    def __init__(self, bbox):
        super().__init__()
        self.bbox = bbox
        self.way_ids = []; self.way_tags = []; self.way_nodes = []
        self.node_ids = {}  # osm node id -> (lat, lon)
        self.signals = set(); self.barriers = {}
        self.restr = []; self.pois = []; self.water = []; self.parks = []

    def inside(self, lat, lon):
        b = self.bbox
        return b is None or (b[0] <= lat <= b[2] and b[1] <= lon <= b[3])

    def node(self, n):
        t = n.tags
        if not n.location.valid():
            return
        lat, lon = n.location.lat, n.location.lon
        if t.get('highway') == 'traffic_signals':
            self.signals.add(n.id)
        if 'barrier' in t:
            self.barriers[n.id] = t.get('barrier')
        name = t.get('name')
        hn = t.get('addr:housenumber')
        if (name or hn) and self.inside(lat, lon) and any(k in t for k in POI_KEYS + ('addr:housenumber',)):
            kind = next((k + '=' + t.get(k) for k in POI_KEYS if k in t), 'addr')
            self.pois.append((lat, lon, name or '', kind, hn or '', t.get('addr:street', '')))

    def way(self, w):
        t = w.tags
        hw = t.get('highway')
        if hw in HW_KEEP and t.get('area') != 'yes':
            locs = []
            for nd in w.nodes:
                if not nd.location.valid():
                    return
                locs.append((nd.ref, nd.location.lat, nd.location.lon))
            if self.bbox and not any(self.inside(a, b) for _, a, b in locs):
                return
            self.way_ids.append(w.id)
            self.way_tags.append({k: t.get(k) for k in WAY_KEYS if k in t})
            self.way_nodes.append([r for r, _, _ in locs])
            for r, a, b in locs:
                self.node_ids[r] = (a, b)
        # diem ten dang vung (truong hoc, cho...) -> lay tam
        name = t.get('name'); hn = t.get('addr:housenumber')
        if (name or hn) and not hw and any(k in t for k in POI_KEYS + ('addr:housenumber',)):
            try:
                pts = [(nd.location.lat, nd.location.lon) for nd in w.nodes if nd.location.valid()]
            except Exception:
                pts = []
            if pts:
                la = sum(p[0] for p in pts) / len(pts); lo = sum(p[1] for p in pts) / len(pts)
                if self.inside(la, lo):
                    kind = next((k + '=' + t.get(k) for k in POI_KEYS if k in t), 'addr')
                    self.pois.append((la, lo, name or '', kind, hn or '', t.get('addr:street', '')))

    def area(self, a):
        t = a.tags
        cls = None
        if t.get('natural') == 'water' or t.get('waterway') in ('riverbank', 'dock') or t.get('landuse') in ('reservoir', 'basin'):
            cls = 'water'
        elif t.get('leisure') in ('park', 'garden') or t.get('landuse') in ('grass', 'recreation_ground', 'forest', 'meadow') or t.get('natural') == 'wood':
            cls = 'park'
        if not cls:
            return
        try:
            for ring in a.outer_rings():
                pts = [(n.lat, n.lon) for n in ring]
                if len(pts) < 4:
                    continue
                if self.bbox and not any(self.inside(p[0], p[1]) for p in pts[::max(1, len(pts) // 20)]):
                    continue
                (self.water if cls == 'water' else self.parks).append(pts)
        except Exception:
            pass

    def relation(self, r):
        t = r.tags
        if t.get('type') != 'restriction':
            return
        rk = [k.k for k in t if k.k.startswith('restriction')]
        if not rk:
            return
        frm = [m.ref for m in r.members if m.role == 'from' and m.type == 'w']
        to = [m.ref for m in r.members if m.role == 'to' and m.type == 'w']
        via_n = [m.ref for m in r.members if m.role == 'via' and m.type == 'n']
        via_w = [m.ref for m in r.members if m.role == 'via' and m.type == 'w']
        if len(frm) != 1 or len(to) != 1 or (not via_n and not via_w):
            return
        self.restr.append({'id': r.id, 'tags': {k: t.get(k) for k in rk + ['except'] if k in t},
                           'from': frm[0], 'to': to[0], 'via_node': via_n[0] if via_n else None, 'via_ways': via_w})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pbf'); ap.add_argument('out')
    ap.add_argument('--bbox', help='lat0,lon0,lat1,lon1')
    a = ap.parse_args()
    bbox = tuple(float(x) for x in a.bbox.split(',')) if a.bbox else None
    import os; os.makedirs(a.out, exist_ok=True)
    h = Extract(bbox)
    h.apply_file(a.pbf, locations=True)
    ids = np.fromiter(h.node_ids.keys(), dtype=np.int64, count=len(h.node_ids))
    ll = np.array([h.node_ids[i] for i in ids], dtype=np.float64).reshape(-1, 2)
    order = np.argsort(ids); ids = ids[order]; ll = ll[order]
    lens = np.array([len(x) for x in h.way_nodes], dtype=np.int32)
    flat = np.fromiter((r for x in h.way_nodes for r in x), dtype=np.int64, count=int(lens.sum()))
    np.savez_compressed(a.out + '/osm_extract.npz', node_ids=ids, node_ll=ll, way_ids=np.array(h.way_ids, dtype=np.int64),
                        way_lens=lens, way_flat=flat, signals=np.array(sorted(h.signals), dtype=np.int64))
    with open(a.out + '/osm_extract.json', 'w', encoding='utf-8') as f:
        json.dump({'way_tags': h.way_tags, 'restrictions': h.restr, 'barriers': {str(k): v for k, v in h.barriers.items()},
                   'pois': h.pois, 'water': h.water, 'parks': h.parks, 'bbox': bbox}, f, ensure_ascii=False)
    print(f'duong {len(h.way_ids)}  nut {len(ids)}  cam re {len(h.restr)}  diem ten {len(h.pois)}  '
          f'vung nuoc {len(h.water)}  cong vien {len(h.parks)}  den tin hieu {len(h.signals)}')


if __name__ == '__main__':
    main()
