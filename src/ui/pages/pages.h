// =============================================================================
//  pages — страницы интерфейса (каждая в своём файле)
// =============================================================================
//  Каждая функция строит одну страницу внутри tile (480 x 276) и
//  регистрирует своё обновление через app::onRefresh.
//  Описание каждой — в начале её .cpp.
// =============================================================================
#pragma once

#include <lvgl.h>

namespace pages {

void buildHome(lv_obj_t* tile);
void buildAir(lv_obj_t* tile);
void buildCharts(lv_obj_t* tile);
void buildWeather(lv_obj_t* tile);
void buildForecast(lv_obj_t* tile);
void buildMarkets(lv_obj_t* tile);
void buildRadio(lv_obj_t* tile);
void buildAlarm(lv_obj_t* tile);
void buildTimer(lv_obj_t* tile);
void buildSettings(lv_obj_t* tile);

// Окна из настроек (pages/settings_*.cpp).
void openWifi();
void openTime();
void openReminders();  // pages/reminders.cpp, кнопка на главной

}  // namespace pages
