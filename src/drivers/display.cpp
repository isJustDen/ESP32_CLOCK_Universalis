// display.cpp — описание модуля в display.h

#include "display.h"

#include <Arduino.h>
#include <Preferences.h>

#include "pins.h"

namespace display {

// --- Настройки, которые, возможно, придётся поменять на макете ----------------
// Контроллер не подтверждён (ST7796S «вероятно»). Если картинка странная:
//   цвета инвертированы (белое чёрное)  -> поменять PANEL_INVERT;
//   красный и синий перепутаны          -> поменять PANEL_RGB_ORDER;
//   изображение зеркальное/перевёрнуто   -> ROTATION (0..7).
static constexpr bool    PANEL_INVERT    = false;
static constexpr bool    PANEL_RGB_ORDER = false;  // false = порядок RGB
static constexpr uint8_t ROTATION        = 1;      // 1 = горизонтально, 480x320

// Скорость SPI. Цель ТЗ 40 МГц. Если на экране «снег» или полосы —
// снизить до 27 или 20 МГц (провода макета длинные, им тяжело).
static constexpr uint32_t SPI_WRITE_HZ = 40000000;
static constexpr uint32_t SPI_READ_HZ  = 16000000;  // не используется: SDO не подключён
static constexpr uint32_t TOUCH_SPI_HZ = 2500000;

// ШИМ подсветки 22 кГц: выше слышимого диапазона (нет писка дросселя)
// и в рекомендованных схемой 20-25 кГц.
static constexpr uint32_t BACKLIGHT_PWM_HZ = 22000;

// Где в NVS хранится калибровка тача.
static constexpr const char* NVS_NAMESPACE = "touch";
static constexpr const char* NVS_KEY       = "cal";
// LovyanGFX описывает калибровку восемью числами (x,y для 4 углов).
static constexpr size_t CAL_VALUES = 8;

Lgfx::Lgfx() {
    // ---- Шина SPI ----
    {
        auto cfg = bus_.config();
        cfg.spi_host   = SPI2_HOST;        // на S3 SPI2 = FSPI, любые пины через матрицу
        cfg.spi_mode   = 0;
        cfg.freq_write = SPI_WRITE_HZ;
        cfg.freq_read  = SPI_READ_HZ;
        cfg.spi_3wire  = false;
        cfg.use_lock   = true;             // защита шины при обращении из разных задач
        cfg.dma_channel = SPI_DMA_CH_AUTO; // DMA: кадр уходит в дисплей без участия CPU
        cfg.pin_sclk = pins::SPI_SCK;
        cfg.pin_mosi = pins::SPI_MOSI;
        cfg.pin_miso = pins::SPI_MISO;     // нужен только тачу (T_DO)
        cfg.pin_dc   = pins::LCD_DC;
        bus_.config(cfg);
        panel_.setBus(&bus_);
    }

    // ---- Дисплей ----
    {
        auto cfg = panel_.config();
        cfg.pin_cs   = pins::LCD_CS;
        cfg.pin_rst  = pins::LCD_RST;      // -1: сброс идёт от EN платы
        cfg.pin_busy = -1;
        // Физически матрица портретная 320x480, поворот задаём через ROTATION.
        cfg.memory_width  = 320;
        cfg.memory_height = 480;
        cfg.panel_width   = 320;
        cfg.panel_height  = 480;
        cfg.offset_x = 0;
        cfg.offset_y = 0;
        cfg.offset_rotation = 0;
        cfg.readable   = false;            // SDO дисплея не подключён: читать нельзя
        cfg.invert     = PANEL_INVERT;
        cfg.rgb_order  = PANEL_RGB_ORDER;
        cfg.dlen_16bit = false;
        cfg.bus_shared = true;             // на шине ещё тач: библиотека будет
                                           // освобождать её между операциями
        panel_.config(cfg);
    }

    // ---- Подсветка ----
    {
        auto cfg = light_.config();
        cfg.pin_bl      = pins::LCD_BL;
        cfg.invert      = false;           // вывод LED модуля активен в «1»
        cfg.freq        = BACKLIGHT_PWM_HZ;
        cfg.pwm_channel = 7;               // свободный канал LEDC
        light_.config(cfg);
        panel_.setLight(&light_);
    }

    // ---- Тач ----
    {
        auto cfg = touch_.config();
        // Сырые значения АЦП XPT2046 (12 бит). Точные границы задаст калибровка.
        cfg.x_min = 300;
        cfg.x_max = 3900;
        cfg.y_min = 200;
        cfg.y_max = 3800;
        cfg.pin_int    = -1;               // T_IRQ не подключён, опрос по SPI
        cfg.bus_shared = true;
        cfg.offset_rotation = 0;
        cfg.spi_host = SPI2_HOST;          // та же шина, что у дисплея
        cfg.freq     = TOUCH_SPI_HZ;
        cfg.pin_sclk = pins::SPI_SCK;
        cfg.pin_mosi = pins::SPI_MOSI;
        cfg.pin_miso = pins::SPI_MISO;
        cfg.pin_cs   = pins::TOUCH_CS;
        touch_.config(cfg);
        panel_.setTouch(&touch_);
    }

    setPanel(&panel_);
}

Lgfx& lcd() {
    // Объект создаётся при первом обращении, а не до setup(): так конструктор
    // гарантированно выполняется, когда ядро Arduino уже готово.
    static Lgfx instance;
    return instance;
}

bool begin() {
    Lgfx& d = lcd();
    // init() шлёт контроллеру команды запуска. Читать ответ мы не можем
    // (SDO не подключён), поэтому true здесь значит «шина поднялась»,
    // а работу дисплея проверяем глазами по цветным полосам ниже.
    bool ok = d.init();
    d.setRotation(ROTATION);
    d.setBrightness(0);

    // Проверка цветов: пять полос слева направо — красный, зелёный, синий,
    // белый, чёрный. Если порядок другой, см. настройки в начале файла.
    const int stripe = WIDTH / 5;
    d.fillRect(0 * stripe, 0, stripe, HEIGHT, TFT_RED);
    d.fillRect(1 * stripe, 0, stripe, HEIGHT, TFT_GREEN);
    d.fillRect(2 * stripe, 0, stripe, HEIGHT, TFT_BLUE);
    d.fillRect(3 * stripe, 0, stripe, HEIGHT, TFT_WHITE);
    d.fillRect(4 * stripe, 0, stripe, HEIGHT, TFT_BLACK);
    d.setTextColor(TFT_BLACK, TFT_WHITE);
    d.setTextSize(2);
    d.drawString("R G B W K", 3 * stripe + 4, 4);
    d.setBrightness(200);

    Serial.printf("Дисплей:        %dx%d, SPI %lu МГц -> %s\n", d.width(), d.height(),
                  (unsigned long)(SPI_WRITE_HZ / 1000000), ok ? "OK" : "ОШИБКА");

    // Полосы видны 1 с. Это ещё старт, задачи не запущены, ждать можно.
    delay(1000);
    return ok;
}

bool isTouched() {
    uint16_t x, y;
    return lcd().getTouchRaw(&x, &y) != 0;
}

// Рисует на экране подсказку и запускает встроенную процедуру LovyanGFX:
// по очереди показывает стрелки в 4 углах, ждёт касания каждой.
static void runCalibration(uint16_t* cal) {
    Lgfx& d = lcd();
    d.fillScreen(TFT_BLACK);
    d.setTextColor(TFT_WHITE, TFT_BLACK);
    d.setTextSize(2);
    d.setTextDatum(lgfx::textdatum_t::middle_center);
    d.drawString("Touch calibration", WIDTH / 2, HEIGHT / 2 - 20);
    d.drawString("tap the arrow tips", WIDTH / 2, HEIGHT / 2 + 10);
    d.setTextDatum(lgfx::textdatum_t::top_left);

    Serial.println("Тач:            калибровка, коснись остриём стилуса 4 углов");
    // Аргументы: цвет стрелки, цвет фона, размер стрелки, куда записать результат.
    d.calibrateTouch(cal, TFT_YELLOW, TFT_BLACK, 20);
    d.fillScreen(TFT_BLACK);
}

void setupTouch(bool forceCalibrate) {
    uint16_t cal[CAL_VALUES] = {0};
    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, false);  // false = чтение и запись

