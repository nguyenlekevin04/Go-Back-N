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
#include "../../common/include/data.h"
#include "../../common/include/config.h"
#include "../../common/include/logger.h"
#include "../include/clientSy.h"

static int mySocket;
struct addrinfo *serverAddr;

void initClient(char *name, const char *port)
{
    struct addrinfo hint;
    struct addrinfo *result;

    memset(&hint, 0, sizeof(hint));
    hint.ai_family = DEFAULT_FAMILY;
    hint.ai_socktype = DEFAULT_SOCKTYPE;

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
        printf("Failed to close socket.\n");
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

    if (req != NULL && req->ReqType == ReqHello)
    {
        base = 0;
        nextSeqNum = 0;
        packetCount = 0;
        memset(timeouts, 0, sizeof(timeouts));

        for (int i = 0; i < GBN_TIMEOUT_UNITS; i++)
        {
            tv.tv_sec = 0;
            tv.tv_usec = GBN_TIMEOUT_INT_MS * 1000;

            log_event(">>>", "Client", "Hello", req->SeNr, nextSeqNum, base, "Sending Hello");

            if (sendto(mySocket, req, sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Failed to send Hello packet.\n");
                return NULL;
            }

            fd_set readFd;
            FD_ZERO(&readFd);
            FD_SET(mySocket, &readFd);

            int result = select(mySocket + 1, &readFd, NULL, NULL, &tv);
            if (result < 0)
            {
                printf("select() failed.\n");
                return NULL;
            }
            else if (result)
            {
                if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
                {
                    printf("Failed to receive data.\n");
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
                printf("No response received (attempt %d/%d).\n", i + 1, GBN_TIMEOUT_UNITS);
                log_event("###", "Client", "Hello", -1, nextSeqNum, base, "Timeout waiting for Hello Ack");
            }
        }
        return NULL;
    }
    else if (req != NULL && req->ReqType == ReqClose)
    {
        for (int i = 0; i < GBN_TIMEOUT_UNITS; i++)
        {
            tv.tv_sec = 0;
            tv.tv_usec = GBN_TIMEOUT_INT_MS * 1000;

            log_event(">>>", "Client", "Close", req->SeNr, nextSeqNum, base, "Sending Close");

            if (sendto(mySocket, req, sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Failed to send Close packet.\n");
                return NULL;
            }

            fd_set readFd;
            FD_ZERO(&readFd);
            FD_SET(mySocket, &readFd);

            int result = select(mySocket + 1, &readFd, NULL, NULL, &tv);
            if (result < 0)
            {
                printf("select() failed.\n");
                return NULL;
            }
            else if (result)
            {
                if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
                {
                    printf("Failed to receive data.\n");
                    log_event("###", "Client", "Error", -1, nextSeqNum, base, "recvfrom failed");
                    continue;
                }
                else
                {
                    char closeMsg[64];
                    snprintf(closeMsg, sizeof(closeMsg), "Received Answer during Close: SeNo=%ld", ans.SeNo);
                    log_event("<<<", "Client", "Close-ACK", ans.SeNo, nextSeqNum, base, closeMsg);

                    if (ans.SeNo < base)
                    {
                        char staleMsg[64];
                        snprintf(staleMsg, sizeof(staleMsg), "Ignoring Stale ACK %ld (Base=%u)", ans.SeNo, base);
                        log_event("###", "Client", "StaleACK", ans.SeNo, nextSeqNum, base, staleMsg);
                        continue;
                    }

                    if (ans.AnswType == AnswOk)
                    {
                        if (ans.SeNo == req->SeNr + 1)
                        {
                            log_event("###", "Client", "closing", ans.SeNo, nextSeqNum, base, "Close confirmed");
                            return &ans;
                        }
                        else if (ans.SeNo > base)
                        {
                            char progMsg[64];
                            snprintf(progMsg, sizeof(progMsg), "Progress in Close: Base moves to %ld", ans.SeNo);
                            log_event("###", "Client", "Close-Progress", ans.SeNo, nextSeqNum, base, progMsg);

                            base = ans.SeNo;
                            i = -1;
                            continue;
                        }
                        else if (ans.SeNo <= req->SeNr)
                        {
                            char gapMsg[64];
                            snprintf(gapMsg, sizeof(gapMsg), "Gap detected in Close: Server wants %ld", ans.SeNo);
                            log_event("###", "Client", "Close-Gap", ans.SeNo, nextSeqNum, base, gapMsg);

                            base = ans.SeNo;

                            for (unsigned int k = base; k < nextSeqNum; k++)
                            {
                                int idx = k % winSize;
                                char retryMsg[64];
                                snprintf(retryMsg, sizeof(retryMsg), "Retransmitting Packet: Data SeNr=%ld", window[idx].SeNr);
                                log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, retryMsg);

                                if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                                {
                                    printf("Failed to retransmit packet (gap).\n");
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
                printf("No response to Close received (attempt %d/%d).\n", i + 1, GBN_TIMEOUT_UNITS);
                log_event("###", "Client", "Close", -1, nextSeqNum, base, "Timeout waiting for Close Ack");
            }
        }
        return NULL;
    }
    else if (req == NULL || req->ReqType == ReqData)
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
                window[index] = *req;
                timeouts[index] = 0;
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

                for (unsigned int i = base; i < nextSeqNum; i++)
                {
                    timeouts[i % winSize] = 0;
                }
            }
        }

        if (*retransmission)
        {
            for (unsigned int i = base; i < nextSeqNum; i++)
            {
                int idx = i % winSize;
                char msg[64];
                snprintf(msg, sizeof(msg), "Retransmitting Packet: Data SeNr=%ld", window[idx].SeNr);
                log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, msg);
                if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                {
                    printf("Failed to send packet.\n");
                    return NULL;
                }
                else
                {
                    printf("Retransmission of packet %u successful.\n", i);
                }
            }
        }
        else if (packet_added)
        {
            int idx = (nextSeqNum - 1) % winSize;
            char msg[64];
            snprintf(msg, sizeof(msg), "Sending Packet: Data SeNr=%ld", window[idx].SeNr);
            log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, msg);

            if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
            {
                printf("Failed to send packet.\n");
                return NULL;
            }
            else
            {
                printf("Sent packet %lu successfully.\n", window[idx].SeNr);
            }
        }

        fd_set readFd;
        FD_ZERO(&readFd);
        FD_SET(mySocket, &readFd);

        int result = select(mySocket + 1, &readFd, NULL, NULL, &tv);
        if (result < 0)
        {
            printf("select() failed.\n");
            return NULL;
        }
        else if (result)
        {
            if (recvfrom(mySocket, &ans, sizeof(struct answer), 0, NULL, NULL) < 0)
            {
                printf("Failed to receive data.\n");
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
                        if (ackSeqNum > base + 1)
                        {
                            char missing[64];
                            snprintf(missing, sizeof(missing), "Impl. Confirmed: %u..%u", base, ackSeqNum - 1);
                            log_event("###", "Client", "ACK-Check", ans.SeNo, nextSeqNum, base, missing);
                            printf("Client: ACK %ld implicitly confirmed packets %u to %ld.\n", ans.SeNo, base, ans.SeNo - 1);
                        }

                        base = ackSeqNum;
                        packetCount = nextSeqNum - base;
                        log_event("###", "Client", "Window", ans.SeNo, nextSeqNum, base, "Window moved");
                    }
                    else if (ackSeqNum == old_base && nextSeqNum > base)
                    {
                        char rMsg[64];
                        snprintf(rMsg, sizeof(rMsg), "Duplicate ACK %u - Retransmit %u..%u", ackSeqNum, base, nextSeqNum - 1);
                        log_event("###", "Client", "Retrans", ackSeqNum, nextSeqNum, base, rMsg);

                        for (unsigned int k = base; k < nextSeqNum; k++)
                        {
                            int idx = k % winSize;
                            char retryMsg[64];
                            snprintf(retryMsg, sizeof(retryMsg), "Retransmit: Data SeNr=%ld", window[idx].SeNr);
                            log_event(">>>", "Client", "Data", window[idx].SeNr, nextSeqNum, base, retryMsg);

                            timeouts[idx] = 0;

                            if (sendto(mySocket, &window[idx], sizeof(struct request), 0, serverAddr->ai_addr, serverAddr->ai_addrlen) < 0)
                            {
                                printf("Failed to retransmit packet.\n");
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
            for (unsigned int i = base; i < nextSeqNum; i++)
            {
                int idx = i % winSize;
                timeouts[idx]++;
                if (timeouts[idx] >= GBN_TIMEOUT_UNITS)
                {
                    char tMsg[64];
                    snprintf(tMsg, sizeof(tMsg), "Timeout for Packet SeNr=%lu", window[idx].SeNr);
                    log_event("###", "Client", "Timeout", window[idx].SeNr, nextSeqNum, base, tMsg);
                    printf("Client: timeout for packet %lu (attempt %u)\n", window[idx].SeNr, timeouts[idx]);
                }
            }
            return NULL;
        }
    }
    return NULL;
}

int arqSendHello(int winSize)
{
    struct request reqHello;
    reqHello.ReqType = 'H';
    reqHello.SeNr = nextSeqNum;

    int winFull;
    int retrans;

    struct answer *ans = doRequest(&reqHello, winSize, &winFull, &retrans);
    if (ans == NULL)
    {
        return -1;
    }
    else if (ans->AnswType == AnswHello)
    {
        printf("Server confirmed Hello.\n");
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

    if (winFull)
    {
        return -1;
    }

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

    while (base < nextSeqNum) {
        doRequest(NULL, winSize, &winFull, &retransmission);
    }

    log_event("###", "Client", "closing", 0, 0, 0, "all ACKs received");

    struct request req;
    req.ReqType = ReqClose;
    req.SeNr = nextSeqNum;

    struct answer *ansFin = doRequest(&req, winSize, &winFull, &retransmission);

    if (ansFin == NULL) {
        return -1;
    } else if (ansFin->AnswType == AnswOk) {
        printf("All packets were acknowledged!\n");

        usleep(200000);
    } else if (ansFin->AnswType == AnswWarn || ansFin->AnswType == AnswErr) {
        return ansFin->SeNo;
    }
    return 0;
}
