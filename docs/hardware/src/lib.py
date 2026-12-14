"""Общие помощники для листов схемы AegisDesk v2 (schemdraw, SVG)."""
import schemdraw
import schemdraw.elements as elm
from schemdraw.segments import Segment, SegmentText

schemdraw.use('svg')

NETC = '#1a5fb4'   # цвет имён цепей
NOTEC = '#7a4b00'  # цвет примечаний
DNPC = '#888888'   # не запаивать в первой сборке


def new(title):
    d = schemdraw.Drawing(show=False)
    d.config(fontsize=11, font='DejaVu Sans', lw=1.4, unit=2.5)
    d._title = title
    return d


def P(x, y):
    return (x, y)


def wire(d, *pts, color=None):
    """Ломаная из точек."""
    for a, b in zip(pts[:-1], pts[1:]):
        e = elm.Line().at(a).to(b)
        if color:
            e.color(color)
        d += e


def dot(d, p):
    d += elm.Dot().at(p)


def gnd(d, p):
    d += elm.Ground().at(p)


def rail(d, p, name, up=True):
    """Символ шины питания (стрелка вверх с именем)."""
    e = elm.Vdd().at(p).label(name, fontsize=10, color=NETC)
    if not up:
        e = elm.Vss().at(p).label(name, fontsize=10, color=NETC, loc='bottom')
    d += e


def net(d, p, name, side='right', length=0.6):
    """Короткий отвод и имя цепи (соединение по имени, как метка цепи в САПР)."""
    dx = {'right': length, 'left': -length, 'up': 0, 'down': 0}[side]
    dy = {'right': 0, 'left': 0, 'up': length, 'down': -length}[side]
    q = (p[0] + dx, p[1] + dy)
    if length:
        wire(d, p, q)
    d += elm.Dot(open=True, radius=0.09).at(q).color(NETC)
    if side == 'right':
        text(d, (q[0] + 0.2, q[1]), name, size=10, color=NETC)
    elif side == 'left':
        text(d, (q[0] - 0.2, q[1]), name, size=10, color=NETC, halign='right')
    elif side == 'up':
        text(d, (q[0], q[1] + 0.3), name, size=10, color=NETC, halign='center', valign='bottom')
    else:
        text(d, (q[0], q[1] - 0.3), name, size=10, color=NETC, halign='center', valign='top')
    return q


def text(d, p, s, size=10, color='black', halign='left', valign='center'):
    d += elm.Label().at(p).label(s, fontsize=size, color=color,
                                 halign=halign, valign=valign)


def note(d, p, s, size=9.5):
    text(d, p, s, size=size, color=NOTEC, valign='top')


def comp(d, cls, a, b, lbl, dnp=False, loc=None, **kw):
    """Двухвыводной элемент от точки a к точке b."""
    e = cls(**kw).endpoints(a, b)
    if loc:
        e = e.label(lbl, fontsize=10, loc=loc)
    else:
        e = e.label(lbl, fontsize=10)
    if dnp:
        e = e.color(DNPC)
    d += e
    return e


def R(d, a, b, lbl, **kw):
    return comp(d, elm.Resistor, a, b, lbl, **kw)


def C(d, a, b, lbl, **kw):
    return comp(d, elm.Capacitor, a, b, lbl, **kw)


def Cpol(d, a, b, lbl, **kw):
    return comp(d, elm.Capacitor2, a, b, lbl, polar=True, **kw)


def box(d, x, y, title, left=(), right=(), w=4.0, pitch=0.6, nets=None,
        netlen=0.6, dnp=False, sub=None, pinw=None):
    """Модуль: прямоугольник, выводы слева/справа (сверху вниз),
    у каждого вывода отвод с именем цепи. nets: имя вывода -> цепь."""
    nets = nets or {}
    n = max(len(left), len(right), 1)
    h = pitch * (n + 1)
    color = DNPC if dnp else 'black'
    # корпус
    wire(d, (x, y), (x + w, y), (x + w, y - h), (x, y - h), (x, y), color=color)
    text(d, (x + w / 2, y + 0.35), title, size=10.5, halign='center')
    if sub:
        text(d, (x + w / 2, y - h - 0.35), sub, size=9, color=NOTEC,
             halign='center', valign='top')
    anchors = {}
    for i, pn in enumerate(left):
        py = y - pitch * (i + 1)
        text(d, (x + 0.12, py), pn, size=9)
        a = (x - 0.4, py)
        wire(d, (x, py), a, color=color)
        anchors[pn] = a
        if pn in nets and nets[pn]:
            _pin_net(d, a, nets[pn], 'left', netlen)
    for i, pn in enumerate(right):
        py = y - pitch * (i + 1)
        text(d, (x + w - 0.12, py), pn, size=9, halign='right')
        a = (x + w + 0.4, py)
        wire(d, (x + w, py), a, color=color)
        anchors[pn] = a
        if pn in nets and nets[pn]:
            _pin_net(d, a, nets[pn], 'right', netlen)
    return anchors


def _pin_net(d, a, name, side, netlen):
    if name == 'GND':
        q = (a[0] + (netlen if side == 'right' else -netlen), a[1])
        wire(d, a, q)
        d += elm.Ground().at(q).theta(90 if side == 'right' else -90)
    elif name == 'NC':
        x = a[0]
        y = a[1]
        s = 0.15
        wire(d, (x - s, y - s), (x + s, y + s))
        wire(d, (x - s, y + s), (x + s, y - s))
    else:
        net(d, a, name, side, netlen)


def frame(d, x0, y0, x1, y1, sheet, title):
    """Рамка листа и штамп."""
    wire(d, (x0, y0), (x1, y0), (x1, y1), (x0, y1), (x0, y0))
    bw, bh = 11.0, 1.8
    bx, by = x1 - bw, y1
    wire(d, (bx, by), (bx, by + bh), (x1, by + bh))
    wire(d, (bx, by + bh / 2), (x1, by + bh / 2))
    text(d, (bx + 0.2, by + bh * 0.75), f'AegisDesk v2 — {title}', size=11)
    text(d, (bx + 0.2, by + bh * 0.25),
         f'Лист {sheet} из 4 · ред. A · 13.12.2026 · макет / первая сборка',
         size=9)
