"""Лист 1. Питание: вход USB-C, переключатель USB/аккумулятор, BMS, буст, стабилизаторы."""
from lib import *


def build():
    d = new('Питание')
    frame(d, 0, 31, 64, 0, 1, 'Питание')
    text(d, (0.6, 30.3), 'ЛИСТ 1. ПИТАНИЕ', size=13)
    text(d, (0.6, 29.5), 'Серым — места под детали резерва, в первой сборке НЕ запаивать (DNP).',
         size=9.5, color=DNPC)

    # ---------- J1 USB-C вход питания ----------
    a = box(d, 4, 27, 'J1 USB-C (только питание)', left=['CC1', 'CC2'],
            right=['VBUS', 'GND'], w=4.2, nets={'GND': 'GND'})
    # CC1/CC2: 5,1 кОм на землю, иначе зарядник C–C не даст 5 В
    wire(d, a['CC1'], (1.2, a['CC1'][1]))
    R(d, (1.2, a['CC1'][1]), (1.2, 22.8), 'R1\n5,1k', loc='bottom')
    gnd(d, (1.2, 22.8))
    wire(d, a['CC2'], (2.6, a['CC2'][1]))
    R(d, (2.6, a['CC2'][1]), (2.6, 23.4), 'R2\n5,1k', loc='bottom')
    gnd(d, (2.6, 23.4))

    yv = a['VBUS'][1]
    wire(d, a['VBUS'], (17, yv))
    text(d, (9.0, yv + 0.35), 'VBUS', size=10, color=NETC)
    # защита входа
    dot(d, (10.5, yv))
    comp(d, elm.Zener, (10.5, 23.4), (10.5, yv), 'D2\nSMBJ5.0A', loc='bottom')
    gnd(d, (10.5, 23.4))
    dot(d, (12.5, yv))
    C(d, (12.5, yv), (12.5, 23.4), 'C1\n10 мкФ', loc='bottom')
    gnd(d, (12.5, 23.4))

    # ---------- Q1 переключатель USB/аккумулятор ----------
    q1 = elm.PFet(theta=-90).anchor('drain').at((17, yv)).color(DNPC)
    d += q1
    text(d, (17.75, yv + 1.0), 'Q1 AO3401A (DNP)', size=9.5, color=DNPC, halign='center')
    # перемычка вместо Q1 в первой сборке
    wire(d, (16, yv), (16, 29), (19.5, 29), (19.5, yv))
    dot(d, (16, yv))
    dot(d, (19.5, yv))
    text(d, (17.75, 29.35), 'JP1 0 Ом / провод — ЗАПАЯТЬ сейчас', size=9.5, halign='center')
    text(d, (17.75, 28.55), '(когда ставим Q1 — JP1 снять)', size=8.5, color=NOTEC,
         halign='center')

    g = (17.75, 24.2)
    wire(d, q1.gate, g)
    dot(d, g)
    R(d, g, (20.5, 24.2), 'R5 100k', dnp=True)
    wire(d, (20.5, 24.2), (20.5, yv))
    dot(d, (20.5, yv))

    q2 = elm.NFet().reverse().anchor('drain').at((17.75, 23.0)).color(DNPC)
    d += q2
    wire(d, g, (17.75, 23.0))
    gnd(d, q2.source)
    text(d, (18.2, 22.0), 'Q2 2N7002 (DNP)', size=9.5, color=DNPC)
    qg = q2.gate
    # делитель управления от VBUS
    R(d, (14.5, yv), (14.5, 23.6), 'R3\n10k', dnp=True, loc='bottom')
    dot(d, (14.5, yv))
    wire(d, (14.5, 23.6), (14.5, qg[1]), qg)
    dot(d, (15.4, qg[1]))
    R(d, (15.4, qg[1]), (15.4, 19.6), 'R4\n100k', dnp=True)
    gnd(d, (15.4, 19.6))
    net(d, (14.5, qg[1]), 'USB_ON', 'left', 0.8)

    # ---------- шина +5V_BUS ----------
    wire(d, q1.source, (41, yv))
    dot(d, (22.5, yv))
    Cpol(d, (22.5, yv), (22.5, 23.4), 'C2\n1000–2200 мкФ\n10 В low ESR', loc='bottom')
    gnd(d, (22.5, 23.4))
    dot(d, (26.5, yv))
    C(d, (26.5, yv), (26.5, 23.4), 'C3\n100 нФ', loc='bottom')
    gnd(d, (26.5, 23.4))
    net(d, (41, yv), '+5V_BUS', 'right', 0.0)
    text(d, (28.2, yv + 0.45), '+5V_BUS', size=11, color=NETC)
    note(d, (28.2, 25.6),
         'Потребители +5V_BUS:\n'
         '• плата ESP32-S3, вывод 5V (лист 2)\n'
         '• дисплей VCC (лист 2), SPS30 (лист 3)\n'
         '• MAX98357A, 74AHCT1G125, лента (лист 4)\n'
         '• U7 стабилизатор датчиков (ниже)\n'
         'C2 — у самого ввода, рядом с MAX98357A.')

    # ---------- USB_DET ----------
    text(d, (1.0, 19.3), 'Детектор USB → GPIO3', size=10.5)
    rail(d, (3.0, 18.2), 'VBUS')
    R(d, (3.0, 18.2), (3.0, 15.7), 'R7\n10k', loc='bottom')
    dot(d, (3.0, 15.7))
    R(d, (3.0, 15.7), (3.0, 13.2), 'R8\n15k', loc='bottom')
    gnd(d, (3.0, 13.2))
    wire(d, (3.0, 15.7), (5.0, 15.7))
    dot(d, (5.0, 15.7))
    C(d, (5.0, 15.7), (5.0, 13.2), 'C8 100 нФ', loc='bottom')
    gnd(d, (5.0, 13.2))
    wire(d, (5.0, 15.7), (6.5, 15.7))
    net(d, (6.5, 15.7), 'USB_DET → GPIO3', 'up', 0.0)
    note(d, (1.0, 12.2), '5 В × 15/(10+15) = 3,0 В.\nЗапаять сразу: без делителя\nGPIO3 висит в воздухе.')

    # ---------- V915 зарядка ----------
    c = box(d, 13, 15.5, 'U4 V915 заряд 1S', left=['IN+', 'IN−'], right=['BAT+', 'BAT−'],
            w=4.4, nets={'IN+': 'VBUS', 'IN−': 'GND', 'BAT−': 'GND'}, dnp=True)
    ybat = 9.9
    wire(d, c['BAT+'], (19.0, c['BAT+'][1]), (19.0, ybat))
    dot(d, (19.0, ybat))

    # ---------- аккумулятор и BMS ----------
    d += elm.BatteryDouble().endpoints((3, 5.4), (3, 9.3)).label('BT1\n2×18650\n1S2P', loc='bottom', fontsize=10).color(DNPC)
    text(d, (3.35, 9.0), '+', size=12, color=DNPC)
    b = box(d, 6, 10.5, 'U5 BMS DW01+8205', left=['B+', 'B−'], right=['P+', 'P−'],
            w=4.6, dnp=True, nets={'P−': 'GND'})
    wire(d, (3, 9.3), (3, b['B+'][1]), b['B+'])
    wire(d, (3, 5.4), (3, 4.8), (5.0, 4.8), (5.0, b['B−'][1]), b['B−'])
    wire(d, b['P+'], (34, ybat))
    text(d, (11.6, ybat + 0.35), 'VBAT', size=10.5, color=NETC)
    note(d, (6.0, 7.2), 'P− = общая GND всей схемы.\nB− идёт ТОЛЬКО на BMS.\nЯчейки перед параллелью\nвыровнять до ±0,05 В.')

    # ---------- супервизор и управление EN буста ----------
    text(d, (14.0, 7.4), 'Включение буста (BOOST_EN)', size=10.5)
    rail(d, (15.0, 6.6), 'VBAT')
    R(d, (15.0, 6.6), (15.0, 4.1), 'R6\n100k', dnp=True, loc='bottom')
    net(d, (15.0, 4.1), 'BOOST_EN', 'down', 0.4)
    s = box(d, 18.0, 6.6, 'U2 BD4830G', left=['VDD', 'GND'], right=['VOUT'], w=3.2,
            nets={'VDD': 'VBAT', 'GND': 'GND', 'VOUT': 'BOOST_EN'}, dnp=True,
            sub='порог 3,0 В, открытый сток')
    q3 = elm.NFet().reverse().anchor('drain').at((29.5, 6.2)).color(DNPC)
    d += q3
    net(d, (29.5, 6.2), 'BOOST_EN', 'up', 0.5)
    gnd(d, q3.source)
    net(d, q3.gate, 'USB_ON', 'left', 0.6)
    text(d, (30.0, 4.7), 'Q3 2N7002 (DNP)', size=9.5, color=DNPC)
    note(d, (14.0, 2.4), 'Есть USB → Q3 держит EN=0, буст выключен.  Нет USB → EN тянет R6 к VBAT, буст работает.\n'
                         'VBAT < 3,0 В → U2 сажает EN, буст выключается (защита 18650 от глубокого разряда).')

    # ---------- буст TPS61023 ----------
    t = box(d, 27.5, 14.0, 'U3 TPS61023 (модуль)', left=['VIN', 'EN', 'GND'], right=['VOUT', 'GND '],
            w=5.0, nets={'EN': 'BOOST_EN', 'GND': 'GND', 'GND ': 'GND'}, dnp=True,
            sub='выход поднять до 5,2 В делителем ОС')
    wire(d, t['VIN'], (25.5, t['VIN'][1]), (25.5, ybat))
    dot(d, (25.5, ybat))
    comp(d, elm.Schottky, t['VOUT'], (36.5, t['VOUT'][1]), 'D1 SS54', dnp=True)
    net(d, (36.5, t['VOUT'][1]), '+5V_BUS', 'right', 0.5)
    text(d, (34.2, ybat + 0.35), '→ MAX17048 (лист 3)', size=9, color=NOTEC)

    # ---------- U7 стабилизатор датчиков ----------
    text(d, (44.0, 29.3), 'Отдельная линия 3,3 В для датчиков', size=10.5)
    u = box(d, 46.5, 27.6, 'U7 AP2112K-3.3', left=['VIN', 'EN', 'GND'], right=['VOUT'], w=4.2,
            nets={'GND': 'GND'}, sub='600 мА; можно 2-й AMS1117-3.3\n(тогда C10 = 22 мкФ тантал)')
    wire(d, u['EN'], (45.4, u['EN'][1]), (45.4, u['VIN'][1]))
    dot(d, (45.4, u['VIN'][1]))
    wire(d, u['VIN'], (44.3, u['VIN'][1]))
    dot(d, (44.3, u['VIN'][1]))
    net(d, (44.3, u['VIN'][1]), '+5V_BUS', 'up', 0.4)
    C(d, (44.3, u['VIN'][1]), (44.3, 23.0), 'C9\n10 мкФ', loc='bottom')
    gnd(d, (44.3, 23.0))
    yo = u['VOUT'][1]
    wire(d, u['VOUT'], (60.5, yo))
    dot(d, (52.6, yo))
    C(d, (52.6, yo), (52.6, 24.4), 'C10\n10 мкФ')
    gnd(d, (52.6, 24.4))
    text(d, (53.3, yo + 0.35), '+3V3_S', size=10.5, color=NETC)
    dot(d, (55.6, yo))
    R(d, (55.6, yo), (55.6, 24.4), 'R9 10 Ом')
    dot(d, (55.6, 24.4))
    wire(d, (55.6, 24.4), (58.2, 24.4))
    C(d, (58.2, 24.4), (58.2, 21.9), 'C11\n10 мкФ')
    gnd(d, (58.2, 21.9))
    wire(d, (58.2, 24.4), (60.0, 24.4))
    C(d, (60.0, 24.4), (60.0, 21.9), 'C12\n100 нФ')
    gnd(d, (60.0, 21.9))
    net(d, (60.0, 24.4), '+3V3_RAD', 'right', 0.5)
    net(d, (60.5, yo), '+3V3_S', 'right', 0.3)
    note(d, (44.0, 20.6), '+3V3_S: SCD40, SGP41, DS3231 (лист 3).\n'
                          '+3V3_RAD: только RadSens. R9+C11 отвязывают его\n'
                          'от импульсов SCD40 (до 200 мА).')

    # ---------- фильтр питания микрофона ----------
    text(d, (44.0, 16.6), 'Питание микрофона от 3V3 платы', size=10.5)
    rail(d, (45.0, 15.4), '+3V3')
    wire(d, (45.0, 15.4), (45.0, 15.0))
    d += elm.Inductor2().endpoints((45.0, 15.0), (49.0, 15.0)).label('FB1 600 Ом@100 МГц', fontsize=9.5)
    dot(d, (50.0, 15.0))
    wire(d, (49.0, 15.0), (52.5, 15.0))
    C(d, (50.0, 15.0), (50.0, 12.5), 'C13\n10 мкФ')
    gnd(d, (50.0, 12.5))
    C(d, (52.0, 15.0), (52.0, 12.5), 'C14\n100 нФ')
    gnd(d, (52.0, 12.5))
    dot(d, (52.0, 15.0))
    net(d, (52.5, 15.0), '+3V3_MIC', 'right', 0.4)
    note(d, (44.0, 10.8), '+3V3 — выход AMS1117 на плате ESP32-S3.\n'
                          'От него же: подтяжки I2C, CS, PCF8574.')

    note(d, (37.0, 8.4),
         'ПРОВЕРКА ПРОВАЛА (когда запаян резерв):\n'
         'щуп на +5V_BUS, синхр. по спаду, выдернуть USB.\n'
         'Провал не ниже 4,4 В. Ниже — увеличить C2.\n'
         'Прошивка по USB платы при питании от шины:\n'
         'сначала проверить диод между VBUS разъёма\n'
         'платы и выводом 5V.')
    return d