    // Отметка «откалибровать заново» из настроек на экране.
    if (prefs.getBool("recal", false)) {
        prefs.remove("recal");
        forceCalibrate = true;
    }
    bool haveSaved = prefs.getBytesLength(NVS_KEY) == sizeof(cal);
    if (haveSaved && !forceCalibrate) {
        prefs.getBytes(NVS_KEY, cal, sizeof(cal));
        lcd().setTouchCalibrate(cal);
        Serial.println("Тач:            калибровка загружена из NVS");
    } else {
        runCalibration(cal);
        prefs.putBytes(NVS_KEY, cal, sizeof(cal));
        Serial.print("Тач:            калибровка сохранена:");
        for (uint16_t v : cal) {
            Serial.printf(" %u", v);
        }
        Serial.println();
    }
    prefs.end();
}

void requestCalibration() {
    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, false);
    prefs.putBool("recal", true);
    prefs.end();
}

// Основная яркость и притушение. Меняют из разных задач (ui, ночной режим,
// будильник): одно 8-битное значение пишется целиком, гонка безвредна —
// в худшем случае следующий вызов поставит правильное.
static volatile uint8_t s_base = 200;
static volatile bool s_dimmed = false;
static volatile uint8_t s_dimLevel = 20;

static void applyBrightness() {
    const uint8_t base = s_base;
    lcd().setBrightness(s_dimmed && s_dimLevel < base ? s_dimLevel : base);
}

void setBrightness(uint8_t level) {
    s_base = level;
    applyBrightness();
}

void setDimmed(bool on, uint8_t level) {
    if (on == s_dimmed && level == s_dimLevel) return;
    s_dimmed = on;
    s_dimLevel = level;
    applyBrightness();
}

bool dimmed() { return s_dimmed; }

}  // namespace display
