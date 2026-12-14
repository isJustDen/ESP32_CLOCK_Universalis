"""Собирает страницу со схемой, таблицей соединений и BOM (HTML) из SVG листов."""
import html, os, re, sys
import importlib

# Пути считаются от папки скрипта: src/ -> ../sheets, ../*.html
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
SHEETS_DIR = os.path.join(HERE, '..', 'sheets')
OUT_HTML = os.path.join(HERE, '..', 'AegisDesk_v2_schema_rev_A.html')

SHEETS = [('sheet1', 'Лист 1. Питание'), ('sheet2', 'Лист 2. ESP32-S3, дисплей, тач'),
          ('sheet3', 'Лист 3. Шина I2C, датчики, энкодер'), ('sheet4', 'Лист 4. Звук и адресная лента')]

FIXES = [
    ('Энкодер и тумблеры', 'В решениях они идут через I2C-расширитель, но в распиновке ТЗ его нет.',
     'Добавлен PCF8574 (0x20), P0–P7 расписаны. Свободного пина под INT нет, поэтому энкодер опрашивается каждые 2 мс. Если на гребёнке есть GPIO46, INT ставится на него перемычкой JP2.'),
    ('GPIO43 под LCD_DC', 'Это TX UART0, через него CH343 выводит лог.',
     'Лог Serial смотрим через второй USB-C (USB-OTG), флаг ARDUINO_USB_CDC_ON_BOOT=1. Прошивка через CH343 работает: ей нужен RX на GPIO44, а он не занят.'),
    ('USB_DET', 'В ТЗ делитель для первой сборки «можно не ставить».',
     'Лучше поставить сразу (R7 10k / R8 15k + 100 нФ): без делителя GPIO3 висит в воздухе.'),
    ('Вход USB-C', 'В ТЗ не описан.',
     'Добавлены 5,1 кОм с CC1 и CC2 на GND: без них зарядник C–C не даст 5 В. Плюс TVS SMBJ5.0A и 10 мкФ на входе.'),
    ('Земля при аккумуляторе', 'В ТЗ не сказано, куда идёт земля.',
     'Общая GND схемы = P− платы BMS. B− подключается только к BMS, иначе защита от переразряда не работает.'),
    ('Подсветка', 'В ТЗ GPIO2 идёт на LED напрямую.',
     'По lcdwiki вывод LED активен в «1», ключ стоит на модуле. Добавлены 100 Ом последовательно и 100 кОм на землю: до старта прошивки подсветка выключена. Перед пайкой измерь ток в вывод LED при 3,3 В: если больше 10 мА, нужен внешний ключ.'),
    ('Состояние при сбросе', 'В ТЗ нет подтяжек на CS.',
     'LCD_CS и T_CS подтянуты 10 кОм к 3,3 В, чтобы при старте оба устройства молчали на шине.'),
    ('Мелочи из даташитов', 'В ТЗ их нет.',
     '100 кОм на SD у INMP441 (требование даташита). 33 Ом на SCK, MOSI, BCLK и WS гасят звон на проводах. RESET дисплея подключён к EN через 1 кОм, чтобы помеха с шлейфа не сбрасывала ESP32.'),
    ('MAX98357A SD', 'В ТЗ вывод не подключён.',
     'Вывод SD подключён к P5 расширителя: в тишине усилитель выключается, без шипения и щелчков. «1» с PCF8574 включает только левый канал, поэтому прошивка шлёт моно в оба канала.'),
    ('Супервизор буста', 'В ТЗ его номинал отложен «до этапа схемы».',
     'BD4830G: открытый сток, порог 3,0 В. Стоит на EN буста параллельно Q3.'),
]

