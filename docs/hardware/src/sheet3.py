"""Лист 3. Шина I2C: датчики, RTC, RadSens, расширитель PCF8574 с энкодером и тумблерами."""
from lib import *


def build():
    d = new('I2C')
    frame(d, 0, 31, 64, 0, 3, 'Шина I2C, датчики, энкодер')
    text(d, (0.6, 30.3), 'ЛИСТ 3. ШИНА I2C (GPIO4/5, общая с SCCB камеры), 100 кГц', size=13)

    # ---------- подтяжки шины ----------
    text(d, (1.0, 28.6), 'Подтяжки шины (одна пара на всю шину)', size=10.5)
    for i, (ref, nm) in enumerate([('R20', 'I2C_SDA'), ('R21', 'I2C_SCL')]):
        x = 3 + i * 4
        rail(d, (x, 27.4), '+3V3')
        R(d, (x, 27.4), (x, 24.9), f'{ref}\n4,7k', loc='bottom')
        net(d, (x, 24.9), nm, 'down', 0.5)
    note(d, (1.0, 22.6),
         'Только к +3V3, НЕ к 5 В (иначе 5 В на ножках ESP32).\n'
         'Перед пайкой измерить омметром SDA–VCC каждого модуля.\n'
         'Итог в параллели: 1,5…4,7 кОм. Меньше 1,1 кОм —\n'
         'снять подтяжки на модулях. R20/R21 не ставить, если\n'
         'модули уже дают ≤ 4,7 кОм в сумме.\n'
         'Ёмкость шины ~200 пФ → при 100 кГц нужно R ≤ 5,9 кОм.')

    # ---------- датчики ----------
    def sensor(x, y, title, pins, nets, sub=None, dnp=False, w=4.6):
        return box(d, x, y, title, left=pins, w=w, nets=nets, netlen=0.7, sub=sub, dnp=dnp)

    sensor(17, 28.5, 'U8 SCD40 (CO2/T/RH) 0x62', ['VDD', 'GND', 'SDA', 'SCL'],
           {'VDD': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'},
           sub='у модуля: 10 мкФ + 100 нФ (C17, C18)\nимпульсы до 205 мА')
    sensor(17, 22.0, 'U9 GY-SGP41 (VOC/NOx) 0x59', ['VCC', 'GND', 'SDA', 'SCL'],
           {'VCC': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'},
           sub='100 нФ у модуля (C19)')
    sensor(41, 28.5, 'U11 DS3231 ZS-042 0x68 (+EEPROM 0x57)',
           ['VCC', 'GND', 'SDA', 'SCL', 'SQW', '32K'],
           {'VCC': '+3V3_S', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL', 'SQW': 'NC', '32K': 'NC'},
           sub='с CR2032: выпаять резистор 200 Ом\nцепи подзарядки у батарейки')
    sensor(31, 28.5, 'U10 SPS30 (PM) 0x69', ['1 VDD', '2 SDA', '3 SCL', '4 SEL', '5 GND'],
           {'1 VDD': '+5V_BUS', '2 SDA': 'I2C_SDA', '3 SCL': 'I2C_SCL', '4 SEL': 'GND', '5 GND': 'GND'},
           sub='SEL на GND = режим I2C. Провода ≤ 10 см.\nКорпус-экран SPS30 на землю не сажать.')
    sensor(31, 21.0, 'U12 RadSens ULPC 0x66', ['VCC', 'GND', 'SDA', 'SCL', 'INT'],
           {'VCC': '+3V3_RAD', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL', 'INT': 'NC'},
           sub='питание только 3,0–3,5 В!\nна трубке СБМ-20 ~400 В — не трогать')
    sensor(41, 21.0, 'U6 MAX17048 0x36 (DNP, этап резерва)', ['VDD/CELL', 'GND', 'SDA', 'SCL'],
           {'VDD/CELL': 'VBAT', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL'}, dnp=True,
           sub='CELL — к P+ BMS (лист 1)')

    # ---------- PCF8574 ----------
    p = box(d, 52, 28.5, 'U13 PCF8574 модуль 0x20',
            left=['VCC', 'GND', 'SDA', 'SCL', 'A0', 'A1', 'A2', 'INT'],
            right=['P0', 'P1', 'P2', 'P3', 'P4', 'P5', 'P6', 'P7'], w=5.0,
            nets={'VCC': '+3V3', 'GND': 'GND', 'SDA': 'I2C_SDA', 'SCL': 'I2C_SCL',
                  'A0': 'GND', 'A1': 'GND', 'A2': 'GND',
                  'P0': 'ENC_A', 'P1': 'ENC_B', 'P2': 'ENC_SW', 'P3': 'SW_CAM', 'P4': 'SW_MIC',
                  'P5': 'AMP_SD', 'P6': 'LED_CAM_N', 'P7': 'резерв'}, netlen=0.7,
            sub=None)
    note(d, (53.0, 22.4), 'A0–A2 на GND → адрес 0x20.\nTCA9554 — тоже годится.')
    i = p['INT']
    wire(d, i, (49.4, i[1]))
    dot(d, (49.4, i[1]))
    R(d, (49.4, i[1]), (49.4, i[1] - 2.5), 'R24\n10k')
    d += elm.Vss().at((49.4, i[1] - 2.5)).label('+3V3', fontsize=10, color=NETC, loc='bottom')
    wire(d, (49.4, i[1]), (50.7, i[1]))
    dot(d, (50.7, i[1]))
    comp(d, elm.Resistor, (50.7, i[1]), (50.7, i[1] - 2.5), 'JP2\n(DNP)', dnp=True, loc='bottom')
    net(d, (50.7, i[1] - 2.5), 'GPIO46?', 'down', 0.3)

    # ---------- энкодер и тумблеры: RC-фильтры ----------
    text(d, (1.0, 13.0), 'Энкодер EC11 и тумблеры → PCF8574 (RC-антидребезг по схеме Bourns: 10k подтяжка, 10k последовательно, 10 нФ)',
         size=10.5)

    def chan(x, sw_label, netname, rp, rs, cc, cval='10 нФ'):
        nonlocal d
        top = 11.6
        rail(d, (x + 1.2, top), '+3V3')
        R(d, (x + 1.2, top), (x + 1.2, top - 2.2), f'{rp}\n10k', loc='bottom')
        n = (x + 1.2, top - 2.2)
        dot(d, n)
        # контакт на землю
        d += elm.Switch().endpoints(n, (x + 1.2, top - 4.6)).label(sw_label, fontsize=9.5, loc='bottom')
        gnd(d, (x + 1.2, top - 4.6))
        R(d, n, (x + 3.7, n[1]), f'{rs} 10k')
        dot(d, (x + 3.7, n[1]))
        C(d, (x + 3.7, n[1]), (x + 3.7, n[1] - 2.2), f'{cc}\n{cval}', loc='bottom')
        gnd(d, (x + 3.7, n[1] - 2.2))
        net(d, (x + 3.7, n[1]), netname, 'right', 0.6)

    chan(1.0, 'SW1 A', 'ENC_A', 'R25', 'R26', 'C20')
    chan(9.5, 'SW1 B', 'ENC_B', 'R27', 'R28', 'C21')
    chan(18.0, 'SW1 кнопка', 'ENC_SW', 'R29', 'R30', 'C22')
    chan(26.5, 'SW2 тумблер\nкамера', 'SW_CAM', 'R31', 'R32', 'C23', '100 нФ')
    chan(35.0, 'SW3 тумблер\nмикрофон', 'SW_MIC', 'R33', 'R34', 'C24', '100 нФ')
    text(d, (1.0, 4.0), 'Общий вывод C энкодера и второй вывод кнопки — на GND. Замкнут = 0.', size=9.5, color=NOTEC)

    # светодиод «камера включена»
    text(d, (45.0, 13.0), 'Светодиод «камера вкл.»', size=10.5)
    rail(d, (46.5, 11.6), '+3V3')
    R(d, (46.5, 11.6), (46.5, 9.1), 'R35\n1k', loc='bottom')
    d += elm.LED().endpoints((46.5, 9.1), (46.5, 6.6)).label('D3', fontsize=10, loc='bottom')
    net(d, (46.5, 6.6), 'LED_CAM_N', 'down', 0.4)
    note(d, (48.5, 11.2), 'PCF8574 даёт «1» слабо (~100 мкА),\n'
                          'а «0» тянет до 25 мА → светодиод\nвключается нулём (P6 = 0).\n\n'
                          'Опрос энкодера: читать PCF8574\nкаждые 2 мс (~10 % шины при 100 кГц).\n'
                          'Если появится GPIO46 — INT через JP2,\nтогда читаем только по прерыванию.')
    note(d, (1.0, 2.6), 'Конфликтов адресов нет: 0x20, 0x30/0x3C (камера), 0x36, 0x57, 0x59, 0x62, 0x66, 0x68, 0x69.')
    return d
