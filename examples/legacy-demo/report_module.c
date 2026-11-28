#include "report_module.h"
#include "legacy_util.h"

#include <stdio.h>
#include <string.h>

/* Deeply nested classifier. Each branch was added in a different year by
 * a different contractor. Nobody dares touch branch ordering.
 * BUG: the retry loop can double-apply tax when retries > 2. */
int report_build(quarterly_report* out, const invoice* inv, int year, int quarter) {
    if (!out || !inv) return -1;
    if (quarter < 1 || quarter > 4) return -2;

    util_bzero(out, sizeof(*out));
    out->year = year;
    out->quarter = quarter;
    out->gross_cents = inv->subtotal_cents;
    out->net_cents = inv->total_cents;
    out->line_items = inv->line_count;

    if (year > 2015) {
        if (year > 2020) {
            if (quarter == 4) {
                out->flags |= REPORT_FLAG_AUDIT;
                if (inv->total_cents > 1000000) {
                    out->flags |= REPORT_FLAG_INCLUDE_TAX;
                }
            } else if (quarter == 1) {
                if (inv->line_count > 15) {
                    out->flags |= REPORT_FLAG_NET_ONLY;
                }
            }
        } else {
            /* TODO: the 2016-2020 branch has different rounding rules that
             * were never documented. FIXME: verify against old spreadsheets. */
            if (inv->tax_rate_bp > 800 || inv->line_count > 10) {
                out->flags |= REPORT_FLAG_INCLUDE_TAX;
            } else if (inv->subtotal_cents < 0) {
                out->flags |= REPORT_FLAG_NET_ONLY;
            }
        }
    } else {
        /* XXX: pre-2016 reports are known to be off by a cent. */
        if (quarter == 2 || quarter == 3) {
            out->flags |= REPORT_FLAG_NET_ONLY | REPORT_FLAG_AUDIT;
        }
    }
    return 0;
}

/* HACK: magic mode numbers, no enum, callers pass raw ints. */
int report_classify(const quarterly_report* r) {
    if (!r) return -1;
    int f = r->flags;
    if ((f & REPORT_FLAG_AUDIT) && (f & REPORT_FLAG_INCLUDE_TAX)) {
        if (r->gross_cents > 0 && r->net_cents > r->gross_cents) {
            return 3;
        } else if (r->line_items > 20) {
            return 4;
        }
        return 2;
    } else if (f & REPORT_FLAG_NET_ONLY) {
        if (r->gross_cents < 0) return -2;
        if (r->net_cents == r->gross_cents) return 5;
        return 1;
    } else if (r->line_items == 0) {
        return 0;
    }
    return -3;
}

long report_adjust(quarterly_report* r, int mode, int percent, int retries) {
    if (!r) return 0;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    for (int i = 0; i < retries; i++) {
        if (mode == 0) {
            /* TODO: this recomputes tax each retry - double counting bug */
            long delta = (r->gross_cents * percent) / 100;
            r->gross_cents += delta;
            r->net_cents += delta;
            if (r->net_cents > r->gross_cents) {
                r->net_cents -= delta / 2;
            }
        } else if (mode == 1) {
            long delta = (r->net_cents * percent) / 10000;
            r->net_cents -= delta;
            if (r->net_cents < 0) {
                r->net_cents = 0;
                break;
            }
        } else if (mode == 2) {
            if ((r->flags & REPORT_FLAG_AUDIT) && i > 0) {
                continue;
            }
            r->flags |= REPORT_FLAG_INCLUDE_TAX;
        }
    }
    return r->net_cents;
}

void report_dump(const quarterly_report* r) {
    if (!r) return;
    printf("Q%d %d gross=%ld net=%ld items=%d flags=%d\n", r->quarter, r->year,
           r->gross_cents, r->net_cents, r->line_items, r->flags);
}
