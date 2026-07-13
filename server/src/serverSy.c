
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <time.h>

#include "../../common/include/data.h"
#include "../../common/include/config.h"
#include "../include/serverSy.h"
#include "../../common/include/logger.h"

int globalSockfd = -1;
struct sockaddr_storage clientAddr;
socklen_t addrLen = sizeof(clientAddr);

unsigned long nextExpected = 0;

appStartFn g_appStart;
appWriteFn g_appWrite;
appEndFn g_appEnd;

int initServer(const char *port)
{
    if (port == NULL) {
        port = DEFAULT_PORT;
    }

    struct addrinfo prefs, *cur, *res;
    int status;

    memset(&prefs, 0, sizeof prefs);
    prefs.ai_family   = DEFAULT_FAMILY;
    prefs.ai_socktype = DEFAULT_SOCKTYPE;
    prefs.ai_flags    = AI_PASSIVE;

    status = getaddrinfo(NULL, port, &prefs, &res);

    if (status != 0) {
        fprintf(stderr, "Fatal error: %s (port: %s, reason: %s)\n",
                errorTable[ERR_INTERNAL], port, gai_strerror(status));
        return -1;
    }

    for (cur = res; cur != NULL; cur = cur->ai_next) {

        int sockfd = socket(cur->ai_family, cur->ai_socktype, cur->ai_protocol);
        if (sockfd == -1) {
            continue;
        }

        printf("Socket created: %i\n", sockfd);

        if (bind(sockfd, cur->ai_addr, cur->ai_addrlen) == -1) {
            close(sockfd);
            continue;
        }

        printf("Socket bound to port %s\n", port);
        globalSockfd = sockfd;

        break;
    }

    freeaddrinfo(res);

    if (cur == NULL) {
        fprintf(stderr, "Fatal error: %s (could not bind socket)\n",
                errorTable[ERR_INTERNAL]);
        return -2;
    }

    return 0;
}

struct request *getRequest(void)
{
    static struct request req;

    addrLen = sizeof(clientAddr);
    ssize_t bytes = recvfrom(globalSockfd, &req, sizeof(req), 0,
                            (struct sockaddr *)&clientAddr, &addrLen);

    if (bytes < 0) {
        perror("recvfrom");
        return NULL;
    }

    if ((size_t)bytes < (sizeof(req.ReqType) + sizeof(req.FlNr) + sizeof(req.SeNr))) {
        fprintf(stderr, "Packet smaller than expected!\n");
        return NULL;
    }

    return &req;
}

int sendAnswer(struct answer *answerPtr)
{
    if (answerPtr == NULL) {
        fprintf(stderr, "Error: %s (sendAnswer called with NULL)\n",
                errorTable[ERR_INTERNAL]);
        return -1;
    }

    ssize_t bytes = sendto(globalSockfd, answerPtr, sizeof(*answerPtr), 0, (struct sockaddr *)&clientAddr, addrLen);

    if (bytes < 0) {
        perror("sendto");
        fprintf(stderr, "Warning: %s (failed to send answer)\n",
                errorTable[ERR_INTERNAL]);
        return -1;
    }

    return 0;
}

int exitServer(void)
{
    if (globalSockfd >= 0) {
        if (close(globalSockfd) == -1) {
            perror("close");
        }

        globalSockfd = -1;
    }

    nextExpected = 0;

    printf("Server shut down and resources released.\n");
    return 0;
}

