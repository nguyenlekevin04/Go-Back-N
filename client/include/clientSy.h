#ifndef CLIENTSY_H
#define CLIENTSY_H

#include "../../common/include/data.h"

/* Initialize the UDP/ARQ client (server name & port). */
void initClient(char *name, const char *port);

/* Close the UDP/ARQ client (release socket etc.). */
void closeClient(void);

/* Connection setup: send Hello, wait for the answer.
 * Return value: 0 on success, !=0 on error.
 */
int arqSendHello(int winSize);

/* Reliably transfer one app_unit to the server.
 * Exactly one app_unit may be sent per call.
 * Return value: 0 on success, !=0 on error.
 */
int arqSendData(const struct app_unit *app, int winSize);

/* Cleanly close the connection (Close/ACK).
 * Return value: 0 on success, !=0 on error.
 */
int arqSendClose(int winSize);

#endif /* CLIENTSY_H */
