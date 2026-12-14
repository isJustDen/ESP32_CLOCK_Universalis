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
    """М1. Вход питания: готовый модуль USB-C, общий конденсатор C2, детектор USB."""
    d = new('М1')
    a = box(d, 1.5, 27, 'A1 модуль USB-C 5 В', right=['1 V+ (VBUS)', '2 GND'], w=5.0,
            nets={'2 GND': 'GND'}, sub='модуль с резисторами 5,1k на CC\n(иначе зарядник C–C не даст 5 В)')
    yv = a['1 V+ (VBUS)'][1]
    wire(d, a['1 V+ (VBUS)'], (10.5, yv))
    text(d, (7.2, yv + 0.35), 'VBUS', size=10, color=NETC)
    dot(d, (8.5, yv))
    # JP1 — провод сейчас; на этапе резерва вместо него модуль ИБП (М2)
    text(d, (11.6, yv + 0.9), 'JP1 провод', size=10, halign='center')
    wire(d, (10.5, yv), (12.7, yv))
    dot(d, (10.5, yv))
    dot(d, (12.7, yv))
    note(d, (9.5, yv - 0.4), 'снять, когда\nставим ИБП (М2)')
    wire(d, (12.7, yv), (21.0, yv))
    dot(d, (15.0, yv))
    Cpol(d, (15.0, yv), (15.0, yv - 2.6), 'C2\n1000–2200 мкФ 10 В', loc='bottom')
    gnd(d, (15.0, yv - 2.6))
    net(d, (21.0, yv), '+5V_BUS', 'right', 0.0)
    # делитель USB_DET — два резистора прямо в проводе
    wire(d, (8.5, yv), (8.5, yv - 3.2))
    R(d, (8.5, yv - 3.2), (8.5, yv - 5.7), 'R7\n10k', loc='bottom')
    dot(d, (8.5, yv - 5.7))
    R(d, (8.5, yv - 5.7), (8.5, yv - 8.2), 'R8\n15k', loc='bottom')
    gnd(d, (8.5, yv - 8.2))
    wire(d, (8.5, yv - 5.7), (11.0, yv - 5.7))
    net(d, (11.0, yv - 5.7), 'USB_DET', 'right', 0.0)
    note(d, (0.5, yv - 10.2),
         'C2 — на клеммнике +5V/GND, рядом с усилителем.\n'
         'От него отдельными парами проводов: плата ESP32, дисплей,\n'
         'SPS30, усилитель (М7), лента (М8).\n'
         'R7, R8 — выводные 0,25 Вт, паяются в разрыв провода\n'
         'и прячутся в термоусадку. 5 В × 15/25 = 3,0 В на GPIO3.')
    return d


def m_battery():
    """М2. Резерв: готовый модуль ИБП 1S и MAX17048 (позже)."""
    d = new('М2')
    u = box(d, 3.0, 27, 'A2 модуль ИБП 1S (зарядка + защита + 5 В)',
            left=['1 IN+ (5 В)', '2 IN−'], right=['3 OUT+ (5 В)', '4 OUT−', '5 BAT+', '6 BAT−'], w=9.0,
            nets={'1 IN+ (5 В)': 'VBUS', '2 IN−': 'GND', '3 OUT+ (5 В)': '+5V_BUS', '4 OUT−': 'GND'},
            dnp=True, netlen=0.8, sub='подберу на этапе резерва: проход USB без провала,\n'
                                      'отсечка разряда ~3,0 В, ток 5 В от 2,5 А')
    b5, b6 = u['5 BAT+'], u['6 BAT−']
    wire(d, b5, (16.0, b5[1]))
    wire(d, b6, (14.6, b6[1]), (14.6, b6[1] - 1.6))
    d += elm.BatteryDouble().endpoints((16.0, b6[1] - 4.2), (16.0, b5[1])).label(
        'BT1 2×18650\n1S2P', loc='bottom', fontsize=10).color(DNPC)
    wire(d, (14.6, b6[1] - 1.6), (14.6, b6[1] - 4.2), (16.0, b6[1] - 4.2))
    dot(d, (16.0, b5[1]))
    net(d, (16.0, b5[1]), 'VBAT', 'right', 1.0)
    box(d, 22.0, 27, 'A3 модуль MAX17048 0x36', left=['1 VCC', '2 GND', '3 SDA', '4 SCL', '5 CELL'], w=5.0,
        nets={'1 VCC': '+3V3', '2 GND': 'GND', '3 SDA': 'I2C_SDA', '4 SCL': 'I2C_SCL', '5 CELL': 'VBAT'},
        dnp=True, netlen=0.8, sub='уровень заряда по I2C')
    note(d, (0.5, 17.6), 'Пока не паять. Вместо дискретного ключа, буста и супервизора\n'
                         '(ред. A/B) — один готовый модуль. Подключение: USB → A2 IN,\n'
                         'A2 OUT → +5V_BUS, JP1 в М1 при этом снять.\n'
                         'Ячейки перед параллелью выровнять до ±0,05 В.')
    return d


