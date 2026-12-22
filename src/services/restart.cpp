// restart.cpp — описание модуля в restart.h

#include "restart.h"

#include <Arduino.h>

#include "services/history_log.h"

namespace restart {

void now() {
    history_log::flush();
    Serial.flush();
    ESP.restart();
}

}  // namespace restart