NETS = [
    ('+5V_BUS', 'J1 VBUS → JP1 (позже Q1)', 'U1 5V; J2-1 VCC; U10-1 SPS30; U16 VIN; U7 VIN; U14, J3 (позже)', 'C2 у ввода. К усилителю и ленте отдельными парами проводов от C2, сечение от 0,5 мм²'),
    ('+3V3', 'U1 3V3 (AMS1117 платы)', 'R18, R19, R20, R21, R24, R25–R35; U13 VCC; FB1', 'Логика и подтяжки'),
    ('+3V3_S', 'U7 VOUT', 'U8 SCD40 VDD; U9 SGP41 VCC; U11 DS3231 VCC; R9', 'Отдельная линия датчиков'),
    ('+3V3_RAD', 'R9 10 Ом от +3V3_S', 'U12 RadSens VCC; C11, C12', 'Только RadSens, 3,0–3,5 В'),
    ('+3V3_MIC', 'FB1 от +3V3', 'U15 INMP441 VDD; C13, C14', ''),
    ('GND', 'J1 GND; U5 P− (позже)', 'Все модули', 'Звездой от C2; B− только на BMS'),
    ('VBAT (позже)', 'U5 P+', 'U4 BAT+; U3 VIN; R6; U2 VDD; U6 CELL', 'Резерв, DNP'),
    ('USB_DET', 'Делитель R7/R8 от VBUS', 'GPIO3', '3,0 В при наличии USB'),
    ('I2C_SDA', 'GPIO4', 'U8, U9, U10-2, U11, U12, U13, U6 SDA; R20', 'Общая с SIOD камеры, 100 кГц'),
    ('I2C_SCL', 'GPIO5', 'U8, U9, U10-3, U11, U12, U13, U6 SCL; R21', 'Общая с SIOC камеры'),
    ('SPI_MOSI', 'GPIO38 → R10 33 Ом', 'J2-6 SDI; J2-12 T_DIN', 'Линия microSD платы: карту не ставить'),
    ('SPI_SCK', 'GPIO39 → R11 33 Ом', 'J2-7 SCK; J2-10 T_CLK', ''),
    ('SPI_MISO', 'J2-13 T_DO', 'GPIO40', 'J2-9 SDO не подключать'),
    ('LCD_CS', 'GPIO42', 'J2-3 CS; R18 к +3V3', ''),
    ('LCD_DC', 'GPIO43', 'J2-5 DC/RS', 'TX UART0, лог только по USB-OTG'),
    ('LCD_RST', 'EN → R15 1 кОм', 'J2-4 RESET', ''),
    ('T_CS', 'GPIO1', 'J2-11 T_CS; R19 к +3V3', ''),
    ('LCD_BL', 'GPIO2 → R16 100 Ом', 'J2-8 LED; R17 100 кОм к GND', 'ШИМ 20–25 кГц'),
    ('I2S_BCLK', 'GPIO14 → R22 33 Ом', 'U15 SCK; U16 BCLK', ''),
    ('I2S_WS', 'GPIO21 → R23 33 Ом', 'U15 WS; U16 LRC', ''),
    ('I2S_SD_MIC', 'U15 SD', 'GPIO41; R36 100 кОм к GND', ''),
    ('I2S_DOUT', 'GPIO47', 'U16 DIN', ''),
    ('AMP_SD', 'U13 P5', 'U16 SD', '0 = усилитель выключен'),
    ('ENC_A / ENC_B / ENC_SW', 'SW1 через RC (R25–R30, C20–C22)', 'U13 P0 / P1 / P2', ''),
    ('SW_CAM / SW_MIC', 'SW2 / SW3 через RC (R31–R34, C23, C24)', 'U13 P3 / P4', 'Отключение только программное'),
    ('LED_CAM_N', 'U13 P6', 'Катод D3 (анод через R35 1k к +3V3)', 'Горит при P6 = 0'),
    ('LED_DATA (позже)', 'GPIO48', 'U14 A → R37 330 Ом → J3 DIN', 'Резерв под ленту'),
    ('USB_ON (позже)', 'R3/R4 от VBUS', 'Затворы Q2, Q3', 'Резерв'),
    ('BOOST_EN (позже)', 'R6 к VBAT; U2 VOUT; Q3 сток', 'U3 EN', 'Резерв'),
    ('Не подключать', '—', 'GPIO44, GPIO0 (кнопка BOOT), J2-9 SDO, J2-14 T_IRQ, RadSens INT, DS3231 SQW/32K, GAIN MAX98357A', ''),
]