def m_ldo():
    """М3. Линия 3,3 В для датчиков: готовый модуль AMS1117-3.3."""
    d = new('М3')
    box(d, 3.0, 27, 'A4 модуль AMS1117-3.3', left=['1 VIN (5 В)', '2 GND'], right=['3 VOUT 3,3 В'], w=6.0,
        nets={'1 VIN (5 В)': '+5V_BUS', '2 GND': 'GND', '3 VOUT 3,3 В': '+3V3_S'}, netlen=0.8,
        sub='конденсаторы уже на модуле')
    note(d, (0.5, 23.0), '+3V3_S: SCD40, SGP41, DS3231, RadSens.\n'
                         'Отдельно от 3V3 платы ESP32: меньше нагрева\n'
                         'и импульсов возле датчиков.\n'
                         '+3V3 — вывод 3V3 платы ESP32 (её AMS1117):\n'
                         'микрофон, PCF8574, MAX17048.')
    return d


# Гребёнки платы: порядок как у ESP32-S3-DevKitC-1 (Freenove повторяет его).
J1 = ['3V3', '3V3', 'RST', '4', '5', '6', '7', '15', '16', '17', '18', '8', '3', '46',
      '9', '10', '11', '12', '13', '14', '5V', 'GND']
J3 = ['GND', '43 TX', '44 RX', '1', '2', '42', '41', '40', '39', '38', '37', '36', '35', '0',
      '45', '48', '47', '21', '20', '19', 'GND', 'GND']
MCU_NETS = {'3V3': '+3V3', 'RST': 'LCD_RST', '4': 'I2C_SDA', '5': 'I2C_SCL', '3': 'USB_DET', '14': 'I2S_BCLK',
            '5V': '+5V_BUS', 'GND': 'GND', '43 TX': 'LCD_DC', '1': 'T_CS', '2': 'LCD_BL', '42': 'LCD_CS',
            '41': 'I2S_SD_MIC', '40': 'SPI_MISO', '39': 'SPI_SCK', '38': 'SPI_MOSI', '48': 'LED_DATA',
            '47': 'I2S_DOUT', '21': 'I2S_WS'}
MCU_BUSY = {'6': 'камера', '7': 'камера', '15': 'камера', '16': 'камера', '17': 'камера', '18': 'камера',
            '8': 'камера', '9': 'камера', '10': 'камера', '11': 'камера', '12': 'камера', '13': 'камера',
            '46': 'свободен', '44 RX': 'CH343', '37': 'PSRAM', '36': 'PSRAM', '35': 'PSRAM', '0': 'BOOT',
            '45': 'свободен', '20': 'USB', '19': 'USB'}


