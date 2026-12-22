// web_auth.cpp — описание модуля в web_auth.h

#include "web_auth.h"

#include <Arduino.h>

#include "login_guard.h"

namespace web_auth {

static login_guard::Table s_table;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

uint32_t lockedSeconds(uint32_t ip) {
    portENTER_CRITICAL(&s_mux);
    const uint32_t s = s_table.secondsLeft(ip, millis());
    portEXIT_CRITICAL(&s_mux);
    return s;
}

void report(uint32_t ip, bool ok) {
    bool lockedNow = false;
    portENTER_CRITICAL(&s_mux);
    if (ok) {
        s_table.success(ip);
    } else {
        lockedNow = s_table.fail(ip, millis());
    }
    portEXIT_CRITICAL(&s_mux);
    if (lockedNow) {
        Serial.println("Веб: 5 неверных паролей подряд с одного адреса — ему вход закрыт на минуту");
    }
}

}  // namespace web_auth
