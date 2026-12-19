# Map data (C) OpenStreetMap contributors, ODbL: https://www.openstreetmap.org/copyright
import json, math, struct, sys

LAT, LON, UNIT = 52.2375, 21.0150, 60.0
KX = 111320 * math.cos(math.radians(LAT)) / UNIT
KY = 111200 / UNIT

def pt(g):
    return ((g["lon"] - LON) * KX, (LAT - g["lat"]) * KY)

def area(p):
    return sum(p[i - 1][0] * p[i][1] - p[i][0] * p[i - 1][1] for i in range(len(p))) / 2

def simple(p, tol):
    if len(p) < 3:
        return p
    keep = [False] * len(p)
    keep[0] = keep[-1] = True
    st = [(0, len(p) - 1)]
    while st:
        a, b = st.pop()
        (x1, y1), (x2, y2) = p[a], p[b]
        dx, dy = x2 - x1, y2 - y1
        n = dx * dx + dy * dy
        best, at = tol, -1
        for i in range(a + 1, b):
            x, y = p[i]
            u = max(0, min(1, ((x - x1) * dx + (y - y1) * dy) / n)) if n else 0
            d = math.hypot(x - x1 - u * dx, y - y1 - u * dy)
            if d > best:
                best, at = d, i
        if at >= 0:
            keep[at] = True
            st += [(a, at), (at, b)]
    return [q for q, k in zip(p, keep) if k]

def simple_ring(p, tol):
    if p[0] == p[-1]:
        p = p[:-1]
    if len(p) < 4:
        return p
    far = max(range(len(p)), key=lambda i: math.dist(p[0], p[i]))
    return simple(p[: far + 1], tol)[:-1] + simple(p[far:] + p[:1], tol)[:-1]

def rings(members):
    parts = [[pt(g) for g in m["geometry"] if g] for m in members if m.get("geometry")]
    out = []
    while parts:
        r = parts.pop()
        grew = True
        while r[0] != r[-1] and grew:
            grew = False
            for i, q in enumerate(parts):
                if q[0] == r[-1]: r += q[1:]
                elif q[-1] == r[-1]: r += q[::-1][1:]
                elif q[-1] == r[0]: r = q[:-1] + r
                elif q[0] == r[0]: r = q[::-1][:-1] + r
                else: continue
                parts.pop(i)
                grew = True
                break
        if len(r) > 3:
            out.append(r)
    return out

def clip(p, lim):
    for ax, sg in ((0, 1), (0, -1), (1, 1), (1, -1)):
        o = []
        for i in range(len(p)):
            a, b = p[i - 1], p[i]
            da, db = lim - sg * a[ax], lim - sg * b[ax]
            if (da >= 0) != (db >= 0):
                u = da / (da - db)
                o.append((a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u))
            if db >= 0:
                o.append(b)
        p = o
        if not p:
            break
    return p

def num(s):
    try:
        return float(str(s).replace(",", ".").split()[0].rstrip("m"))
    except (ValueError, IndexError):
        return 0

def load(f):
    return json.load(open(f, encoding="utf-8"))["elements"]

def pts(p):
    return b"".join(struct.pack("<hh", round(x * 100), round(y * 100)) for x, y in p)

houses = []
for e in load(sys.argv[1]):
    t = e["tags"]
    outs = [[pt(g) for g in e["geometry"]]] if e["type"] == "way" else rings([m for m in e["members"] if m.get("role") != "inner"])
    h = num(t.get("height")) or (num(t.get("building:levels")) * 3.3 + 1.5 if num(t.get("building:levels")) else 0)
    for r in outs:
        r = simple_ring(r, 0.03)
        a = abs(area(r)) if len(r) > 2 else 0
        if a < 0.05 or len(r) > 250:
            continue
        hh = h or (4 if a < 0.05 else 11)
        name = t.get("name", "")
        if "Pałac Kultury" in name:
            hh = 26
            cx, cy = sum(x for x, _ in r) / len(r), sum(y for _, y in r) / len(r)
            for w, up in ((0.5, 130), (0.3, 190), (0.1, 237)):
                houses.append(([(cx - w, cy - w), (cx + w, cy - w), (cx + w, cy + w), (cx - w, cy + w)], up, "tower"))
        if area(r) < 0:
            r.reverse()
        houses.append((r, hh, name))