# Поз., номинал, корпус/тип, кол-во, примечание; сначала первая сборка, затем DNP
BOM_NOW = [
    ('U1', 'Плата ESP32-S3 WROOM CAM N16R8', 'модуль', 1, 'есть'),
    ('J2', 'Дисплей 4.0" 480×320 SPI, ST7796S + XPT2046', 'модуль', 1, 'есть'),
    ('U8', 'SCD40', 'модуль', 1, 'есть'),
    ('U9', 'GY-SGP41', 'модуль', 1, 'есть'),
    ('U10', 'Sensirion SPS30 + кабель 5 выв.', 'модуль', 1, 'есть'),
    ('U11', 'DS3231 (ZS-042) + CR2032', 'модуль', 1, 'есть; выпаять цепь подзарядки'),
    ('U12', 'RadSens board ULPC + СБМ-20', 'модуль', 1, 'есть'),
    ('U15', 'INMP441', 'модуль', 1, 'есть'),
    ('U16', 'MAX98357A', 'модуль', 1, 'есть'),
    ('LS1', 'Динамик 27 мм 4 Ом 3 Вт', '', 1, 'есть'),
    ('U13', 'PCF8574 (или TCA9554), I2C', 'модуль', 1, 'позже (М9), купить'),
    ('SW1', 'Энкодер EC11 с кнопкой', '', 1, 'позже (М9)'),
    ('SW2, SW3', 'Тумблер SPST', '', 2, 'позже (М9)'),
    ('JP3', 'Штыри 3 выв. + джампер', '', 1, 'SD усилителя: сейчас на +3V3, с PCF8574 на AMP_SD'),
    ('U7', 'AP2112K-3.3 (или AMS1117-3.3)', 'SOT-23-5 / SOT-223', 1, 'купить'),
    ('J1', 'Разъём USB-C, питание (плата-переходник)', '', 1, 'проверить, есть ли на ней 5,1k на CC'),
    ('D2', 'SMBJ5.0A', 'SMB', 1, 'TVS на VBUS'),
    ('D3', 'Светодиод 3 мм красный', '', 1, '«камера вкл.»'),
    ('FB1', 'Феррит 600 Ом @ 100 МГц', '0805', 1, ''),
    ('JP1', 'Перемычка 0 Ом / провод', '', 1, 'вместо Q1'),
    ('R1, R2', '5,1 кОм', '0805', 2, 'если нет на переходнике J1'),
    ('R7, R18, R19, R24–R34', '10 кОм', '0805', 14, ''),
    ('R8', '15 кОм', '0805', 1, ''),
    ('R9', '10 Ом', '0805', 1, ''),
    ('R10, R11, R22, R23', '33 Ом', '0805', 4, ''),
    ('R15, R35', '1 кОм', '0805', 2, ''),
    ('R16', '100 Ом', '0805', 1, ''),
    ('R17, R36', '100 кОм', '0805', 2, ''),
    ('R20, R21', '4,7 кОм', '0805', 2, 'по замеру подтяжек модулей'),
    ('C2', '1000–2200 мкФ 10 В low ESR', 'радиальный', 1, ''),
    ('C26', '100 мкФ 10 В', 'радиальный', 1, 'у MAX98357A'),
    ('C1, C9, C10, C11, C13, C15, C17', '10 мкФ 10 В X5R', '0805', 7, ''),
    ('C3, C8, C12, C14, C16, C18, C19, C23, C24, C25, C27', '100 нФ X7R', '0805', 11, ''),
    ('C20, C21, C22', '10 нФ X7R', '0805', 3, ''),
]
BOM_DNP = [
    ('Q1', 'AO3401A (P-MOSFET 30 В 4 А, ~50 мОм)', 'SOT-23', 1, 'при монтаже снять JP1'),
    ('Q2, Q3', '2N7002', 'SOT-23', 2, ''),
    ('D1', 'SS54', 'SMC', 1, ''),
    ('U2', 'BD4830G (детектор 3,0 В, открытый сток)', 'SSOP5', 1, ''),
    ('U3', 'TPS61023, модуль буста', 'модуль', 1, 'есть; выход поднять до 5,2 В'),
    ('U4', 'V915, зарядка 1S', 'модуль', 1, 'есть; измерить ток заряда'),
    ('U5', 'BMS 1S DW01 + 8205', 'модуль', 1, 'купить'),
    ('U6', 'MAX17048', 'модуль', 1, 'купить к этапу резерва'),
    ('BT1', '2 × 18650 + держатель', '', 1, 'есть'),
    ('R3', '10 кОм', '0805', 1, ''),
    ('R4, R5, R6', '100 кОм', '0805', 3, ''),
    ('U14', '74AHCT1G125', 'SOT-23-5', 1, 'к ленте'),
    ('R37', '330 Ом', '0805', 1, ''),
    ('C28', '100 нФ', '0805', 1, ''),
    ('C29', '1000 мкФ 10 В', 'радиальный', 1, 'у начала ленты'),
    ('J3', 'Лента WS2812B / SK6812 5 В + разъём JST', '', 1, 'последний этап'),
]

CHECKS = [
    'Без питания: омметром SDA–VCC и SCL–VCC на каждом модуле; сумма подтяжек в параллели 1,5–4,7 кОм.',
    'Без питания: +5V_BUS, +3V3, +3V3_S на GND: нет КЗ (C2 зарядится: стрелка поползёт, это нормально).',
    'ЛБП 5 В, ограничение тока 300 мА, без платы ESP32: на U7 3,3 В, на +3V3_RAD 3,3 В.',
    'Плата ESP32 без модулей, затем модули по одному. Ток ЛБП записывать после каждого.',
    'Скан I2C: 0x20, 0x59, 0x62, 0x66, 0x68 (+0x57), 0x69 и адрес камеры.',
    'Ток в вывод LED дисплея при 3,3 В: единицы мА. Если больше 10 мА, скажи.',
]


