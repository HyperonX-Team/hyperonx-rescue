#include "invoice.h"
#include "legacy_util.h"
#include "report_module.h"

#include <stdio.h>
#include <string.h>

int parser_parse_line(const char* line, invoice* inv);

/* Legacy entry point. Reads invoices from stdin, one pipe-delimited line each.
 * No CLI flags. No error reporting beyond opaque negative codes. */
int main(void) {
    invoice inv;
    char line[256];

    util_bzero(&inv, sizeof(inv));
    inv.tax_rate_bp = 825; /* hardcoded 8.25% - the only market they ever sold to */

    while (fgets(line, sizeof(line), stdin)) {
        size_t n = strlen(line);
        if (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
            line[n - 1] = '\0';
        }
        if (line[0] == '\0') continue;
        int rc = parser_parse_line(line, &inv);
        if (rc != 0) {
            fprintf(stderr, "parse error %d\n", rc);
            return 1;
        }
    }

    invoice_compute_totals(&inv);
    invoice_print(&inv);

    quarterly_report rep;
    if (report_build(&rep, &inv, 2021, 4) == 0) {
        report_adjust(&rep, 0, 5, 3);
        report_dump(&rep);
    }
    return 0;
}
