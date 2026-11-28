#include "legacy_util.h"
#include "invoice.h"

#include <ctype.h>
#include <string.h>

/* Parser for a bespoke pipe-delimited invoice format invented in 2009.
 * Format: desc|qty|unit_cents per line. No escaping. No versioning. */
int parser_parse_line(const char* line, invoice* inv);

int parser_parse_line(const char* line, invoice* inv) {
    if (!line || !inv) return -1;
    char buf[256];
    size_t len = strlen(line);
    if (len >= sizeof(buf)) return -2;
    memcpy(buf, line, len + 1);

    char* desc = buf;
    char* first = strchr(buf, '|');
    if (!first) return -3;
    *first = '\0';
    char* qty_s = first + 1;
    char* second = strchr(qty_s, '|');
    if (!second) return -3;
    *second = '\0';
    char* unit_s = second + 1;

    int qty = 0;
    if (util_parse_int(qty_s, &qty) != 0) return -4;
    long unit = util_parse_money_cents(unit_s);
    if (unit < 0) return -5;

    util_trim(desc);
    return invoice_add_line(inv, desc, qty, unit);
}
