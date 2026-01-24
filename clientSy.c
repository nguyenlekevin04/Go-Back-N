#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <sys/time.h>
#include <sys/select.h>
#include <time.h>
#include "data.h"
#include "config.h"
#include "clientSy.h"
#include "logger.h"

/* --------------------------------------------------------------- */
/* Initialisierung / Abschluss                                   */
/* --------------------------------------------------------------- */
static int mySocket;    // globaler Socket
struct addrinfo *serverAddr; // globale Serveradresse

void initClient(char *name, const char *port)
{
    struct addrinfo hint;
    struct addrinfo *result;

    
    memset(&hint, 0, sizeof(hint));     // setzt alle Bytes in hint auf 0, um "Garbage-Werte" zu vermeiden
    hint.ai_family = DEFAULT_FAMILY;    //IPv6
    hint.ai_socktype = DEFAULT_SOCKTYPE; //UDP

    // Adressinformationen für Server ermitteln
    int status = getaddrinfo(name, port, &hint, &result);
    if (status != 0)
    {
        gai_strerror(status);
        return;
    }

    int fd = socket(result->ai_family, result->ai_socktype, result->ai_protocol);
    if (fd < 0)
    {
        return;
    }

    // Verhindert, dass der Socket blockiert ist (z.B. bei recvfrom, select, etc.)
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
    {
        return;
    }

    mySocket = fd;
    serverAddr = result;
}

void closeClient(void)
{
    int closeSocket = close(mySocket);
    if (closeSocket < 0)
    {
        printf("Socket konnte nicht geschlossen werden. \n");
        return;
    }

    mySocket = 0;
    serverAddr = NULL;
}

static unsigned int base;   
static unsigned int nextSeqNum;
static unsigned int packetCount;
struct request window[GBN_MAX_WINDOW];
unsigned int timeouts[GBN_MAX_WINDOW];

static struct answer *doRequest(struct request *req, int winSize, int *windowFull, int *retransmission)
{
    static struct answer ans;
    struct timeval tv;

    tv.tv_sec = 0;
    tv.tv_usec = GBN_TIMEOUT_INT_MS * 1000;