def m_mcu():
    """М4. Плата ESP32-S3 WROOM CAM: обе гребёнки в физическом порядке."""
    d = new('М4')
    left = [f'J1-{i + 1}  {n}' for i, n in enumerate(J1)]
    right = [f'{n}  J3-{i + 1}' for i, n in enumerate(J3)]
    nets = {}
    for i, n in enumerate(J1):
        if n in MCU_NETS and not (n == '3V3' and i == 1):
            nets[left[i]] = MCU_NETS[n]
        if n == 'GND':
            nets[left[i]] = 'GND'
    for i, n in enumerate(J3):
        if n in MCU_NETS and not (n == 'GND' and i != 0):
            nets[right[i]] = MCU_NETS[n]
    u = box(d, 9, 28, 'U1 ESP32-S3 WROOM CAM (N16R8)', left=left, right=right, w=8.0,
            pitch=0.7, nets=nets, netlen=0.8)
    for i, n in enumerate(J1):
        if n in MCU_BUSY:
            text(d, (u[left[i]][0] - 0.2, u[left[i]][1]), MCU_BUSY[n], size=8.5, color=DNPC, halign='right')
    for i, n in enumerate(J3):
        if n in MCU_BUSY:
            text(d, (u[right[i]][0] + 0.2, u[right[i]][1]), MCU_BUSY[n], size=8.5, color=DNPC)
    text(d, (13, 28.9), 'J1-1 и J3-1 — со стороны антенны', size=9, color=NOTEC, halign='center')
    ny = 28 - 0.7 * 23 - 0.6
    note(d, (1.0, ny),
         'Номера J1/J3 — по раскладке ESP32-S3-DevKitC-1, которую повторяет плата Freenove.\n'
         'Перед пайкой сверь подпись GPIO на шелкографии: паяем по подписи, номер — подсказка.\n'
         'Камера OV2640 на шлейфе платы: SCCB идёт по общей I2C (GPIO4/5), адрес 0x30.\n'
         'Лог Serial — через второй USB-C (OTG): GPIO43 занят LCD_DC.\n'
         'microSD платы не ставить: GPIO38/39/40 отданы дисплею.')
    return d


def m_display():
    """М5. Дисплей 4.0" ST7796S + тач XPT2046 — провода напрямую к ESP32."""
    d = new('М5')
    pins = ['1 VCC', '2 GND', '3 CS', '4 RESET', '5 DC/RS', '6 SDI(MOSI)', '7 SCK', '8 LED',
            '9 SDO(MISO)', '10 T_CLK', '11 T_CS', '12 T_DIN', '13 T_DO', '14 T_IRQ']
    dn = {'1 VCC': '+5V_BUS', '2 GND': 'GND', '3 CS': 'LCD_CS', '4 RESET': 'LCD_RST', '5 DC/RS': 'LCD_DC',
          '6 SDI(MOSI)': 'SPI_MOSI', '7 SCK': 'SPI_SCK', '8 LED': 'LCD_BL', '9 SDO(MISO)': 'NC',
          '10 T_CLK': 'SPI_SCK', '11 T_CS': 'T_CS', '12 T_DIN': 'SPI_MOSI', '13 T_DO': 'SPI_MISO',
          '14 T_IRQ': 'NC'}
    L = box(d, 6, 27.5, 'A5 дисплей 4.0" 480×320 SPI', left=pins, w=6.0, pitch=0.8, nets=dn, netlen=0.8)
    for pn, t in [('3 CS', 'J3-6 (GPIO42)'), ('4 RESET', 'J1-3 (RST)'), ('5 DC/RS', 'J3-2 (GPIO43)'),
                  ('6 SDI(MOSI)', 'J3-10 (GPIO38)'), ('7 SCK', 'J3-9 (GPIO39)'), ('8 LED', 'J3-5 (GPIO2)'),
                  ('11 T_CS', 'J3-4 (GPIO1)'), ('13 T_DO', 'J3-8 (GPIO40)'), ('9 SDO(MISO)', 'НЕ подключать'),
                  ('14 T_IRQ', 'не подключать')]:
        text(d, (12.3, L[pn][1]), t, size=9, color=NOTEC)
    note(d, (0.5, 27.5 - 0.8 * 15 - 0.8),
         'Шлейф к дисплею — не длиннее 15–20 см, рядом с SCK провод GND.\n'
         'Развязка питания и ключ подсветки уже стоят на модуле дисплея.\n'
         'T_CLK, T_DIN, T_DO — на те же провода, что SCK, SDI, MISO.')
    return d


