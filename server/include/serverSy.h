#ifndef SERVERSY_H_INCLUDED
#define SERVERSY_H_INCLUDED

#include "../../common/include/data.h"

/*
 * Application callbacks:
 * The ARQ layer calls these functions to hand received data
 * over to the application (server.c).
 */

/* Start of a transfer (e.g. open the output file).
 * Return value: 0 on success, <0 on error.
 */
typedef int  (*appStartFn)(void);

/* Write payload data into the application (e.g. to a file).
 * Return value: 0 on success, <0 on error.
 */
typedef int  (*appWriteFn)(const char *buf, unsigned long len);

/* End of a transfer (e.g. close the file). */
typedef void (*appEndFn)(void);

/* Create and bind the UDP socket for the given port (NULL = DEFAULT_PORT).
 * Return value: 0 on success, !=0 on error.
 */
int initServer(const char *port);

/* Block until one request is received; remembers the sender address
 * for the matching sendAnswer() call.
 * Return value: pointer to a static, internally-owned struct request,
 * or NULL on error.
 */
struct request *getRequest(void);

/* Send an answer to the client of the most recent getRequest() call.
 * Return value: 0 on success, !=0 on error.
 */
int sendAnswer(struct answer *answerPtr);

/* Close the UDP socket and release server resources.
 * Return value: 0 on success, !=0 on error.
 */
int exitServer(void);

/*
 * ARQ server main loop:
 *   - receives requests over UDP
 *   - runs the ARQ logic
 *   - invokes the callbacks for in-order data packets.
 *
 * lossReq / lossAck: request and ACK loss probability (0.0-1.0)
 * appStart/appWrite/appEnd: application callbacks.
 * The signature is fixed and must be kept as-is.
 */
int arqServerLoop(const char *port,
                  double lossReq,
                  double lossAck,
                  appStartFn appStart,
                  appWriteFn appWrite,
                  appEndFn appEnd);

#endif /* SERVERSY_H_INCLUDED */