static struct answer *processRequest(struct request *reqPtr,
                                     struct answer *answPtr,
                                     double lossReq)
{
    const char *reqTypeStr = (reqPtr->ReqType == ReqHello) ? "Hello" :
                             (reqPtr->ReqType == ReqData)  ? "Data"  :
                             (reqPtr->ReqType == ReqClose) ? "Close" : "Unknown";

    if (reqPtr->ReqType == ReqData && (rand() % 101 / 100.0) < lossReq) {
        char msg[64];
        snprintf(msg, sizeof(msg), "Simulated Packet Loss (%li)", reqPtr->SeNr);
        log_event("###", "Server", "Data", reqPtr->SeNr, nextExpected, nextExpected, msg);
        return NULL;
    }

    char msg[64];
    snprintf(msg, sizeof(msg), "Received Request: %s (%li)", reqTypeStr, reqPtr->SeNr);
    log_event("<<<", "Server", reqTypeStr, reqPtr->SeNr, nextExpected, nextExpected, msg);

    answPtr->SeNo     = nextExpected;
    answPtr->AnswType = AnswOk;
    answPtr->ErrNo    = ERR_NONE;

    switch (reqPtr->ReqType) {

        case ReqHello: {

            nextExpected = 0;

            if (g_appStart && g_appStart() < 0) {
                answPtr->AnswType = AnswErr;
                answPtr->ErrNo    = ERR_FILE_ERROR;

            } else {
                answPtr->AnswType = AnswHello;
                answPtr->SeNo     = nextExpected;
            }

            break;
        }

        case ReqData: {

            if (reqPtr->SeNr == nextExpected) {

                if (g_appWrite && g_appWrite(reqPtr->name, reqPtr->FlNr) < 0) {
                    answPtr->AnswType = AnswErr;
                    answPtr->ErrNo    = ERR_FILE_ERROR;

                } else {
                    nextExpected++;
                }

            } else {
                char gapMsg[64];
                snprintf(gapMsg, sizeof(gapMsg), "Gap: Expected %ld, got %ld - sending last ACK", nextExpected, reqPtr->SeNr);
                log_event("###", "Server", "Gap", reqPtr->SeNr, nextExpected, nextExpected, gapMsg);
            }

            answPtr->SeNo = nextExpected;
            break;
        }

        case ReqClose: {

            if (reqPtr->SeNr == nextExpected) {

                if (g_appEnd) {
                    g_appEnd();
                }

                answPtr->SeNo = nextExpected + 1;
                answPtr->AnswType = AnswOk;

            } else {
                char gapMsg[64];
                snprintf(gapMsg, sizeof(gapMsg), "Gap detected: Expected %ld, got Close(%ld)", nextExpected, reqPtr->SeNr);
                log_event("###", "Server", "Close-Gap", reqPtr->SeNr, nextExpected, nextExpected, gapMsg);

                answPtr->SeNo = nextExpected;
                answPtr->AnswType = AnswOk;
            }
            break;
        }

        default:
            answPtr->AnswType = AnswErr;
            answPtr->ErrNo    = ERR_ILLEGAL_REQUEST;
    }

    char msg2[64];
    snprintf(msg2, sizeof(msg2), "Processed: %s (%li)", reqTypeStr, reqPtr->SeNr);
    log_event("<<<", "Server", reqTypeStr, reqPtr->SeNr, nextExpected, nextExpected, msg2);

    return answPtr;
}

int arqServerLoop(const char *port,
                  double lossReq,
                  double lossAck,
                  appStartFn appStart,
                  appWriteFn appWrite,
                  appEndFn appEnd)
{
    g_appStart = appStart;
    g_appWrite = appWrite;
    g_appEnd   = appEnd;

    srand(time(NULL));

    if (initServer(port) < 0) {
        return -1;
    }

    struct request *req;
    struct answer  ans;

    int running = 1;

    while (running) {
        req = getRequest();

        if (req != NULL) {
            struct answer *result = processRequest(req, &ans, lossReq);

            if (result != NULL) {

                if ((rand() % 101 / 100.0) >= lossAck) {

                    char ackMsg[64];
                    snprintf(ackMsg, sizeof(ackMsg), "Sending ACK %ld", result->SeNo);
                    log_event(">>>", "Server", "ACK", result->SeNo, nextExpected, nextExpected, ackMsg);

                    sendAnswer(result);
                }
                else {

                    char ackMsg[64];
                    snprintf(ackMsg, sizeof(ackMsg), "Simulated ACK Loss %ld", result->SeNo);
                    log_event("###", "Server", "ACK", result->SeNo, nextExpected, nextExpected, ackMsg);
                }

                if (req->ReqType == ReqClose && req->SeNr == nextExpected) {
                    running = 0;
                    break;
                }
            }
        }
    }

    return exitServer();
}