    // Verbindungsaufbau (Hello) behandeln
    if (req != NULL && req->ReqType == ReqHello)
    {
        base = 0;
        nextSeqNum = 0;
        packetCount = 0;
        memset(timeouts, 0, sizeof(timeouts)); // alle Bytes in timeouts auf 0 setzen, um "Garbage-Werte" zu vermeiden

        for (int i = 0; i < GBN_TIMEOUT_UNITS; i++)
        {
            tv.tv_sec = 0;
            tv.tv_usec = GBN_TIMEOUT_INT_MS * 1000;

            log_event(">>>", "Client", "Hello", req->SeNr, nextSeqNum, base, "Sending Hello");
            
            // Hello-Paket senden
            if (sendto(mySocket, req, sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Fehler beim Senden des Hello Pakets \n");
                return NULL;
            }

            fd_set readFd;
            FD_ZERO(&readFd); // setzt alle Sockets in readFd auf 0
            FD_SET(mySocket, &readFd); // fügt mySocket zu readFd hinzu

            // Warten auf Antwort mit Timeout
            int result = select(mySocket + 1, &readFd, NULL, NULL, &tv);
            if (result < 0) 
            {
                printf("Select ist fehlgeschlagen \n");
                return NULL;
            }
            else if (result) // Daten sind verfügbar zum Lesen
            {
                printf("Daten können jetzt empfangen werden.\n");

                // Antwort empfangen
                if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
                {
                    printf("Daten konnten nicht empfangen werden \n");
                    log_event("###", "Client", "Error", -1, nextSeqNum, base, "recvfrom failed");
                    continue;
                }
                else
                {
                    char msg[64];
                    snprintf(msg, sizeof(msg), "Received Hello Ack: SeNo=%ld", ans.SeNo);
                    log_event("<<<", "Client", "Hello-ACK", ans.SeNo, nextSeqNum, base, msg);
                    return &ans;
                }
            }
            else
            {
                printf("Keine Antwort bekommen (Versuch %d/%d).\n", i + 1, GBN_TIMEOUT_UNITS);
                log_event("###", "Client", "Hello", -1, nextSeqNum, base, "Timeout waiting for Hello Ack");
            }
        }
        return NULL;
    }
    else if (req != NULL && req->ReqType == ReqClose)   // Verbindungsabbau (Close) behandeln
    {
        for (int i = 0; i < GBN_TIMEOUT_UNITS; i++)
        {
            tv.tv_sec = 0;
            tv.tv_usec = GBN_TIMEOUT_INT_MS * 1000;

            log_event(">>>", "Client", "Close", req->SeNr, nextSeqNum, base, "Sending Close");

            // Close-Paket senden
            if (sendto(mySocket, req, sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Fehler beim Senden des Close Pakets \n");
                return NULL;
            }

            fd_set readFd;
            FD_ZERO(&readFd); // setzt alle Sockets in readFd auf 0
            FD_SET(mySocket, &readFd); // fügt mySocket zu readFd hinzu

            int result = select(mySocket + 1, &readFd, NULL, NULL, &tv);
            if (result < 0)
            {
                printf("Select ist fehlgeschlagen \n");
                return NULL;
            }
            else if (result) // Daten sind verfügbar zum Lesen
            {
                // Antwort empfangen
                if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
                {
                    printf("Daten konnten nicht empfangen werden \n");
                    log_event("###", "Client", "Error", -1, nextSeqNum, base, "recvfrom failed");
                    continue;
                }
                else
                {
                    char closeMsg[64];
                    snprintf(closeMsg, sizeof(closeMsg), "Received Answer during Close: SeNo=%ld", ans.SeNo);
                    log_event("<<<", "Client", "Close-ACK", ans.SeNo, nextSeqNum, base, closeMsg);

                    // Behandlung von Stale ACKs(d.h. ACKs für bereits bestätigte Pakete)
                    if (ans.SeNo < base)
                    {
                        char staleMsg[64];
                        snprintf(staleMsg, sizeof(staleMsg), "Ignoring Stale ACK %ld (Base=%u)", ans.SeNo, base);
                        log_event("###", "Client", "StaleACK", ans.SeNo, nextSeqNum, base, staleMsg);
                        continue;
                    }

                    // ACK-Verarbeitung für Close
                    if (ans.AnswType == AnswOk)
                    {
                        // Erwartetes ACK für Close erhalten
                        if (ans.SeNo == req->SeNr + 1)
                        {
                            log_event("###", "Client", "closing", ans.SeNo, nextSeqNum, base, "Close confirmed");
                            return &ans;
                        }
                        else if (ans.SeNo > base) // Fortschritt im Fenster, es fehlen noch ACKs
                        {
                            char progMsg[64];
                            snprintf(progMsg, sizeof(progMsg), "Progress in Close: Base moves to %ld", ans.SeNo);
                            log_event("###", "Client", "Close-Progress", ans.SeNo, nextSeqNum, base, progMsg);

                            base = ans.SeNo;
                            i = -1; 
                            continue;
                        }
                        else if (ans.SeNo <= req->SeNr) // Lücke im Fenster erkannt
                        {
                            char gapMsg[64];
                            snprintf(gapMsg, sizeof(gapMsg), "Gap detected in Close: Server wants %ld", ans.SeNo);
                            log_event("###", "Client", "Close-Gap", ans.SeNo, nextSeqNum, base, gapMsg);

                            base = ans.SeNo; 

                            // Go-Back-N Retransmission für fehlende Pakete
                            for (unsigned int k = base; k < nextSeqNum; k++)
                            {
                                int idx = k % winSize;
                                char retryMsg[64];
                                snprintf(retryMsg, sizeof(retryMsg), "Retransmitting Packet: Data SeNr=%ld", window[idx].SeNr);
                                log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, retryMsg);

                                if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                                {
                                    printf("Fehler beim Retransmit (Gap)\n");
                                }
                            }
                            i = -1; 
                            continue;
                        }
                    }
                    return &ans;
                }
            }
            else
            {
                printf("Keine Antwort auf Close bekommen (Versuch %d/%d).\n", i + 1, GBN_TIMEOUT_UNITS);
                log_event("###", "Client", "Close", -1, nextSeqNum, base, "Timeout waiting for Close Ack");
            }
        }
        return NULL;
    }
    else if (req == NULL || req->ReqType == ReqData)    // Datenpaket (Data) behandeln
    {
        packetCount = nextSeqNum - base;

        int index = nextSeqNum % winSize;
        int packet_added = 0;

        if (req != NULL) {
            if (packetCount >= (unsigned int)winSize)
            {
                *windowFull = 1;
            }
            else
            {
                window[index] = *req; // Paket ins Fenster einfügen
                timeouts[index] = 0; // Timeout-Zähler für dieses Paket zurücksetzen
                nextSeqNum++;
                packet_added = 1;
            }
        }

        *retransmission = 0;
        if (base < nextSeqNum)
        {
            int baseIdx = base % winSize;
            if (timeouts[baseIdx] >= GBN_TIMEOUT_UNITS)
            {
                *retransmission = 1;
                log_event("###", "Client", "Data", -1, nextSeqNum, base, "Timeout Detected - Go-Back-N");

                // Timeouts für alle Pakete im Fenster zurücksetzen für Retransmission
                for (unsigned int i = base; i < nextSeqNum; i++)
                {
                    timeouts[i % winSize] = 0;
                }
            }
        }

        if (*retransmission)
        {
            // Go-Back-N Retransmission: Alle Pakete im Fenster erneut senden
            for (unsigned int i = base; i < nextSeqNum; i++)
            {
                int idx = i % winSize;
                char msg[64];
                snprintf(msg, sizeof(msg), "Retransmitting Packet: Data SeNr=%ld", window[idx].SeNr);
                log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, msg);
                if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                {
                    printf("Fehler beim senden vom Paket \n");
                    return NULL;
                }
                else
                {
                    printf("Retransmission von Paket %u erfolgreich \n", i);
                }
            }
        }
        else if (packet_added)
        {
            // Neues Paket senden
            int idx = (nextSeqNum - 1) % winSize;
            char msg[64];
            snprintf(msg, sizeof(msg), "Sending Packet: Data SeNr=%ld", window[idx].SeNr);
            log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, msg);

            if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Fehler beim senden vom Paket. \n");
                return NULL;
            }
            else
            {
                printf("Senden von Paket %lu erfolgreich. \n", window[idx].SeNr);
            }
        }

        fd_set readFd;
        FD_ZERO(&readFd); // setzt alle Sockets in readFd auf 0
        FD_SET(mySocket, &readFd); // fügt mySocket zu readFd hinzu

        int result = select(mySocket + 1, &readFd, NULL, NULL, &tv); 
        if (result < 0)
        {
            printf("Select ist fehlgeschlagen \n");
            return NULL;
        }
        else if (result)
        {
            printf("Daten können jetzt empfangen werden.\n");

            // Antwort empfangen
            if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
            {
                printf("Daten konnten nicht empfangen werden \n");
                return NULL;
            }
            else
            {
                if (ans.AnswType == AnswOk)
                {
                    unsigned int old_base = base;
                    unsigned int ackSeqNum = ans.SeNo;

                    char msg[128];
                    snprintf(msg, sizeof(msg), "Received ACK: SeNo=%ld (Base=%u)", ans.SeNo, base);
                    log_event("<<<", "Client", "ACK", ans.SeNo, nextSeqNum, base, msg);

                    if (ackSeqNum > base)
                    {
                        // Schauen, ob Pakete bestätigt wurden
                        if (ackSeqNum > base + 1)
                        {
                            char missing[64];
                            snprintf(missing, sizeof(missing), "Impl. Confirmed: %u..%u", base, ackSeqNum - 1);
                            log_event("###", "Client", "ACK-Check", ans.SeNo, nextSeqNum, base, missing);
                            printf("Client: ACK %ld bestätigte Pakete %u bis %ld implizit.\n", ans.SeNo, base, ans.SeNo - 1);
                        }

                        base = ackSeqNum; // Fensterbasis aktualisieren
                        packetCount = nextSeqNum - base;
                        log_event("###", "Client", "Window", ans.SeNo, nextSeqNum, base, "Window moved");
                    }
                    else if (ackSeqNum == old_base && nextSeqNum > base)    // Duplikat-ACK erhalten
                    {
                        char rMsg[64];
                        snprintf(rMsg, sizeof(rMsg), "Duplicate ACK %u - Retransmit %u..%u", ackSeqNum, base, nextSeqNum - 1);
                        log_event("###", "Client", "Retrans", ackSeqNum, nextSeqNum, base, rMsg);

                        // Retransmission der fehlenden Pakete
                        for (unsigned int k = base; k < nextSeqNum; k++)
                        {
                            int idx = k % winSize;
                            char retryMsg[64];
                            snprintf(retryMsg, sizeof(retryMsg), "Retransmit: Data SeNr=%ld", window[idx].SeNr);
                            log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, retryMsg);

                            // Timeout-Zähler zurücksetzen
                            timeouts[idx] = 0;

                            // Retransmission des Pakets
                            if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                            {
                                printf("Fehler beim Retransmit\n");
                            }
                        }
                    }
                    return &ans;
                }
                else
                {
                    log_event("<<<", "Client", "Other", ans.SeNo, nextSeqNum, base, "Received Other Answer");
                    return &ans;
                }
            }
        }
        else
        {
            // Timeout behandeln
            for (unsigned int i = base; i < nextSeqNum; i++)
            {
                int idx = i % winSize;
                timeouts[idx]++;
                if (timeouts[idx] >= GBN_TIMEOUT_UNITS)
                {
                    char tMsg[64];
                    snprintf(tMsg, sizeof(tMsg), "Timeout for Packet SeNr=%lu", window[idx].SeNr);
                    log_event("###", "Client", "Timeout", window[idx].SeNr, nextSeqNum, base, tMsg);
                    printf("Client: Timeout für Paket %lu (Versuch %u)\n", window[idx].SeNr, timeouts[idx]);
                }
            }
            return NULL;
        }
    }
    return NULL;
}

