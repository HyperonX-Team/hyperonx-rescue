#ifndef REPORT_MODULE_H
#define REPORT_MODULE_H

#include "invoice.h"

/* Reporting module bolted on in 2013 and never refactored.
 * Generates quarterly rollups. Nobody has touched the tax logic since. */
typedef struct {
    int year;
    int quarter;
    long gross_cents;
    long net_cents;
    int line_items;
    int flags;
} quarterly_report;

#define REPORT_FLAG_NET_ONLY   (1 << 0)
#define REPORT_FLAG_INCLUDE_TAX (1 << 1)
#define REPORT_FLAG_AUDIT      (1 << 2)

int  report_build(quarterly_report* out, const invoice* inv, int year, int quarter);
int  report_classify(const quarterly_report* r);
long report_adjust(quarterly_report* r, int mode, int percent, int retries);
void report_dump(const quarterly_report* r);

#endif /* REPORT_MODULE_H */
