#ifndef LOGGER_H
#define LOGGER_H

void log_config(const char *filename);
void log_clear(void);
void log_event(const char *direction, const char *role, const char *req_type, long seq_num, long next_seq_num, long window_base, const char *msg);

#endif
