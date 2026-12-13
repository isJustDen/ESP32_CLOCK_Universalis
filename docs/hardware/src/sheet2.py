"""Лист 2. ESP32-S3 (плата WROOM CAM), дисплей 4.0" ST7796S и тач XPT2046."""
from lib import *


def build():
    d = new('MCU и дисплей')
    frame(d, 0, 31, 64, 0, 2, 'ESP32-S3, дисплей и тач')
    text(d, (0.6, 30.3), 'ЛИСТ 2. ESP32-S3, ДИСПЛЕЙ, ТАЧ', size=13)

    # ---------- плата ESP32-S3 ----------
    left = ['5V', '3V3', 'GND', 'EN', 'GPIO0 (BOOT)', 'GPIO3', 'GPIO4', 'GPIO5', 'GPIO44']
    right = ['GPIO1', 'GPIO2', 'GPIO38', 'GPIO39', 'GPIO40', 'GPIO42', 'GPIO43',
             'GPIO14', 'GPIO21', 'GPIO41', 'GPIO47', 'GPIO48']
    nets = {'5V': '+5V_BUS', '3V3': '+3V3', 'GND': 'GND', 'GPIO0 (BOOT)': 'NC',
            'GPIO3': 'USB_DET', 'GPIO4': 'I2C_SDA', 'GPIO5': 'I2C_SCL', 'GPIO44': 'NC',
            'GPIO1': 'T_CS', 'GPIO40': 'SPI_MISO', 'GPIO42': 'LCD_CS', 'GPIO43': 'LCD_DC',
            'GPIO41': 'I2S_SD_MIC', 'GPIO47': 'I2S_DOUT', 'GPIO48': 'LED_DATA'}
    u = box(d, 12, 27.5, 'U1 ESP32-S3 WROOM CAM (N16R8)', left=left, right=right, w=7.5,
            pitch=0.9, nets=nets, netlen=0.8,
            sub='камера: GPIO4–13, 15–18 · PSRAM: 35–37 · USB: 19/20\nне подключать к ним ничего, кроме I2C на 4/5')
    note(d, (2.0, u['3V3'][1] - 0.25), '3V3 — выход AMS1117 платы')
    note(d, (2.0, u['GPIO0 (BOOT)'][1] - 0.25), 'кнопка BOOT на плате')
    note(d, (2.0, u['GPIO44'][1] - 0.25), 'занят CH343 (RX UART0)')

    # EN -> RESET дисплея через 1 кОм
    e = u['EN']
    wire(d, e, (9.6, e[1]))
    R(d, (9.6, e[1]), (7.1, e[1]), 'R15 1k')
    net(d, (7.1, e[1]), 'LCD_RST', 'left', 0.4)

    # последовательные резисторы на быстрых линиях
    def series(pin, ref, val, netname):
        a = u[pin]
        R(d, a, (a[0] + 2.5, a[1]), f'{ref} {val}')
        net(d, (a[0] + 2.5, a[1]), netname, 'right', 0.4)

    series('GPIO2', 'R16', '100', 'LCD_BL')
    series('GPIO38', 'R10', '33', 'SPI_MOSI')
    series('GPIO39', 'R11', '33', 'SPI_SCK')
    series('GPIO14', 'R22', '33', 'I2S_BCLK')
    series('GPIO21', 'R23', '33', 'I2S_WS')

    # ---------- дисплей ----------
    pins = ['1 VCC', '2 GND', '3 CS', '4 RESET', '5 DC/RS', '6 SDI(MOSI)', '7 SCK', '8 LED',
            '9 SDO(MISO)', '10 T_CLK', '11 T_CS', '12 T_DIN', '13 T_DO', '14 T_IRQ']
    dn = {'2 GND': 'GND', '3 CS': 'LCD_CS', '4 RESET': 'LCD_RST', '5 DC/RS': 'LCD_DC',
          '6 SDI(MOSI)': 'SPI_MOSI', '7 SCK': 'SPI_SCK', '8 LED': 'LCD_BL', '9 SDO(MISO)': 'NC',
          '10 T_CLK': 'SPI_SCK', '11 T_CS': 'T_CS', '12 T_DIN': 'SPI_MOSI', '13 T_DO': 'SPI_MISO',
          '14 T_IRQ': 'NC'}
    L = box(d, 42, 27.5, 'J2 дисплей 4.0" 480×320 SPI (ST7796S + XPT2046)', left=pins, w=6.5,
            pitch=0.9, nets=dn, netlen=0.8,
            sub='разъём 14 выв. по lcdwiki MSP4021; гнёзда SD на модуле не подключать')
    v = L['1 VCC']
    net(d, v, '+5V_BUS', 'left', 0.8)
    # развязка прямо на разъёме дисплея
    rail(d, (41, 8.4), '+5V_BUS')
    wire(d, (41, 8.4), (44, 8.4))
    C(d, (41, 8.4), (41, 5.9), 'C15\n10 мкФ', loc='bottom')
    C(d, (44, 8.4), (44, 5.9), 'C16\n100 нФ')
    gnd(d, (41, 5.9)); gnd(d, (44, 5.9))
    note(d, (39.5, 5.0), 'на разъёме J2')
    note(d, (49.3, L['4 RESET'][1] + 0.25), 'сброс вместе с ESP32 (EN)')
    note(d, (49.3, L['8 LED'][1] + 0.25), 'активный 1; на модуле свой ключ')
    note(d, (49.3, L['9 SDO(MISO)'][1] + 0.25), 'НЕ подключать: SDO ST7796\nне отпускает шину')
    note(d, (49.3, L['14 T_IRQ'][1] + 0.25), 'касание читаем опросом по SPI')

    # ---------- подтяжки CS и подсветки ----------
    text(d, (24.0, 9.6), 'Подтяжки: при сбросе GPIO висят, CS должны быть неактивны, подсветка выключена', size=10)
    for i, (ref, val, nm, up) in enumerate([('R18', '10k', 'LCD_CS', True), ('R19', '10k', 'T_CS', True),
                                            ('R17', '100k', 'LCD_BL', False)]):
        x = 26 + i * 5
        if up:
            rail(d, (x, 8.4), '+3V3')
            R(d, (x, 8.4), (x, 5.9), f'{ref}\n{val}', loc='bottom')
            net(d, (x, 5.9), nm, 'down', 0.5)
        else:
            net(d, (x, 8.4), nm, 'up', 0.0)
            R(d, (x, 8.4), (x, 5.9), f'{ref}\n{val}', loc='bottom')
            gnd(d, (x, 5.9))
    note(d, (24.0, 3.6), 'R16 100 Ом + R17 100 кОм: подсветка гаснет, пока GPIO2 не настроен; ШИМ 20–25 кГц, чтобы не пищало.\n'
                         'Проверка: ток в вывод LED при 3,3 В — единицы мА (ключ на модуле). Если > 10 мА — нужен внешний ключ, скажи.')

    note(d, (1.0, 9.4),
         'ВАЖНО ПО ПИНАМ:\n'
         '• GPIO43 = TX UART0 (CH343). Отдан под LCD_DC, поэтому лог Serial\n'
         '  смотрим через второй USB-C (USB-OTG): в platformio.ini\n'
         '  -D ARDUINO_USB_CDC_ON_BOOT=1. Прошивка через CH343 работает.\n'
         '• GPIO38/39/40 — линии microSD платы: карту в слот платы не ставить.\n'
         '• GPIO2 — светодиод на плате, светится вместе с подсветкой.\n'
         '• GPIO48 — WS2812 на плате, повторяет первый светодиод ленты.\n'
         '• GPIO3 — strapping JTAG, при заводских efuse безопасен.\n'
         '• Свободных пинов нет. GPIO45/46: проверить по шелкографии,\n'
         '  46 можно отдать под INT расширителя (лист 3, JP2).\n'
         '• 33 Ом в SCK/MOSI/BCLK/WS — гасят звон на проводах, ставить у ESP32.')
    return d
