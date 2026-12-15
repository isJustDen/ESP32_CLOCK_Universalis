// fw_version.cpp — описание модуля в fw_version.h

#include "fw_version.h"

#include <ctype.h>
#include <string.h>

namespace fw_version {

// Читает неотрицательное число, двигает указатель. false — цифр нет.
static bool readNum(const char*& p, int& out) {
    if (!isdigit(static_cast<unsigned char>(*p))) return false;
    long v = 0;
    while (isdigit(static_cast<unsigned char>(*p))) {
        v = v * 10 + (*p - '0');
        if (v > 100000) return false;  // защита от переполнения и мусора
        ++p;
    }
    out = static_cast<int>(v);
    return true;
}

bool parse(const char* text, Version& out) {
    out = Version{};
    if (text == nullptr) return false;
    const char* p = text;
    if (*p == 'v' || *p == 'V') ++p;
    if (!readNum(p, out.major) || *p != '.') return false;
    ++p;
    if (!readNum(p, out.minor)) return false;
    if (*p == '.') {
        ++p;
        if (!readNum(p, out.patch)) return false;
    }
    // Хвост git describe: «-3-gabc1234» и/или «-dirty».
    if (*p == '-' && isdigit(static_cast<unsigned char>(p[1]))) {
        ++p;
        if (!readNum(p, out.ahead)) return false;
        if (p[0] != '-' || p[1] != 'g') return false;
        p += 2;
        while (isxdigit(static_cast<unsigned char>(*p))) ++p;
    }
    if (strcmp(p, "-dirty") == 0) p += 6;
    return *p == '\0';
}

int compare(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.ahead != b.ahead) return a.ahead < b.ahead ? -1 : 1;
    return 0;
}

Offer offer(const char* local, const char* remote) {
    Version r, l;
    if (!parse(remote, r)) return Offer::BadRemote;
    if (!parse(local, l)) return Offer::Unknown;
    const int c = compare(r, l);
    return c > 0 ? Offer::Newer : c == 0 ? Offer::Same : Offer::Older;
}

}  // namespace fw_version
