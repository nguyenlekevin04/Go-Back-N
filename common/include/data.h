/* Shared data declarations for the Go-Back-N client/server protocol.
 * Used by C and C++ !
 * Only data concerning client and server !
 */

#ifndef DATA_H_INCLUDED
#define DATA_H_INCLUDED

/* Error messages are defined in error.c */
extern char *errorTable[];

/* Buffer size for data / lines */
#ifndef BufferSize
#define BufferSize 512
#endif

/* Application view: plain payload unit (without sequence numbers etc.) */
struct app_unit {
    unsigned long len;              /* payload length in bytes           */
    char          data[BufferSize]; /* payload data                      */
};

/* Request from client to server.
 *
 * ReqType:
 *   ReqHello : connection setup / start of transfer
 *   ReqData  : data packet
 *   ReqClose : end of transfer
 *
 * SeNr   : packet number (0, 1, 2, ...) in the ARQ protocol
 *          (not a byte position)
 * FlNr   : length of the payload in bytes
 */
struct request {
    unsigned char  ReqType;
#define ReqHello 'H'
#define ReqData  'D'
#define ReqClose 'C'

    unsigned long  FlNr;   /* length of the transferred data in bytes    */
    unsigned long  SeNr;   /* byte offset (sequence number) in the file  */

    char           name[BufferSize];  /* payload (line content)         */
};

/* Error codes for AnswWarn / AnswErr.
 * In AnswOk, SeNo has a different meaning (see struct answer).
 */
enum {
    ERR_NONE            = 0,
    ERR_WRONG_SEQ       = 1, /* wrong sequence number / out of order */
    ERR_FILE_ERROR      = 2, /* file could not be processed */
    ERR_ILLEGAL_REQUEST = 3, /* wrong ReqType / protocol violation */
    /* 4-6 reserved for custom ARQ errors */
    ERR_INTERNAL        = 7
};

/* Answer from the server.
 *
 * Meaning of SeNo:
 *  - AnswOk  : SeNo = number of the next expected packet
 *              (cumulative: all packets with SeNr < SeNo arrived correctly)
 *  - AnswWarn/AnswErr : SeNo = error code (ERR_*)
 */
struct answer {
    unsigned char AnswType;
#define AnswHello 'H'
#define AnswOk    'O'
#define AnswWarn  'W'
#define AnswErr   0xFF

    unsigned long FlNr;  /* currently unused, reserved for future use */
    unsigned long SeNo;  /* see explanation above                      */

#define ErrNo SeNo       /* alias: for Warn/Err, SeNo is the error code */
};

#define GBN_MAX_WINDOW       10
#define GBN_BUFFER_SIZE      (2 * GBN_MAX_WINDOW) /* to be implemented as a ring buffer on the client side */
#define GBN_TIMEOUT_INT_MS   100  /* time unit of one interval in milliseconds */
#define GBN_TIMEOUT_UNITS    3    /* timeout in units of TIMEOUT_INT      */

#endif /* DATA_H_INCLUDED */
