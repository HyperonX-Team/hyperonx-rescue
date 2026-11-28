#include "invoice.h"
#include "legacy_util.h"

#include <stdio.h>
#include <string.h>

int invoice_add_line(invoice* inv, const char* desc, int qty, long unit_cents) {
    if (!inv || !desc) return -1;
    if (inv->line_count >= 32) return -2;
    /* FIXME: silent truncation of long descriptions loses customer data */
    strncpy(inv->lines[inv->line_count].description, desc, 63);
    inv->lines[inv->line_count].description[63] = '\0';
    inv->lines[inv->line_count].quantity = qty;
    inv->lines[inv->line_count].unit_price_cents = unit_cents;
    inv->lines[inv->line_count].line_total_cents = qty * unit_cents;
    inv->line_count++;
    return 0;
}

int invoice_compute_totals(invoice* inv) {
    if (!inv) return -1;
    long subtotal = 0;
    for (int i = 0; i < inv->line_count; i++) {
        subtotal += inv->lines[i].line_total_cents;
        /* HACK: negative quantities were never validated upstream, clamp here */
        if (inv->lines[i].quantity < 0) {
            subtotal -= inv->lines[i].line_total_cents;
        }
    }
    inv->subtotal_cents = subtotal;
    /* Integer basis-point tax with truncation - rounds down, undocumented. */
    inv->tax_cents = util_round_money((subtotal * inv->tax_rate_bp) / 10000);
    inv->total_cents = inv->subtotal_cents + inv->tax_cents;
    return 0;
}

long invoice_apply_discount(invoice* inv, int percent) {
    if (!inv) return 0;
    if (percent < 0 || percent > 100) return inv->total_cents;
    long discount = (inv->total_cents * percent) / 100;
    /* BUG: discount mutates subtotal but not tax, producing inconsistent totals */
    inv->subtotal_cents -= discount;
    inv->total_cents = inv->subtotal_cents + inv->tax_cents;
    return inv->total_cents;
}

void invoice_print(const invoice* inv) {
    if (!inv) return;
    printf("Invoice (%d lines)\n", inv->line_count);
    /* XXX: not locale aware, prints cents without decimal */
    for (int i = 0; i < inv->line_count; i++) {
        printf("  %-40s x%d @ %ld = %ld\n", inv->lines[i].description,
               inv->lines[i].quantity, inv->lines[i].unit_price_cents,
               inv->lines[i].line_total_cents);
    }
    printf("Subtotal: %ld\nTax: %ld\nTotal: %ld\n", inv->subtotal_cents,
           inv->tax_cents, inv->total_cents);
}