def m_sensors():
    """М6. Датчики — готовые модули на общей шине I2C."""
    d = new('М6')

    def sensor(x, y, title, pins, nets, sub=None, w=5.0):
        return box(d, x, y, title, left=pins, w=w, nets=nets, netlen=0.7, sub=sub)

    sensor(3, 28.5, 'A6 SCD40 0x62', ['1 VCC', '2 GND', '3 SCL', '4 SDA'],
           {'1 VCC': '+3V3_S', '2 GND': 'GND', '3 SCL': 'I2C_SCL', '4 SDA': 'I2C_SDA'},
           sub='порядок выводов сверить по модулю')
    sensor(3, 22.0, 'A7 GY-SGP41 0x59', ['1 VIN', '2 GND', '3 SCL', '4 SDA'],
           {'1 VIN': '+3V3_S', '2 GND': 'GND', '3 SCL': 'I2C_SCL', '4 SDA': 'I2C_SDA'},
           sub='порядок выводов сверить по модулю')
    sensor(3, 15.5, 'A8 DS3231 ZS-042 0x68', ['1 32K', '2 SQW', '3 SCL', '4 SDA', '5 VCC', '6 GND'],
           {'1 32K': 'NC', '2 SQW': 'NC', '3 SCL': 'I2C_SCL', '4 SDA': 'I2C_SDA', '5 VCC': '+3V3_S', '6 GND': 'GND'},
           sub='с CR2032: выпаять резистор 200 Ом\nцепи подзарядки у батарейки')
    sensor(17, 28.5, 'A9 SPS30 0x69', ['1 VDD', '2 SDA', '3 SCL', '4 SEL', '5 GND'],
           {'1 VDD': '+5V_BUS', '2 SDA': 'I2C_SDA', '3 SCL': 'I2C_SCL', '4 SEL': 'GND', '5 GND': 'GND'},
           sub='по даташиту. SEL на GND = I2C.\nПровода ≤ 10 см')
    sensor(17, 21.0, 'A10 RadSens ULPC 0x66', ['1 GND', '2 VCC', '3 SDA', '4 SCL', '5 INT'],
           {'1 GND': 'GND', '2 VCC': '+3V3_S', '3 SDA': 'I2C_SDA', '4 SCL': 'I2C_SCL', '5 INT': 'NC'},
           sub='порядок сверить. Только 3,0–3,5 В!\nНа СБМ-20 ~400 В')
    note(d, (16.0, 13.8),
         'Подтяжки SDA/SCL уже стоят на модулях — свои не ставим.\n'
         'Проверка до включения: омметром SDA→VCC при всех\n'
         'подключённых модулях: 1,5…4,7 кОм. Меньше 1,1 кОм —\n'
         'снять подтяжки на одном-двух модулях.\n'
         'Шина: GPIO4 (J1-4) SDA, GPIO5 (J1-5) SCL. Камера на ней же.')
    return d


def m_audio():
    """М7. Звук: модули INMP441 и MAX98357A, общие BCLK/WS."""
    d = new('М7')
    box(d, 3.5, 27, 'A11 INMP441', left=['1 L/R', '2 WS', '3 SCK', '4 SD', '5 VDD', '6 GND'],
        w=4.4, nets={'1 L/R': 'GND', '2 WS': 'I2S_WS', '3 SCK': 'I2S_BCLK', '4 SD': 'I2S_SD_MIC',
                     '5 VDD': '+3V3', '6 GND': 'GND'},
        netlen=0.8, sub='L/R на GND = левый канал\nпорядок выводов сверить')
    a = box(d, 19, 27, 'A12 MAX98357A', left=['1 LRC', '2 BCLK', '3 DIN', '4 GAIN', '5 SD', '6 GND', '7 VIN'],
            right=['OUT+', 'OUT−'], w=4.4,
            nets={'1 LRC': 'I2S_WS', '2 BCLK': 'I2S_BCLK', '3 DIN': 'I2S_DOUT', '4 GAIN': 'NC',
                  '5 SD': 'NC', '6 GND': 'GND', '7 VIN': '+5V_BUS'},
            netlen=0.8, sub='GAIN свободен = 9 дБ\nSD: см. примечание')
    o1, o2 = a['OUT+'], a['OUT−']
    wire(d, o1, (26.0, o1[1]))
    wire(d, o2, (26.0, o2[1]))
    sp = elm.Speaker().anchor('in1').at((26.0, o1[1])).label('LS1\n27 мм\n4 Ом 3 Вт', fontsize=10, loc='right')
    d += sp
    wire(d, sp.in2, (26.0, o2[1]))
    note(d, (0.5, 19.0),
         'BCLK и WS — общие провода на оба модуля: GPIO14 (J1-20) и GPIO21 (J3-18).\n'
         'SD микрофона → GPIO41 (J3-7), DIN усилителя ← GPIO47 (J3-17).\n'
         'SD усилителя пока не подключён: на модуле он подтянут, звук есть.\n'
         'Если радио играет, а тишина — провод SD → +3V3. С PCF8574 — на P5.\n'
         'Провода I2S до 15 см. OUT+/OUT− не сажать на GND.')
    return d


