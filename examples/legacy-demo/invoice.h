#ifndef INVOICE_H
#define INVOICE_H

#include "legacy_util.h"

/* Core invoice line item. Money is stored in cents to avoid float drift,
 * a decision nobody remembers making but everything depends on. */
typedef struct {
    char description[64];
    int  quantity;
    long unit_price_cents;
    long line_total_cents;
} invoice_line;

typedef struct {
    invoice_line lines[32];
    int  line_count;
    long subtotal_cents;
    long tax_cents;
    long total_cents;
    int  tax_rate_bp; /* basis points: 825 = 8.25% */
} invoice;

int  invoice_add_line(invoice* inv, const char* desc, int qty, long unit_cents);
int  invoice_compute_totals(invoice* inv);
long invoice_apply_discount(invoice* inv, int percent);
void invoice_print(const invoice* inv);

#endif /* INVOICE_H */