mids = [(sum(x for x, _ in r) / len(r), sum(y for _, y in r) / len(r), abs(area(r)), h) for r, h, _ in houses]

def inside(x, y, r):
    c = False
    for i in range(len(r)):
        (x1, y1), (x2, y2) = r[i - 1], r[i]
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c

def crowd(n, cx, cy):
    s = 0
    for i, (x, y, a, h) in enumerate(mids):
        d = math.dist((x, y), (cx, cy))
        if i == n or d > 7:
            continue
        if d < 4 and inside(cx, cy, houses[i][0]):
            return 1e6
        if d < 4.5 and h > 30: s += 6
        if d < 1.1: s += 1.5
    return s

PLACES = [(52.2335, 21.0085), (52.2425, 21.0118), (52.2470, 21.0118), (52.2420, 21.0170), (52.2390, 21.0262), (52.2325, 21.0228)]
stops = []
for la, lo in PLACES:
    px, py = pt({"lat": la, "lon": lo})
    best = None
    for n, (r, h, name) in enumerate(houses):
        a = area(r)
        if not 0.10 < a < 0.42 or h < 12 or h > 40 or name == "tower" or len(r) > 10:
            continue
        cx, cy = sum(x for x, _ in r) / len(r), sum(y for _, y in r) / len(r)
        w = max(math.dist(p, q) for p in r for q in r)
        score = math.dist((cx, cy), (px, py)) + 5 * (w * w / a / 2 - 1)
        if score > 9 or best and score >= best[0]:
            continue
        score += crowd(n, cx, cy)
        if best is None or score < best[0]:
            best = (score, n, cx, cy, h, a)
    stops.append(best)
    print("stop %d: house %d at %.2ff, %.2ff  %.0f m high, %.0f m2" % (len(stops), best[1], best[2], best[3], best[4], best[5] * 3600))

CLASS = {"motorway": 0, "trunk": 0, "primary": 0, "secondary": 1, "tertiary": 1}
by = {}
for e in load(sys.argv[2]):
    t = e["tags"]
    if t.get("tunnel") == "yes" or t.get("area") == "yes":
        continue
    by.setdefault((CLASS.get(t["highway"], 2), t.get("name", "")), []).append([pt(g) for g in e["geometry"]])
roads = []
for (c, _), ways in by.items():
    ends = {}
    ways = [w for w in ways if len(w) > 1]
    while ways:
        r = ways.pop()
        grew = True
        while grew:
            grew = False
            for i, q in enumerate(ways):
                if q[0] == r[-1]: r = r + q[1:]
                elif q[-1] == r[0]: r = q[:-1] + r
                else: continue
                ways.pop(i)
                grew = True
                break
        s = simple(r, 0.04)
        for i in range(0, len(s) - 1, 200):
            roads.append((c, s[i:i + 201]))
roads.sort(key=lambda r: -r[0])

lands = []
for e in load(sys.argv[3]):
    t = e["tags"]
    kind = 0 if t.get("natural") == "water" else 1
    for r in [[pt(g) for g in e["geometry"]]] if e["type"] == "way" else rings([m for m in e["members"] if m.get("role") != "inner"]):
        r = clip(simple_ring(r, 0.06), 220)
        if len(r) > 2 and abs(area(r)) > 0.5:
            lands.append((kind, r))
lands.sort(key=lambda l: -l[0])

out = b"YMAP" + struct.pack("<III", len(lands), len(roads), len(houses)) + struct.pack("<6H", *[s[1] for s in stops])
for k, r in lands:
    out += struct.pack("<HH", k, len(r)) + pts(r)
for c, r in roads:
    out += struct.pack("<HH", c, len(r)) + pts(r)
for r, h, _ in houses:
    out += struct.pack("<HH", round(h * 10), len(r)) + pts(r)
open(sys.argv[4], "wb").write(out)
print(len(lands), "areas", len(roads), "roads", len(houses), "houses", len(out), "bytes")