def m_strip():
    """М8. Адресная лента WS2812B 5 В."""
    d = new('М8')
    net(d, (2.0, 26.0), 'LED_DATA', 'left', 0.0)
    R(d, (2.0, 26.0), (4.5, 26.0), 'R37 330 Ом')
    wire(d, (4.5, 26.0), (10.0, 26.0))
    j = box(d, 10.4, 26.6, 'A13 лента WS2812B 5 В', left=['1 DIN', '2 +5V', '3 GND'], w=5.4,
            nets={'2 +5V': '+5V_BUS', '3 GND': 'GND'}, netlen=0.8)
    wire(d, (10.0, 26.0), j['1 DIN'])
    box(d, 2.0, 22.5, 'A14 модуль TXS0108E (DNP)', left=['VA', 'A1', 'OE'], right=['VB', 'B1', 'GND'], w=5.5,
        nets={'VA': '+3V3', 'A1': 'LED_DATA', 'OE': '+3V3', 'VB': '+5V_BUS', 'B1': 'DIN ленты', 'GND': 'GND'},
        dnp=True, netlen=0.6)
    note(d, (0.5, 18.2),
         'GPIO48 (J3-16) → R37 (выводной, в разрыв провода) → DIN ленты.\n'
         'Если лента мигает или врёт цвет — ставим A14 (уровень 3,3 → 5 В).\n'
         'Питание ленты отдельной парой проводов от C2 (М1).\n'
         'WS2812 на плате ESP32 (тоже GPIO48) повторяет первый светодиод.')
    return d


def m_controls():
    """М9. PCF8574, энкодер KY-040, тумблеры, светодиод камеры (когда купишь)."""
    d = new('М9')
    p = box(d, 13, 28.5, 'A15 модуль PCF8574 0x20',
            left=['1 GND', '2 VCC', '3 SDA', '4 SCL', '5 INT'],
            right=['P0', 'P1', 'P2', 'P3', 'P4', 'P5', 'P6', 'P7'], w=5.0,
            nets={'1 GND': 'GND', '2 VCC': '+3V3', '3 SDA': 'I2C_SDA', '4 SCL': 'I2C_SCL', '5 INT': 'NC',
                  'P0': 'ENC_A', 'P1': 'ENC_B', 'P2': 'ENC_SW', 'P3': 'SW_CAM', 'P4': 'SW_MIC',
                  'P5': 'AMP_SD', 'P6': 'LED_CAM_N', 'P7': 'резерв'}, netlen=0.7, dnp=True,
            sub='перемычки адреса A0–A2 на GND → 0x20')
    box(d, 1.0, 28.5, 'A16 энкодер KY-040', left=['1 CLK', '2 DT', '3 SW', '4 +', '5 GND'], w=4.4,
        nets={'1 CLK': 'ENC_A', '2 DT': 'ENC_B', '3 SW': 'ENC_SW', '4 +': '+3V3', '5 GND': 'GND'},
        dnp=True, netlen=0.7, sub='подтяжки 10k на модуле')
    for i, (ref, nm) in enumerate([('SW2 тумблер «камера»', 'SW_CAM'), ('SW3 тумблер «микрофон»', 'SW_MIC')]):
        y = 22.0 - i * 3.2
        net(d, (3.0, y), nm, 'left', 0.0)
        d += elm.Switch().endpoints((3.0, y), (6.0, y)).label(ref, fontsize=9.5).color(DNPC)
        gnd(d, (6.0, y))
    box(d, 1.0, 15.0, 'A17 модуль светодиода «камера»', left=['1 S (+)', '2 −'], w=6.0,
        nets={'1 S (+)': '+3V3', '2 −': 'LED_CAM_N'}, dnp=True, netlen=0.7,
        sub='резистор на модуле; горит при P6 = 0')
    note(d, (13.0, 20.0),
         'Пока не ставим: всё управление с экрана.\n'
         'Тумблеры — между выводом PCF8574 и GND,\n'
         'подтяжка внутри PCF8574, дребезг убирает\n'
         'прошивка. Энкодер опрашивается раз в 2 мс.\n'
         'С PCF8574 провод SD усилителя (М7) → P5.')
    return d


