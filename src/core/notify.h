#ifndef KINDC_CORE_NOTIFY_H
#define KINDC_CORE_NOTIFY_H

#include <stddef.h>

int notify_send(const char *title, const char *body);
int notify_available(void);
int notify_schedule(int enable, char *msg, size_t n);
int notify_scheduled(void);
int notify_run_due(int force_kind);

#endif
