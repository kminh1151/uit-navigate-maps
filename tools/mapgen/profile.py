"""Ho so xe may Viet Nam: duong nao di duoc, chieu nao, toc do trung binh thuc te (co den do, ket xe).

Toc do la toc do *trung binh ca chuyen* trong do thi (km/h), khong phai toc do toi da:
da tinh thoi gian cho den do va xe dong. Den tin hieu cong them TRUNG BINH 15 s / lan di qua.
"""
import re

SPEED = {  # km/h, xe may trong TP.HCM gio binh thuong
    'trunk': 35, 'trunk_link': 28, 'primary': 30, 'primary_link': 25, 'secondary': 27, 'secondary_link': 23,
    'tertiary': 25, 'tertiary_link': 21, 'unclassified': 22, 'residential': 20, 'road': 18, 'living_street': 12,
    'service': 14, 'track': 10, 'path': 8, 'footway': 8, 'pedestrian': 6,
}
CLASS = {  # ma loai duong luu trong goi ban do (0 = to nhat) - dung de ve va de chon chi dan
    'motorway': 0, 'motorway_link': 0, 'trunk': 1, 'trunk_link': 1, 'primary': 2, 'primary_link': 2,
    'secondary': 3, 'secondary_link': 3, 'tertiary': 4, 'tertiary_link': 4, 'unclassified': 5, 'residential': 5,
    'road': 5, 'living_street': 6, 'service': 6, 'track': 7, 'path': 7, 'footway': 7, 'pedestrian': 7,
    'cycleway': 7, 'busway': 7,
}
SIGNAL_PENALTY_DS = 150    # 15 s cho trung binh o den do
NO = {'no', 'private', 'agricultural', 'forestry', 'delivery', 'military', 'emergency', 'psv', 'bus'}
YES = {'yes', 'designated', 'permissive', 'destination', 'customers'}


def _first(v):
    if v is None:
        return None
    return v.split(';')[0].split('|')[0].strip().lower() or None


def moto_access(t):
    """True/False: xe may co duoc vao duong nay khong (chua tinh dieu kien theo gio)."""
    hw = t.get('highway')
    if hw in ('motorway', 'motorway_link', 'cycleway', 'busway', 'steps', 'construction', 'proposed'):
        base = False
    elif hw in ('footway', 'path', 'pedestrian'):
        base = False          # o VN nhieu hem ve nham la footway: chi di khi co the motorcycle=yes
    else:
        base = True
    if t.get('motorroad') == 'yes':
        base = False
    if hw == 'service' and t.get('service') in ('parking_aisle', 'drive-through'):
        base = False
    for k in ('access', 'vehicle', 'motor_vehicle', 'motorcycle'):   # tu chung -> rieng
        v = _first(t.get(k))
        if v in NO:
            base = False
        elif v in YES:
            base = True
    return base


def oneway_dir(t):
    """+1 chi chieu xuoi, -1 chi chieu nguoc, 0 hai chieu (doi voi xe may)."""
    om = _first(t.get('oneway:motorcycle'))
    if om == 'no':
        return 0
    o = _first(t.get('oneway'))
    if om in ('yes', '1', 'true'):
        o = 'yes'
    if om == '-1':
        o = '-1'
    if o in ('yes', '1', 'true'):
        return 1
    if o == '-1':
        return -1
    if o == 'no':
        return 0
    if t.get('junction') in ('roundabout', 'circular') or t.get('highway') in ('motorway', 'motorway_link'):
        return 1
    return 0


def speed_kmh(t):
    hw = t.get('highway')
    s = SPEED.get(hw, 15)
    ms = t.get('maxspeed:motorcycle') or t.get('maxspeed')
    if ms:
        m = re.match(r'\s*(\d+)', ms)
        if m:
            s = min(s, int(m.group(1)) * 0.8)
    return max(s, 5)


# ---------- dieu kien theo gio (opening_hours rut gon) ----------
DAYS = ['mo', 'tu', 'we', 'th', 'fr', 'sa', 'su']
SLOT_MIN = 15
NSLOT = 7 * 24 * 60 // SLOT_MIN   # 672 o 15 phut trong tuan


def _hm(s):
    h, m = s.split(':')
    return int(h) * 60 + int(m)


def parse_when(cond):
    """'06:00-09:00,16:00-19:00' hoac 'Fr-Sa 18:30-23:59; Sa-Su 00:00-02:00' -> set cac o (0..671).
    Tra None neu khong phai dieu kien thoi gian (vd 'wheels=3')."""
    cond = cond.strip().strip('()').strip()
    slots = set()
    any_rule = False
    for rule in re.split(r';', cond):
        rule = rule.strip()
        if not rule:
            continue
        days = set(range(7))
        m = re.match(r'^([A-Za-z]{2}(?:-[A-Za-z]{2})?(?:,[A-Za-z]{2}(?:-[A-Za-z]{2})?)*)\s+(.*)$', rule)
        if m:
            days = set()
            for part in m.group(1).split(','):
                p = part.lower().split('-')
                if p[0] not in DAYS:
                    return None
                a = DAYS.index(p[0]); b = DAYS.index(p[-1]) if p[-1] in DAYS else a
                d = a
                while True:
                    days.add(d)
                    if d == b:
                        break
                    d = (d + 1) % 7
            rule = m.group(2)
        ranges = re.findall(r'(\d{1,2}:\d{2})\s*-\s*(\d{1,2}:\d{2})', rule)
        if not ranges:
            return None
        any_rule = True
        for a, b in ranges:
            s, e = _hm(a), _hm(b)
            if e <= s:
                e += 24 * 60      # qua nua dem
            for d in days:
                t = s
                while t < e:
                    slot = ((d * 24 * 60 + t) % (7 * 24 * 60)) // SLOT_MIN
                    slots.add(slot)
                    t += SLOT_MIN
    return slots if any_rule else None


def parse_conditional(v):
    """'no @ (06:00-09:00)' -> [(value, slots)]"""
    out = []
    for part in re.split(r';\s*(?=[a-z_]+\s*@)', v):
        m = re.match(r'\s*([a-z_]+)\s*@\s*(.*)$', part.strip())
        if not m:
            continue
        sl = parse_when(m.group(2))
        if sl is not None:
            out.append((m.group(1), sl))
    return out
