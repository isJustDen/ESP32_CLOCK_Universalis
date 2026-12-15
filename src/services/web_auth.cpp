// web_auth.cpp — описание модуля в web_auth.h

#include "web_auth.h"

#include <Arduino.h>

#include "login_guard.h"

namespace web_auth {

static login_guard::Guard s_guard;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

uint32_t lockedSeconds() {
    portENTER_CRITICAL(&s_mux);
    const uint32_t s = s_guard.secondsLeft(millis());
    portEXIT_CRITICAL(&s_mux);
    return s;
}

void report(bool ok) {
    bool lockedNow = false;
    portENTER_CRITICAL(&s_mux);
    if (ok) {
        s_guard.success();
    } else {
        lockedNow = s_guard.fail(millis());
    }
    portEXIT_CRITICAL(&s_mux);
    if (lockedNow) {
        Serial.println("Веб: 5 неверных паролей подряд — вход закрыт на минуту");
    }
}

}  // namespace web_auth
