#ifndef LEGACY_UTIL_H
#define LEGACY_UTIL_H

#include <stddef.h>

/* String helpers inherited from a pre-C99 utility shim. */
char* util_trim(char* s);
int   util_strcasecmp(const char* a, const char* b);
int   util_parse_int(const char* s, int* out);
long  util_parse_money_cents(const char* s);
void  util_bzero(void* p, size_t n);

/* TODO: replace with something that actually handles negative values */
long  util_round_money(long cents);

#endif /* LEGACY_UTIL_H */
