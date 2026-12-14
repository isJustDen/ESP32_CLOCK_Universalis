"""Общая схема AegisDesk v2 одним листом: каждый модуль в своей рамке.

Каждый модуль рисуется отдельным чертежом schemdraw в своих координатах,
затем все модули раскладываются на один лист (SVG) с рамками и подписями.
Модули соединяются между собой по именам цепей (синие подписи) — так же,
как метки цепей в KiCad. Вверху листа — структурная схема: какой модуль
с каким связан и по какой шине.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from lib import *  # noqa: E402,F401

OUT = os.environ.get('OUT', os.path.join(HERE, '..'))


# ============================ МОДУЛИ ==========================================

def m_usb():
    """М1. Вход USB-C 5 В, защита, шина +5V_BUS, детектор USB."""
    d = new('М1')
    a = box(d, 4, 27, 'J1 USB-C (только питание)', left=['CC1', 'CC2'],
            right=['VBUS', 'GND'], w=4.2, nets={'GND': 'GND'})
    wire(d, a['CC1'], (1.2, a['CC1'][1]))
    R(d, (1.2, a['CC1'][1]), (1.2, 22.8), 'R1\n5,1k', loc='bottom')
    gnd(d, (1.2, 22.8))
    wire(d, a['CC2'], (2.6, a['CC2'][1]))
    R(d, (2.6, a['CC2'][1]), (2.6, 23.4), 'R2\n5,1k', loc='bottom')
    gnd(d, (2.6, 23.4))
    yv = a['VBUS'][1]
    wire(d, a['VBUS'], (17, yv))
    text(d, (9.0, yv + 0.35), 'VBUS', size=10, color=NETC)
    dot(d, (10.5, yv))
    comp(d, elm.Zener, (10.5, 23.4), (10.5, yv), 'D2\nSMBJ5.0A', loc='bottom')
    gnd(d, (10.5, 23.4))
    dot(d, (12.5, yv))
    C(d, (12.5, yv), (12.5, 23.4), 'C1\n10 мкФ', loc='bottom')
    gnd(d, (12.5, 23.4))
    # ключ USB/аккумулятор (резерв) и перемычка JP1
    q1 = elm.PFet(theta=-90).anchor('drain').at((17, yv)).color(DNPC)
    d += q1
    text(d, (17.75, yv + 1.0), 'Q1 AO3401A', size=9.5, color=DNPC, halign='center')
    wire(d, (16, yv), (16, 29), (19.5, 29), (19.5, yv))
    dot(d, (16, yv))
    dot(d, (19.5, yv))
    text(d, (17.75, 29.35), 'JP1 перемычка — ЗАПАЯТЬ', size=9.5, halign='center')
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
    text(d, (18.2, 22.0), 'Q2 2N7002', size=9.5, color=DNPC)
    qg = q2.gate
    R(d, (14.5, yv), (14.5, 23.6), 'R3\n10k', dnp=True, loc='bottom')
    dot(d, (14.5, yv))
    wire(d, (14.5, 23.6), (14.5, qg[1]), qg)
    dot(d, (15.4, qg[1]))
    R(d, (15.4, qg[1]), (15.4, 19.6), 'R4\n100k', dnp=True)
    gnd(d, (15.4, 19.6))
    net(d, (14.5, qg[1]), 'USB_ON', 'left', 0.8)
    # шина
    wire(d, q1.source, (30, yv))
    dot(d, (22.5, yv))
    Cpol(d, (22.5, yv), (22.5, 23.4), 'C2\n1000–2200 мкФ\n10 В low ESR', loc='bottom')
    gnd(d, (22.5, 23.4))
    dot(d, (26.5, yv))
    C(d, (26.5, yv), (26.5, 23.4), 'C3\n100 нФ', loc='bottom')
    gnd(d, (26.5, 23.4))
    net(d, (30, yv), '+5V_BUS', 'right', 0.0)
    # детектор USB
    text(d, (1.0, 19.6), 'Детектор USB', size=10.5)
    rail(d, (3.0, 18.6), 'VBUS')
    R(d, (3.0, 18.6), (3.0, 16.1), 'R7\n10k', loc='bottom')
    dot(d, (3.0, 16.1))
    R(d, (3.0, 16.1), (3.0, 13.6), 'R8\n15k', loc='bottom')
    gnd(d, (3.0, 13.6))
    wire(d, (3.0, 16.1), (5.5, 16.1))
    dot(d, (5.5, 16.1))
    C(d, (5.5, 16.1), (5.5, 13.6), 'C8 100 нФ', loc='bottom')
    gnd(d, (5.5, 13.6))
    wire(d, (5.5, 16.1), (7.0, 16.1))
    net(d, (7.0, 16.1), 'USB_DET', 'right', 0.0)
    note(d, (10.0, 18.6), 'C2 — у самого ввода. От него отдельными парами\n'
                          'проводов: усилитель (М7) и лента (М8).\n'
                          'Пока Q1 не стоит, JP1 запаян. Ставим Q1 — JP1 снять.')
    return d


def m_battery():
    """М2. Резерв: 18650 1S2P, BMS, зарядка, буст, управление (не паять)."""
    d = new('М2')
    ybat = 9.9
    c = box(d, 13, 15.5, 'U4 V915 заряд 1S', left=['IN+', 'IN−'], right=['BAT+', 'BAT−'],
            w=4.4, nets={'IN+': 'VBUS', 'IN−': 'GND', 'BAT−': 'GND'}, dnp=True)
    wire(d, c['BAT+'], (19.0, c['BAT+'][1]), (19.0, ybat))
    dot(d, (19.0, ybat))
    d += elm.BatteryDouble().endpoints((3, 5.4), (3, 9.3)).label(
        'BT1\n2×18650\n1S2P', loc='bottom', fontsize=10).color(DNPC)
    text(d, (3.35, 9.0), '+', size=12, color=DNPC)
    b = box(d, 6, 10.5, 'U5 BMS DW01+8205', left=['B+', 'B−'], right=['P+', 'P−'],
            w=4.6, dnp=True, nets={'P−': 'GND'})
    wire(d, (3, 9.3), (3, b['B+'][1]), b['B+'])
    wire(d, (3, 5.4), (3, 4.8), (5.0, 4.8), (5.0, b['B−'][1]), b['B−'])
    wire(d, b['P+'], (34, ybat))
    text(d, (11.6, ybat + 0.35), 'VBAT', size=10.5, color=NETC)
    net(d, (34, ybat), 'VBAT', 'right', 0.0)
    note(d, (6.0, 7.2), 'P− = общая GND.\nB− только на BMS.')
    rail(d, (15.0, 6.6), 'VBAT')
    R(d, (15.0, 6.6), (15.0, 4.1), 'R6\n100k', dnp=True, loc='bottom')
    net(d, (15.0, 4.1), 'BOOST_EN', 'down', 0.4)
    box(d, 18.0, 6.6, 'U2 BD4830G', left=['VDD', 'GND'], right=['VOUT'], w=3.2,
        nets={'VDD': 'VBAT', 'GND': 'GND', 'VOUT': 'BOOST_EN'}, dnp=True,
        sub='порог 3,0 В, открытый сток')
    q3 = elm.NFet().reverse().anchor('drain').at((29.5, 6.2)).color(DNPC)
    d += q3
    net(d, (29.5, 6.2), 'BOOST_EN', 'up', 0.5)
    gnd(d, q3.source)
    net(d, q3.gate, 'USB_ON', 'left', 0.6)
    text(d, (30.0, 4.7), 'Q3 2N7002', size=9.5, color=DNPC)
    t = box(d, 27.5, 14.0, 'U3 TPS61023 (модуль)', left=['VIN', 'EN', 'GND'], right=['VOUT', 'GND '],
            w=5.0, nets={'EN': 'BOOST_EN', 'GND': 'GND', 'GND ': 'GND'}, dnp=True,
            sub='выход поднять до 5,2 В')
    wire(d, t['VIN'], (25.5, t['VIN'][1]), (25.5, ybat))
    dot(d, (25.5, ybat))
    comp(d, elm.Schottky, t['VOUT'], (36.5, t['VOUT'][1]), 'D1 SS54', dnp=True)
    net(d, (36.5, t['VOUT'][1]), '+5V_BUS', 'right', 0.5)
    box(d, 36.0, 7.6, 'U6 MAX17048 0x36', left=['VDD/CELL', 'GND', 'SDA', 'SCL'], w=4.2,
        nets={'VDD/CELL': 'VBAT', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'}, dnp=True)
    note(d, (14.0, 2.0), 'Есть USB → Q3 держит EN = 0, буст выключен. Нет USB → R6 включает буст.\n'
                         'VBAT < 3,0 В → U2 выключает буст (защита 18650 от глубокого разряда).')
    return d


def m_ldo():
    """М3. Линии 3,3 В: отдельный стабилизатор датчиков, ветка RadSens, фильтр микрофона."""
    d = new('М3')
    u = box(d, 2.5, 27.6, 'U7 AP2112K-3.3', left=['VIN', 'EN', 'GND'], right=['VOUT'], w=4.2,
            nets={'GND': 'GND'}, sub='или 2-й AMS1117-3.3\n(тогда C10 = 22 мкФ тантал)')
    wire(d, u['EN'], (1.4, u['EN'][1]), (1.4, u['VIN'][1]))
    dot(d, (1.4, u['VIN'][1]))
    wire(d, u['VIN'], (0.3, u['VIN'][1]))
    dot(d, (0.3, u['VIN'][1]))
    net(d, (0.3, u['VIN'][1]), '+5V_BUS', 'up', 0.4)
    C(d, (0.3, u['VIN'][1]), (0.3, 23.0), 'C9\n10 мкФ', loc='bottom')
    gnd(d, (0.3, 23.0))
    yo = u['VOUT'][1]
    wire(d, u['VOUT'], (16.5, yo))
    dot(d, (8.6, yo))
    C(d, (8.6, yo), (8.6, 24.4), 'C10\n10 мкФ')
    gnd(d, (8.6, 24.4))
    dot(d, (11.6, yo))
    R(d, (11.6, yo), (11.6, 24.4), 'R9 10 Ом')
    dot(d, (11.6, 24.4))
    wire(d, (11.6, 24.4), (16.0, 24.4))
    C(d, (14.2, 24.4), (14.2, 21.9), 'C11\n10 мкФ')
    gnd(d, (14.2, 21.9))
    C(d, (16.0, 24.4), (16.0, 21.9), 'C12\n100 нФ')
    gnd(d, (16.0, 21.9))
    dot(d, (14.2, 24.4))
    net(d, (16.0, 24.4), '+3V3_RAD', 'right', 0.5)
    net(d, (16.5, yo), '+3V3_S', 'right', 0.3)
    # фильтр микрофона
    rail(d, (1.0, 19.4), '+3V3')
    wire(d, (1.0, 19.4), (1.0, 19.0))
    d += elm.Inductor2().endpoints((1.0, 19.0), (5.0, 19.0)).label('FB1 600 Ом@100 МГц', fontsize=9.5)
    wire(d, (5.0, 19.0), (8.5, 19.0))
    dot(d, (6.0, 19.0))
    C(d, (6.0, 19.0), (6.0, 16.5), 'C13\n10 мкФ')
    gnd(d, (6.0, 16.5))
    dot(d, (8.0, 19.0))
    C(d, (8.0, 19.0), (8.0, 16.5), 'C14\n100 нФ')
    gnd(d, (8.0, 16.5))
    net(d, (8.5, 19.0), '+3V3_MIC', 'right', 0.4)
    note(d, (0.0, 15.2), '+3V3_S: SCD40, SGP41, DS3231.  +3V3_RAD: только RadSens\n'
                         '(R9 + C11 отвязывают его от импульсов SCD40 до 200 мА).\n'
                         '+3V3 — выход AMS1117 платы ESP32: логика, подтяжки, PCF8574.')
    return d


def m_mcu():
    """М4. Плата ESP32-S3 WROOM CAM с камерой."""
    d = new('М4')
    left = ['5V', '3V3', 'GND', 'EN', 'GPIO0 (BOOT)', 'GPIO3', 'GPIO4', 'GPIO5', 'GPIO44']
    right = ['GPIO1', 'GPIO2', 'GPIO38', 'GPIO39', 'GPIO40', 'GPIO42', 'GPIO43',
             'GPIO14', 'GPIO21', 'GPIO41', 'GPIO47', 'GPIO48']
    nets = {'5V': '+5V_BUS', '3V3': '+3V3', 'GND': 'GND', 'GPIO0 (BOOT)': 'NC',
            'GPIO3': 'USB_DET', 'GPIO4': 'I2C_SDA', 'GPIO5': 'I2C_SCL', 'GPIO44': 'NC',
            'GPIO1': 'T_CS', 'GPIO40': 'SPI_MISO', 'GPIO42': 'LCD_CS', 'GPIO43': 'LCD_DC',
            'GPIO41': 'I2S_SD_MIC', 'GPIO47': 'I2S_DOUT', 'GPIO48': 'LED_DATA'}
    u = box(d, 12, 27.5, 'U1 ESP32-S3 WROOM CAM (N16R8)', left=left, right=right, w=7.5,
            pitch=0.9, nets=nets, netlen=0.8)
    note(d, (2.5, u['3V3'][1] - 0.25), 'выход AMS1117 платы')
    note(d, (2.5, u['GPIO44'][1] - 0.25), 'занят CH343')
    e = u['EN']
    wire(d, e, (9.6, e[1]))
    R(d, (9.6, e[1]), (7.1, e[1]), 'R15 1k')
    net(d, (7.1, e[1]), 'LCD_RST', 'left', 0.4)

    def series(pin, ref, val, netname):
        nonlocal d
        a = u[pin]
        R(d, a, (a[0] + 2.5, a[1]), f'{ref} {val}')
        net(d, (a[0] + 2.5, a[1]), netname, 'right', 0.4)

    series('GPIO2', 'R16', '100', 'LCD_BL')
    series('GPIO38', 'R10', '33', 'SPI_MOSI')
    series('GPIO39', 'R11', '33', 'SPI_SCK')
    series('GPIO14', 'R22', '33', 'I2S_BCLK')
    series('GPIO21', 'R23', '33', 'I2S_WS')
    # камера на плате
    yb = 27.5 - 0.9 * 13
    cb = box(d, 12, yb - 2.2, 'Камера OV2640 (шлейф 24 pin, на плате)', left=['SIOD', 'SIOC'],
             right=['D0–D7, VSYNC,', 'HREF, PCLK, XCLK'], w=7.5, pitch=0.6,
             nets={'SIOD': 'I2C_SDA', 'SIOC': 'I2C_SCL'}, netlen=0.8)
    note(d, (12.2, yb - 4.3), 'разведена на плате: GPIO4–13, 15–18\n'
                              'SCCB = общая шина I2C (адрес 0x30)\nPSRAM 35–37, USB 19/20 — не трогать')
    note(d, (1.0, yb - 1.0), 'Лог Serial — через\nвторой USB-C (OTG):\nGPIO43 занят LCD_DC.')
    return d


def m_display():
    """М5. Дисплей 4.0" ST7796S + тач XPT2046."""
    d = new('М5')
    pins = ['1 VCC', '2 GND', '3 CS', '4 RESET', '5 DC/RS', '6 SDI(MOSI)', '7 SCK', '8 LED',
            '9 SDO(MISO)', '10 T_CLK', '11 T_CS', '12 T_DIN', '13 T_DO', '14 T_IRQ']
    dn = {'1 VCC': '+5V_BUS', '2 GND': 'GND', '3 CS': 'LCD_CS', '4 RESET': 'LCD_RST', '5 DC/RS': 'LCD_DC',
          '6 SDI(MOSI)': 'SPI_MOSI', '7 SCK': 'SPI_SCK', '8 LED': 'LCD_BL', '9 SDO(MISO)': 'NC',
          '10 T_CLK': 'SPI_SCK', '11 T_CS': 'T_CS', '12 T_DIN': 'SPI_MOSI', '13 T_DO': 'SPI_MISO',
          '14 T_IRQ': 'NC'}
    L = box(d, 6, 27.5, 'J2 дисплей 4.0" 480×320 SPI', left=pins, w=6.0, pitch=0.9, nets=dn, netlen=0.8)
    note(d, (12.6, L['8 LED'][1] + 0.25), 'активный 1')
    note(d, (12.6, L['9 SDO(MISO)'][1] + 0.25), 'НЕ подключать')
    y0 = 27.5 - 0.9 * 15 - 0.8
    items = [('R18', '10k', 'LCD_CS', 'up'), ('R19', '10k', 'T_CS', 'up'), ('R17', '100k', 'LCD_BL', 'dn')]
    for i, (ref, val, nm, kind) in enumerate(items):
        x = 1.0 + i * 3.2
        if kind == 'up':
            rail(d, (x, y0), '+3V3')
            R(d, (x, y0), (x, y0 - 2.5), f'{ref}\n{val}', loc='bottom')
            net(d, (x, y0 - 2.5), nm, 'down', 0.4)
        else:
            net(d, (x, y0), nm, 'up', 0.0)
            R(d, (x, y0), (x, y0 - 2.5), f'{ref}\n{val}', loc='bottom')
            gnd(d, (x, y0 - 2.5))
    rail(d, (12.75, y0), '+5V_BUS')
    wire(d, (11.0, y0), (14.5, y0))
    C(d, (11.0, y0), (11.0, y0 - 2.5), 'C15\n10 мкФ', loc='bottom')
    C(d, (14.5, y0), (14.5, y0 - 2.5), 'C16\n100 нФ')
    gnd(d, (11.0, y0 - 2.5))
    gnd(d, (14.5, y0 - 2.5))
    note(d, (1.0, y0 - 4.2), 'C15, C16 — на разъёме J2. Подтяжки CS: при сбросе\n'
                             'дисплей и тач молчат; R17 гасит подсветку до старта.')
    return d