# ============================ КОМПОНОВКА =====================================

MODULES = [
    # (функция, номер, название, цвет фона)
    (m_usb, 'М1', 'Вход питания USB-C 5 В', '#fff4e5'),
    (m_ldo, 'М3', 'Линия 3,3 В датчиков', '#fff4e5'),
    (m_battery, 'М2', 'Резерв: модуль ИБП — пока не паять', '#f2f2f2'),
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
    line(c['М3'][0], yy, c['М6'][0] + 30, yy, G3, 2)
    for k, dx in (('М6', 30),):
        line(c[k][0] + dx, yy, c[k][0] + dx, c[k][1] - bh / 2, G3, 2)
    label(c['М3'][0] + 8, yy - 6, '+3V3_S датчиков', G3, 'start')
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
             f'<text x="{M}" y="{M + 62}" font-size="17">Ред. C, 14.12.2026. Только готовые модули: на проводах — C2, R7, R8, R37. '
             f'Цепи с одинаковыми синими именами соединены. Серым — не паять сейчас (DNP).</text>']
    # легенда и структурная схема
    lx = M
    ly = M + 100
    legend = [('#000000', 'запаять сейчас'), ('#888888', 'DNP, пока не паять'),
              ('#1a5fb4', 'имя цепи (соединение по имени)'), ('#7a4b00', 'примечание')]
    for i, (c, t) in enumerate(legend):
        parts.append(f'<line x1="{lx}" y1="{ly + i * 26}" x2="{lx + 30}" y2="{ly + i * 26}" stroke="{c}" stroke-width="3"/>')
        parts.append(f'<text x="{lx + 40}" y="{ly + i * 26 + 5}" font-size="15">{t}</text>')
    info = ['Распиновка ESP32-S3 (как в include/pins.h), Jx-n — контакт гребёнки:',
            'J3-4 GPIO1 T_CS · J3-5 GPIO2 подсветка · J1-13 GPIO3 USB_DET',
            'J1-4/J1-5 GPIO4/5 I2C SDA/SCL · J1-20 GPIO14 I2S BCLK',
            'J3-18 GPIO21 I2S WS · J3-10/9/8 GPIO38/39/40 SPI MOSI/SCK/MISO',
            'J3-7 GPIO41 микрофон · J3-6 GPIO42 LCD_CS · J3-2 GPIO43 LCD_DC',
            'J3-17 GPIO47 усилитель · J3-16 GPIO48 лента · J1-3 RST → RESET дисплея',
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
    parts.append(f'<text x="{sx + 14}" y="{sy + 48}" font-size="13">Ред. C · 14.12.2026 · готовые модули, питание от USB</text>')
    parts.append('</svg>')
    svg = '\n'.join(parts)
    open(os.path.join(OUT, 'AegisDesk_v2_schema_full.svg'), 'w').write(svg)
    return W, H


if __name__ == '__main__':
    print(build())