/* --------------------------------------------------------------- */
/* Externe ARQ-API (Wrapper um doRequest)                         */
/* --------------------------------------------------------------- */

int arqSendHello(int winSize)
{
    struct request reqHello;
    reqHello.ReqType = 'H';
    reqHello.SeNr = nextSeqNum;

    int winFull;
    int retrans;

    struct answer *ans = doRequest(&reqHello, winSize, &winFull, &retrans);
    // Behandlung der Antwort
    if (ans == NULL)
    {
        return -1;
    }
    else if (ans->AnswType == AnswHello)
    {
        printf("Server hat Hello bestätigt\n");
    }
    else if (ans->AnswType == AnswWarn || ans->AnswType == AnswErr)
    {
        return ans->SeNo;
    }
    return 0;
}

int arqSendData(const struct app_unit *app, int winSize)
{
    struct request req;
    req.ReqType = ReqData;
    req.FlNr = app->len;
    req.SeNr = nextSeqNum;
    strcpy(req.name, app->data);

    int winFull = 0;
    int retransmission = 0;

    unsigned int seqBefore = nextSeqNum;

    doRequest(&req, winSize, &winFull, &retransmission);

    // Fehlerbehandlung, wenn Fenster voll ist
    if (winFull)
    {
        return -1;
    }

    // Überprüfen, ob das Paket erfolgreich hinzugefügt wurde
    if (seqBefore != nextSeqNum)
    {
        return 0;
    }

    return -1;
}

int arqSendClose(int winSize)
{
    int winFull; 
    int retransmission; 

    log_event("###", "Client", "closing", 0, 0, 0, "checking for missing ACKs");
    
    // Sicherstellen, dass alle Pakete bestätigt wurden
    while (base < nextSeqNum) { 
        doRequest(NULL, winSize, &winFull, &retransmission); 
    }
    
    log_event("###", "Client", "closing", 0, 0, 0, "all ACKs received");

    struct request req; 
    req.ReqType = ReqClose; 
    req.SeNr = nextSeqNum; 

    // Close-Paket senden und auf Bestätigung warten
    struct answer *ansFin = doRequest(&req, winSize, &winFull, &retransmission); 

    if (ansFin == NULL) { 
        return -1; 
    } else if (ansFin->AnswType == AnswOk) { 
        printf("Alle Pakete sind bestätigt angekommen! \n"); 

        usleep(200000); // 200ms 
    } else if (ansFin->AnswType == AnswWarn || ansFin->AnswType == AnswErr) { 
        return ansFin->SeNo;
    } 
    return 0; 
}