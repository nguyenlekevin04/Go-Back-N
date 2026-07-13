#include <stdio.h>
#include <time.h>
#include <string.h>
#include <sys/time.h>
#include "../include/logger.h"

static char g_filename[256] = {0};

void log_config(const char *filename) {
    if (filename) {
        strncpy(g_filename, filename, sizeof(g_filename) - 1);
        g_filename[sizeof(g_filename) - 1] = '\0';
    }
}

void log_clear(void) {
    if (g_filename[0]) {
        FILE *fp = fopen(g_filename, "w");
        if (fp) {
            fclose(fp);
        } else {
            perror("Failed to clear log file");
        }
    }
}

void log_event(const char *direction, const char *role, const char *req_type, long seq_num, long next_seq_num, long window_base, const char *msg) {
    if (!g_filename[0]) return;

    FILE *fp = fopen(g_filename, "a");
    if (!fp) return;

    struct timeval tv;
    gettimeofday(&tv, NULL);
  
    fprintf(fp, "%s %04ld.%06ld %ld %ld %ld %s (%s) %s\n",
            direction,
            (long)(tv.tv_sec % 10000),
            (long)tv.tv_usec,
            seq_num,
            next_seq_num,
            window_base,
            role,
            req_type,
            msg ? msg : "");
    fclose(fp);
}
