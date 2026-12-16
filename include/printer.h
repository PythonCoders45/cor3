#ifndef INCLUDE_PRINTER_H
#define INCLUDE_PRINTER_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

extern const uint8_t icon_printer[256];

void printer_init(void);
bool printer_print_document(const char *doc_title, const char *text, char *out_spool_path);
bool os_run_print_dialog(const char *doc_title, const char *text, char *out_spool_path);
int  printer_get_job_count(void);
const char *printer_get_last_job(void);
#endif