def esc(s):
    return html.escape(str(s))


def svg_of(n):
    s = open(os.path.join(SHEETS_DIR, f'{n}.svg')).read()
    s = re.sub(r'^<\?xml[^>]*>\s*', '', s)
    s = re.sub(r'(<svg[^>]*?) height="[^"]*" width="[^"]*"', r'\1', s, count=1)
    return s


def table(head, rows, cls='stack'):
    th = ''.join(f'<th>{esc(h)}</th>' for h in head)
    tr = ''.join('<tr>' + ''.join(f'<td>{esc(c)}</td>' for c in r) + '</tr>' for r in rows)
    return f'<div class="scroll"><table class="{cls}"><thead><tr>{th}</tr></thead><tbody>{tr}</tbody></table></div>'


def build():
    for n, _ in SHEETS:
        importlib.import_module(n).build().save(os.path.join(SHEETS_DIR, f'{n}.svg'))
    sheets = ''.join(
        f'<section class="sheet" id="s{i+1}"><h3>{esc(t)}</h3><div class="plate">{svg_of(n)}</div></section>'
        for i, (n, t) in enumerate(SHEETS))
    fixes = ''.join(f'<li><b>{esc(a)}.</b> {esc(b)} <span class="fix">{esc(c)}</span></li>' for a, b, c in FIXES)
    checks = ''.join(f'<li>{esc(c)}</li>' for c in CHECKS)
    nets = table(['Цепь', 'Откуда', 'Куда', 'Примечание'], NETS)
    bom1 = table(['Поз.', 'Номинал / тип', 'Корпус', 'Кол.', 'Примечание'], BOM_NOW)
    bom2 = table(['Поз.', 'Номинал / тип', 'Корпус', 'Кол.', 'Примечание'], BOM_DNP)
    page = f'''<!DOCTYPE html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>AegisDesk v2: принципиальная схема</title>
<meta name="claude:search" content="Принципиальная электрическая схема настольной станции на ESP32-S3 для пайки макета: четыре листа (питание, микроконтроллер и дисплей, шина I2C с датчиками, звук и лента), таблица соединений по цепям и перечень элементов с номиналами. Белые листы чертежа со штампом, таблицы под ними, версия для печати A3.">
<link rel="preconnect" href="https://fonts.googleapis.com"><link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Literata:opsz,wght@7..72,400;7..72,600&display=swap" rel="stylesheet">
<style>
:root{{color-scheme:light dark;--bg:light-dark(#ffffff,#0f1217);--ink:light-dark(#10131a,#e6e8ee);--mute:light-dark(#5b6170,#9aa1b0);--red:light-dark(#c1121f,#ff5a63);--blue:light-dark(#0b4f8a,#6fb0ee);--line:light-dark(#dfe2e8,#2a303b);--band:light-dark(#0b4f8a,#0b2a47)}}
:root[data-theme=light]{{color-scheme:light}}:root[data-theme=dark]{{color-scheme:dark}}
*{{box-sizing:border-box;min-width:0}}
body{{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 Literata,Georgia,serif;overflow-x:clip}}
pre,.scroll{{overflow-x:auto}}html{{scroll-padding-top:72px}}
header{{background:var(--band);color:#fff;padding:40px 16px 28px}}
header div,main{{max-width:1240px;margin:0 auto}}
h1{{font-size:clamp(30px,4.4vw,48px);line-height:1.05;font-weight:600;margin:0 0 14px}}
header p{{max-width:70ch;margin:0;font-size:17px;opacity:.92}}
nav{{display:flex;flex-wrap:wrap;gap:6px 18px;margin-top:20px}}nav a{{color:#fff}}
main{{padding:0 16px 60px}}
h2{{font-size:28px;line-height:1.1;font-weight:600;margin:48px 0 12px}}
h3{{font-size:19px;margin:28px 0 8px;font-weight:600}}
.plate{{background:#fff;border:1px solid var(--line);border-radius:6px;padding:8px}}
.plate svg{{width:100%;height:auto;display:block}}
.lead{{max-width:75ch}}
ul.fixes{{padding-left:1.1em;max-width:80ch}}ul.fixes li{{margin:0 0 10px}}.fix{{color:var(--blue)}}
ol.checks{{max-width:80ch}}
.key{{display:flex;flex-wrap:wrap;gap:8px 22px;font-size:14px;color:var(--mute);margin:8px 0 0}}
.key b{{display:inline-block;width:22px;height:3px;vertical-align:middle;margin-right:6px}}
table{{border-collapse:collapse;width:100%;font-size:14.5px;margin:6px 0 10px}}
th{{text-align:left;border-bottom:2px solid var(--ink);padding:6px 8px;font-weight:600}}
td{{border-bottom:1px solid var(--line);padding:6px 8px;vertical-align:top}}
td:first-child{{font-weight:600;white-space:nowrap}}
.note{{color:var(--mute);font-size:14px}}
@media(max-width:600px){{table{{font-size:13px}}.stack thead{{display:none}}.stack tr{{display:grid;padding-block:10px}}.stack td{{display:flow-root;border:0;padding:3px 0;padding-inline-start:8em;text-align:start;white-space:normal}}.stack td::before{{content:attr(data-l);float:inline-start;width:7.5em;margin-inline-start:-8em;white-space:normal;color:var(--mute)}}.stack td:empty{{display:none}}}}
@media print{{@page{{size:A3 landscape;margin:10mm}}.intro{{display:none}}#s1{{break-before:auto}}header{{background:none;color:#000;padding:0}}nav{{display:none}}
.sheet{{break-before:page}}.sheet h3{{display:none}}.plate{{border:0;padding:0}}main{{max-width:none;padding:0}}.plate svg{{width:100%;height:auto;max-height:270mm}}
h2{{break-before:page}}#fixes h2{{break-before:auto}}body{{font-size:12px}}table{{font-size:11px}}}}
</style>
<script>new MutationObserver(()=>{{for(const c of document.querySelectorAll('.stack td:not([data-l])')){{let i=0,p=c;while(p=p.previousElementSibling)i+=p.colSpan;c.dataset.l=c.closest('table').rows[0].cells[i]?.textContent||''}}}}).observe(document,{{childList:true,subtree:true}})</script>
</head><body>
<header class="intro"><div>
<h1>AegisDesk v2: принципиальная схема для пайки макета</h1>
<p>Первая сборка питается от USB-C 5 В через перемычку JP1. Резерв (Q1, буст, зарядка, BMS, 18650, MAX17048) и лента нарисованы серым: места под них есть, но в первой сборке их не запаиваем. Распиновка как в ТЗ, кроме десяти дополнений, они перечислены ниже. Ред. A, 13.12.2026.</p>
<nav class="scroll"><a href="#s1">Питание</a><a href="#s2">ESP32 и дисплей</a><a href="#s3">I2C</a><a href="#s4">Звук и лента</a><a href="#fixes">Дополнения к ТЗ</a><a href="#nets">Соединения</a><a href="#bom">Перечень элементов</a><a href="#checks">Перед включением</a></nav>
</div></header>
<main>
<h2 class="intro">Схема</h2>
<p class="lead intro">Цепи с одинаковыми синими именами соединены между собой, как метки цепей в KiCad. Земля везде общая. Номера выводов дисплея соответствуют модулю lcdwiki MSP4021. Перед пайкой сверь их с шелкографией своего модуля.</p>
<div class="key intro"><span><b style="background:#000"></b>запаять сейчас</span><span><b style="background:#888"></b>DNP, место под резерв</span><span><b style="background:#1a5fb4"></b>имя цепи</span><span><b style="background:#7a4b00"></b>примечание</span></div>
{sheets}
<section id="fixes"><h2>Что добавлено к ТЗ и почему</h2>
<p class="lead">Противоречий в распиновке нет: 13 сигналов на 13 свободных пинах плюс I2C на линиях камеры, GPIO44 не используется. Ниже то, чего в ТЗ не хватало для пайки.</p>
<ul class="fixes">{fixes}</ul></section>
<section id="nets"><h2>Таблица соединений по цепям</h2>{nets}
<p class="note">Позиционные обозначения совпадают с листами. «Позже» — цепи резерва, в первой сборке не паяются.</p></section>
<section id="bom"><h2>Перечень элементов</h2>
<h3>Первая сборка</h3>{bom1}
<h3>Резерв и лента (DNP)</h3>{bom2}
<p class="note">Цены и наличие не проверял. Корпус 0805 предложен для ручной пайки, подойдёт и 1206 или выводные.</p></section>
<section id="checks"><h2>Перед первым включением</h2><ol class="checks">{checks}</ol></section>
</main></body></html>'''
    open(OUT_HTML, 'w').write(page)


if __name__ == '__main__':
    build()