def m_sensors():
    """М6. Датчики на шине I2C (100 кГц), подтяжки шины."""
    d = new('М6')
    for i, (ref, nm) in enumerate([('R20', 'I2C_SDA'), ('R21', 'I2C_SCL')]):
        x = 1.5 + i * 3.5
        rail(d, (x, 27.4), '+3V3')
        R(d, (x, 27.4), (x, 24.9), f'{ref}\n4,7k', loc='bottom')
        net(d, (x, 24.9), nm, 'down', 0.4)
    note(d, (0.3, 22.8), 'Подтяжки только к +3V3.\nСумма с модулями\n1,5…4,7 кОм.')

    def sensor(x, y, title, pins, nets, sub=None, w=4.6):
        return box(d, x, y, title, left=pins, w=w, nets=nets, netlen=0.7, sub=sub)

    sensor(13, 28.5, 'U8 SCD40 0x62', ['VDD', 'GND', 'SDA', 'SCL'],
           {'VDD': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'},
           sub='C17 10 мкФ + C18 100 нФ у модуля')
    sensor(13, 22.0, 'U9 GY-SGP41 0x59', ['VCC', 'GND', 'SDA', 'SCL'],
           {'VCC': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'},
           sub='C19 100 нФ у модуля')
    sensor(13, 15.5, 'U11 DS3231 ZS-042 0x68', ['VCC', 'GND', 'SDA', 'SCL', 'SQW', '32K'],
           {'VCC': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL', 'SQW': 'NC', '32K': 'NC'},
           sub='с CR2032: выпаять 200 Ом подзарядки')
    sensor(27, 28.5, 'U10 SPS30 0x69', ['1 VDD', '2 SDA', '3 SCL', '4 SEL', '5 GND'],
           {'1 VDD': '+5V_BUS', '2 SDA': 'I2C_SDA', '3 SCL': 'I2C_SCL', '4 SEL': 'GND', '5 GND': 'GND'},
           sub='SEL на GND = I2C. Провода ≤ 10 см')
    sensor(27, 21.0, 'U12 RadSens ULPC 0x66', ['VCC', 'GND', 'SDA', 'SCL', 'INT'],
           {'VCC': '+3V3_RAD', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL', 'INT': 'NC'},
           sub='только 3,0–3,5 В! На СБМ-20 ~400 В')
    return d


def m_audio():
    """М7. Звук: микрофон INMP441 и усилитель MAX98357A на общем I2S."""
    d = new('М7')
    m = box(d, 3.5, 27, 'U15 INMP441', left=['VDD', 'GND', 'SCK', 'WS', 'L/R'], right=['SD'],
            w=4.0, nets={'VDD': '+3V3_MIC', 'GND': 'GND', 'SCK': 'I2S_BCLK', 'WS': 'I2S_WS', 'L/R': 'GND'},
            netlen=0.8, sub='L/R на GND = левый канал\nC25 100 нФ у VDD')
    s = m['SD']
    wire(d, s, (11.5, s[1]))
    dot(d, (9.8, s[1]))
    R(d, (9.8, s[1]), (9.8, s[1] - 2.5), 'R36\n100k')
    gnd(d, (9.8, s[1] - 2.5))
    net(d, (11.5, s[1]), 'I2S_SD_MIC', 'right', 0.3)

    a = box(d, 22, 27, 'U16 MAX98357A', left=['VIN', 'GND', 'BCLK', 'LRC', 'DIN', 'SD', 'GAIN'],
            right=['OUT+', 'OUT−'], w=4.4,
            nets={'GND': 'GND', 'BCLK': 'I2S_BCLK', 'LRC': 'I2S_WS', 'DIN': 'I2S_DOUT', 'GAIN': 'NC'},
            netlen=0.8, sub='GAIN свободен = 9 дБ')
    v = a['VIN']
    wire(d, v, (18.5, v[1]))
    net(d, (18.5, v[1]), '+5V_BUS', 'left', 0.3)
    dot(d, (20.5, v[1]))
    wire(d, (20.5, v[1]), (20.5, 28.6), (16.5, 28.6))
    Cpol(d, (16.5, 28.6), (16.5, 26.1), 'C26\n100 мкФ', loc='bottom')
    gnd(d, (16.5, 26.1))
    wire(d, (16.5, 28.6), (14.5, 28.6))
    C(d, (14.5, 28.6), (14.5, 26.1), 'C27\n100 нФ', loc='bottom')
    gnd(d, (14.5, 26.1))
    # SD усилителя: перемычка JP3 — сейчас на +3V3, позже на PCF8574 P5
    sd = a['SD']
    wire(d, sd, (19.0, sd[1]), (19.0, 19.0))
    dot(d, (19.0, 19.0))
    text(d, (19.3, 19.9), 'JP3', size=10)
    wire(d, (19.0, 19.0), (19.0, 18.2))
    d += elm.Dot(open=True).at((19.0, 18.2))
    d += elm.Dot(open=True).at((17.6, 17.2))
    d += elm.Dot(open=True).at((20.4, 17.2))
    wire(d, (19.0, 18.2), (17.6, 17.2))
    net(d, (17.6, 17.2), '+3V3 (сейчас)', 'down', 0.5)
    net(d, (20.4, 17.2), 'AMP_SD (с PCF8574)', 'down', 0.5)
    o1, o2 = a['OUT+'], a['OUT−']
    wire(d, o1, (29.5, o1[1]))
    wire(d, o2, (29.5, o2[1]))
    sp = elm.Speaker().anchor('in1').at((29.5, o1[1])).label('LS1\n27 мм\n4 Ом 3 Вт', fontsize=10, loc='right')
    d += sp
    wire(d, sp.in2, (29.5, o2[1]))
    note(d, (0.5, 18.2), 'BCLK и WS общие (33 Ом у ESP32, М4).\n'
                         'Провода I2S ≤ 15 см, рядом GND.\n'
                         'OUT+/OUT− не сажать на GND.')
    note(d, (22.5, 15.2), 'Пока нет PCF8574: JP3 на +3V3,\n'
                          'усилитель всегда включён\n(левый канал, прошивка шлёт моно).')
    return d


def m_strip():
    """М8. Адресная лента WS2812B 5 В."""
    d = new('М8')
    u = box(d, 4, 11, 'U14 74AHCT1G125', left=['A', 'OE', 'GND'], right=['Y', 'VCC'], w=4.4,
            nets={'A': 'LED_DATA', 'OE': 'GND', 'GND': 'GND', 'VCC': '+5V_BUS'}, netlen=0.8,
            sub='C28 100 нФ у VCC. Вход ТТЛ: 3,3 В = «1»')
    y = u['Y']
    R(d, y, (y[0] + 2.5, y[1]), 'R37 330')
    wire(d, (y[0] + 2.5, y[1]), (16.0, y[1]))
    j = box(d, 16.4, 11.3, 'J3 лента WS2812B 5 В', left=['DIN', '+5V', 'GND'], w=4.8,
            nets={'GND': 'GND'}, netlen=0.0)
    wire(d, (16.0, y[1]), (16.0, j['DIN'][1]), j['DIN'])
    p5 = j['+5V']
    wire(d, p5, (13.0, p5[1]))
    dot(d, (14.5, p5[1]))
    Cpol(d, (14.5, p5[1]), (14.5, p5[1] - 2.5), 'C29\n1000 мкФ', loc='bottom')
    gnd(d, (14.5, p5[1] - 2.5))
    net(d, (13.0, p5[1]), '+5V_BUS', 'down', 0.6)
    note(d, (0.5, 5.0), 'Питание ленты отдельной парой проводов от C2 (М1), C29 у начала ленты.\n'
                        'До 60 мА на светодиод при белом 100% — яркость ограничена в прошивке.\n'
                        'WS2812 на плате ESP32 (тоже GPIO48) повторяет первый светодиод.')
    return d


def m_controls():
    """М9. Энкодер, тумблеры, светодиод камеры через PCF8574 (когда купишь)."""
    d = new('М9')
    p = box(d, 21, 28.5, 'U13 PCF8574 0x20',
            left=['VCC', 'GND', 'SDA', 'SCL', 'A0', 'A1', 'A2', 'INT'],
            right=['P0', 'P1', 'P2', 'P3', 'P4', 'P5', 'P6', 'P7'], w=4.6,
            nets={'VCC': '+3V3', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL',
                  'A0': 'GND', 'A1': 'GND', 'A2': 'GND', 'INT': 'NC',
                  'P0': 'ENC_A', 'P1': 'ENC_B', 'P2': 'ENC_SW', 'P3': 'SW_CAM', 'P4': 'SW_MIC',
                  'P5': 'AMP_SD', 'P6': 'LED_CAM_N', 'P7': 'резерв'}, netlen=0.7, dnp=True)

    def chan(x, top, sw_label, netname, rp, rs, cc, cval):
        nonlocal d
        rail(d, (x + 1.2, top), '+3V3')
        R(d, (x + 1.2, top), (x + 1.2, top - 2.2), f'{rp}\n10k', loc='bottom', dnp=True)
        n = (x + 1.2, top - 2.2)
        dot(d, n)
        d += elm.Switch().endpoints(n, (x + 1.2, top - 4.6)).label(sw_label, fontsize=9.5, loc='bottom').color(DNPC)
        gnd(d, (x + 1.2, top - 4.6))
        R(d, n, (x + 3.7, n[1]), f'{rs} 10k', dnp=True)
        dot(d, (x + 3.7, n[1]))
        C(d, (x + 3.7, n[1]), (x + 3.7, n[1] - 2.2), f'{cc}\n{cval}', loc='bottom', dnp=True)
        gnd(d, (x + 3.7, n[1] - 2.2))
        net(d, (x + 3.7, n[1]), netname, 'right', 0.5)

    chan(0.0, 28.6, 'SW1 A', 'ENC_A', 'R25', 'R26', 'C20', '10 нФ')
    chan(8.0, 28.6, 'SW1 B', 'ENC_B', 'R27', 'R28', 'C21', '10 нФ')
    chan(0.0, 21.6, 'SW1 кнопка', 'ENC_SW', 'R29', 'R30', 'C22', '10 нФ')
    chan(8.0, 21.6, 'SW2 камера', 'SW_CAM', 'R31', 'R32', 'C23', '100 нФ')
    chan(0.0, 14.6, 'SW3 микрофон', 'SW_MIC', 'R33', 'R34', 'C24', '100 нФ')
    rail(d, (10.0, 14.6), '+3V3')
    R(d, (10.0, 14.6), (10.0, 12.1), 'R35\n1k', loc='bottom', dnp=True)
    d += elm.LED().endpoints((10.0, 12.1), (10.0, 9.6)).label('D3 «камера»', fontsize=10, loc='bottom').color(DNPC)
    net(d, (10.0, 9.6), 'LED_CAM_N', 'down', 0.4)
    note(d, (14.0, 14.6), 'Прошивка работает и без PCF8574:\n'
                          'всё управление с экрана. Когда\n'
                          'поставишь — тумблеры главные,\n'
                          'JP3 в М7 переставить на AMP_SD.\n'
                          'Энкодер опрашивается раз в 2 мс.')
    return d


# ============================ КОМПОНОВКА =====================================

MODULES = [
    # (функция, номер, название, цвет фона)
    (m_usb, 'М1', 'Вход питания USB-C 5 В', '#fff4e5'),
    (m_ldo, 'М3', 'Линии 3,3 В', '#fff4e5'),
    (m_battery, 'М2', 'Резерв: аккумулятор 1S2P — пока не паять', '#f2f2f2'),
    (m_mcu, 'М4', 'Контроллер ESP32-S3 + камера', '#eaf2fb'),
    (m_display, 'М5', 'Дисплей и тач (SPI)', '#eaf7ee'),
    (m_sensors, 'М6', 'Датчики (I2C, 100 кГц)', '#f3eefa'),
    (m_audio, 'М7', 'Звук (I2S)', '#fdeef0'),
    (m_strip, 'М8', 'Адресная лента', '#eef8f8'),
    (m_controls, 'М9', 'Энкодер и тумблеры (PCF8574) — когда купишь', '#f2f2f2'),
]
ROWS = [['М1', 'М3', 'М2'], ['М4', 'М5', 'М6'], ['М7', 'М8', 'М9']]

# Структурная схема: связи модулей (откуда, куда, подпись)
LINKS = [('М1', 'М3', '+5V'), ('М1', 'М4', '+5V'), ('М1', 'М5', '+5V'), ('М1', 'М7', '+5V'),
         ('М1', 'М8', '+5V'), ('М1', 'М6', '+5V SPS30'), ('М3', 'М6', '3,3 В'), ('М3', 'М7', '3,3 В мик.'),
         ('М2', 'М1', 'резерв'),
         ('М4', 'М5', 'SPI'), ('М4', 'М6', 'I2C'), ('М4', 'М7', 'I2S'), ('М4', 'М8', 'GPIO48'),
         ('М4', 'М9', 'I2C')]

PT = 1.0  # масштаб svg-модулей (pt)
PAD, GAP, TITLE_H = 18, 26, 30


def module_svg(fn):
    d = fn()
    path = os.path.join('/tmp', f'_mod_{fn.__name__}.svg')
    d.save(path)
    s = open(path).read()
    vb = [float(v) for v in re.search(r'viewBox="([^"]+)"', s).group(1).split()]
    inner = s[s.index('>', s.index('<svg')) + 1: s.rindex('</svg>')]
    return vb, inner


def overview(x, y, w, h):
    """Структурная схема: шина +5V_BUS сверху, сигнальные связи от М4."""
    names = {k: t.split(' — ')[0] for _, k, t, _ in MODULES}
    fills = {k: c for _, k, _, c in MODULES}
    bw, bh = 215, 46
    pos = {'М1': (0.08, 0.40), 'М3': (0.24, 0.40), 'М4': (0.42, 0.40),
           'М2': (0.08, 0.85), 'М9': (0.42, 0.85),
           'М5': (0.58, 0.85), 'М6': (0.70, 0.85), 'М7': (0.82, 0.85), 'М8': (0.94, 0.85)}
    c = {k: (x + p[0] * w, y + p[1] * h) for k, p in pos.items()}
    o = [f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#ffffff" stroke="#10131a" stroke-width="1.2"/>',
         f'<text x="{x + 12}" y="{y + 24}" font-size="16" font-weight="600">Структура: модули и связи</text>']

    def line(x1, y1, x2, y2, col, wd=2, dash=''):
        o.append(f'<line x1="{x1:.0f}" y1="{y1:.0f}" x2="{x2:.0f}" y2="{y2:.0f}" stroke="{col}" '
                 f'stroke-width="{wd}"{(" stroke-dasharray=" + chr(34) + dash + chr(34)) if dash else ""}/>')

    def label(px, py, t, col, anchor='middle'):
        o.append(f'<text x="{px:.0f}" y="{py:.0f}" font-size="12.5" fill="{col}" text-anchor="{anchor}" '
                 f'paint-order="stroke" stroke="#fff" stroke-width="4">{t}</text>')

    PW = '#c1121f'
    by = y + 0.16 * h
    # шина +5V_BUS
    x1 = c['М1'][0]
    line(x1, c['М1'][1] - bh / 2, x1, by, PW, 3)
    line(x1, by, c['М8'][0], by, PW, 3)
    label(x1 + 60, by - 8, '+5V_BUS', PW, 'start')
    for k in ('М3', 'М4', 'М5', 'М6', 'М7', 'М8'):
        line(c[k][0], by, c[k][0], c[k][1] - bh / 2, PW, 2)
        o.append(f'<circle cx="{c[k][0]:.0f}" cy="{by:.0f}" r="4" fill="{PW}"/>')
    # резерв -> М1
    line(c['М2'][0], c['М2'][1] - bh / 2, x1, c['М1'][1] + bh / 2, PW, 2, '7 5')
    label(x1 + 8, (c['М1'][1] + c['М2'][1]) / 2, 'резерв (позже)', PW, 'start')
    # 3,3 В от М3
    BL = '#1a5fb4'
    G3 = '#7a4b00'
    yy = c['М3'][1] + bh / 2 + 26
    line(c['М3'][0], c['М3'][1] + bh / 2, c['М3'][0], yy, G3, 2)
    line(c['М3'][0], yy, c['М7'][0] + 30, yy, G3, 2)
    for k, dx in (('М6', 30), ('М7', 30)):
        line(c[k][0] + dx, yy, c[k][0] + dx, c[k][1] - bh / 2, G3, 2)
    label(c['М3'][0] + 8, yy - 6, '3,3 В датчиков и микрофона', G3, 'start')
    # сигналы от М4
    sx, sy = c['М4'][0] + bh, c['М4'][1] + bh / 2
    sig = [('М9', 'I2C (позже)'), ('М5', 'SPI'), ('М6', 'I2C'), ('М7', 'I2S'), ('М8', 'GPIO48')]
    ys = c['М4'][1] + bh / 2 + 52
    for i, (k, t) in enumerate(sig):
        if k == 'М9':
            line(c['М4'][0], c['М4'][1] + bh / 2, c['М9'][0], c['М9'][1] - bh / 2, BL, 2, '7 5')
            label(c['М4'][0] + 8, c['М9'][1] - bh / 2 - 12, t, BL, 'start')
            continue
        tx = c[k][0] - 30
        line(sx, sy, sx, ys, BL, 2) if i == 1 else None
        line(sx, ys, tx, ys, BL, 2)
        line(tx, ys, tx, c[k][1] - bh / 2, BL, 2)
        label(tx - 6, c[k][1] - bh / 2 - 6, t, BL, 'end')
    for k, (px, py) in c.items():
        dash = ' stroke-dasharray="6 4"' if k in ('М2', 'М9') else ''
        o.append(f'<rect x="{px - bw / 2:.0f}" y="{py - bh / 2:.0f}" width="{bw}" height="{bh}" rx="6" '
                 f'fill="{fills[k]}" stroke="#10131a" stroke-width="1.4"{dash}/>')
        o.append(f'<text x="{px:.0f}" y="{py - 4:.0f}" font-size="15" font-weight="600" text-anchor="middle">{k}</text>')
        t = names[k] if len(names[k]) <= 31 else names[k][:30] + '…'
        o.append(f'<text x="{px:.0f}" y="{py + 14:.0f}" font-size="11.5" text-anchor="middle">{t}</text>')
    return '\n'.join(o)


def build():
    mods = {}
    for fn, key, title, fill in MODULES:
        mods[key] = (module_svg(fn), title, fill)
    # раскладка по рядам
    placed = []
    yy = 0
    sheet_w = 0
    for row in ROWS:
        xx = 0
        row_h = 0
        for key in row:
            (vb, inner), title, fill = mods[key]
            w, h = vb[2] + 2 * PAD, vb[3] + 2 * PAD + TITLE_H
            placed.append((key, xx, yy, w, h, vb, inner, title, fill))
            xx += w + GAP
            row_h = max(row_h, h)
        sheet_w = max(sheet_w, xx - GAP)
        # выравниваем высоту рамок в ряду
        for i in range(len(placed) - len(row), len(placed)):
            k, x0, y0, w, h, vb, inner, title, fill = placed[i]
            placed[i] = (k, x0, y0, w, row_h, vb, inner, title, fill)
        yy += row_h + GAP
    # последняя рамка ряда растягивается до правого края
    for r0 in range(0, len(placed), 3):
        k, x0, y0, w, h, vb, inner, title, fill = placed[r0 + 2]
        placed[r0 + 2] = (k, x0, y0, sheet_w - x0, h, vb, inner, title, fill)
    body_h = yy - GAP
    head_h = 520
    M = 40
    W = sheet_w + 2 * M
    H = head_h + body_h + 2 * M + 60
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" '
             f'font-family="DejaVu Sans, sans-serif">',
             f'<rect x="0" y="0" width="{W}" height="{H}" fill="#ffffff"/>',
             f'<rect x="10" y="10" width="{W - 20}" height="{H - 20}" fill="none" stroke="#10131a" stroke-width="2"/>',
             f'<text x="{M}" y="{M + 30}" font-size="34" font-weight="600">AegisDesk v2 — общая электрическая схема</text>',
             f'<text x="{M}" y="{M + 62}" font-size="17">Ред. B, 14.12.2026. Все модули на одном листе. '
             f'Цепи с одинаковыми синими именами соединены. Серым — не паять сейчас (DNP).</text>']
    # легенда и структурная схема
    lx = M
    ly = M + 100
    legend = [('#000000', 'запаять сейчас'), ('#888888', 'DNP, пока не паять'),
              ('#1a5fb4', 'имя цепи (соединение по имени)'), ('#7a4b00', 'примечание')]
    for i, (c, t) in enumerate(legend):
        parts.append(f'<line x1="{lx}" y1="{ly + i * 26}" x2="{lx + 30}" y2="{ly + i * 26}" stroke="{c}" stroke-width="3"/>')
        parts.append(f'<text x="{lx + 40}" y="{ly + i * 26 + 5}" font-size="15">{t}</text>')
    info = ['Распиновка ESP32-S3 (как в include/pins.h):',
            'GPIO1 T_CS · GPIO2 подсветка (ШИМ) · GPIO3 USB_DET',
            'GPIO4/5 I2C SDA/SCL (общая с камерой) · GPIO14 I2S BCLK',
            'GPIO21 I2S WS · GPIO38/39/40 SPI MOSI/SCK/MISO',
            'GPIO41 I2S от микрофона · GPIO42 LCD_CS · GPIO43 LCD_DC',
            'GPIO47 I2S на усилитель · GPIO48 лента · EN → RESET дисплея',
            'Не трогать: GPIO44 (CH343), 0 (BOOT), 4–13, 15–18 (камера),',
            '19/20 (USB), 35–37 (PSRAM).',
            '',
            'Адреса I2C: 0x20 PCF8574 · 0x30 камера · 0x36 MAX17048',
            '0x57/0x68 DS3231 · 0x59 SGP41 · 0x62 SCD40 · 0x66 RadSens · 0x69 SPS30']
    for i, t in enumerate(info):
        parts.append(f'<text x="{lx}" y="{ly + 140 + i * 22}" font-size="15"'
                     f'{" font-weight=\"600\"" if i in (0, 9) and False else ""}>{t}</text>')
    ow = sheet_w * 0.66
    parts.append(overview(M + sheet_w - ow, M + 90, ow, head_h - 110))
    # модули
    oy = M + head_h
    for key, x0, y0, w, h, vb, inner, title, fill in placed:
        X, Y = M + x0, oy + y0
        parts.append(f'<rect x="{X}" y="{Y}" width="{w}" height="{h}" rx="8" fill="{fill}" '
                     f'stroke="#10131a" stroke-width="1.5" stroke-dasharray="9 5"/>')
        parts.append(f'<text x="{X + 14}" y="{Y + 24}" font-size="20" font-weight="600">{key}. {title}</text>')
        tx, ty = X + PAD - vb[0], Y + TITLE_H + PAD - vb[1]
        parts.append(f'<g transform="translate({tx:.1f},{ty:.1f})">{inner}</g>')
    # штамп
    sx, sy = W - 560, H - 80
    parts.append(f'<rect x="{sx}" y="{sy}" width="540" height="60" fill="#fff" stroke="#10131a" stroke-width="1.5"/>')
    parts.append(f'<text x="{sx + 14}" y="{sy + 25}" font-size="16">AegisDesk v2 — общая схема (модульная)</text>')
    parts.append(f'<text x="{sx + 14}" y="{sy + 48}" font-size="13">Ред. B · 14.12.2026 · первая сборка, питание от USB</text>')
    parts.append('</svg>')
    svg = '\n'.join(parts)
    open(os.path.join(OUT, 'AegisDesk_v2_schema_full.svg'), 'w').write(svg)
    return W, H


if __name__ == '__main__':
    print(build())
