#include "legacy_util.h"

#include <ctype.h>
#include <string.h>

char* util_trim(char* s) {
    if (!s) return s;
    char* end;
    while (isspace((unsigned char)*s)) s++;
    if (*s == 0) return s;
    end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) end--;
    end[1] = '\0';
    return s;
}

int util_strcasecmp(const char* a, const char* b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int util_parse_int(const char* s, int* out) {
    if (!s || !out) return -1;
    int sign = 1;
    long acc = 0;
    s = util_trim((char*)s);
    if (*s == '-') { sign = -1; s++; }
    if (!isdigit((unsigned char)*s)) return -2;
    while (isdigit((unsigned char)*s)) {
        acc = acc * 10 + (*s - '0');
        s++;
    }
    *out = (int)(acc * sign);
    return 0;
}

long util_parse_money_cents(const char* s) {
    if (!s) return -1;
    /* Money format: "12.34" -> 1234. TODO: no currency/locale handling. */
    long dollars = 0;
    int cents = 0;
    int seen = 0;
    const char* p = util_trim((char*)s);
    while (isdigit((unsigned char)*p)) {
        dollars = dollars * 10 + (*p - '0');
        p++;
    }
    if (*p == '.') {
        p++;
        while (isdigit((unsigned char)*p) && seen < 2) {
            cents = cents * 10 + (*p - '0');
            p++;
            seen++;
        }
    }
    if (seen == 1) cents *= 10;
    return dollars * 100 + cents;
}

void util_bzero(void* p, size_t n) {
    volatile unsigned char* v = (volatile unsigned char*)p;
    while (n--) *v++ = 0;
}

long util_round_money(long cents) {
    /* XXX: banker's rounding was requested; this is naive half-up. */
    return cents;
}
