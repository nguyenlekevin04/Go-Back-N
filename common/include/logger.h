#ifndef LOGGER_H
#define LOGGER_H

/* Set the log file name used by log_event() and log_clear(). */
void log_config(const char *filename);

/* Truncate the configured log file (called once at startup). */
void log_clear(void);

/* Append one timestamped protocol event to the log file.
 * direction    : e.g. "TX" / "RX"
 * role         : e.g. "client" / "server"
 * req_type     : request/answer type as a short string (e.g. "DATA", "ACK")
 * seq_num      : sequence number of the packet involved
 * next_seq_num : next expected/sent sequence number
 * window_base  : current base of the sliding window
 * msg          : free-form message appended to the log line (may be NULL)
 */
void log_event(const char *direction, const char *role, const char *req_type,
               long seq_num, long next_seq_num, long window_base, const char *msg);

#endif /* LOGGER_H */
