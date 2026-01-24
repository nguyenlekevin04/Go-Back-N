
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <time.h>

#include "data.h"
#include "config.h"
#include "serverSy.h"
#include "logger.h"

/* --------------------------------------------------------------- */
/*  SAP-Schicht (UDP)                                              */
/* --------------------------------------------------------------- */

int globalSockfd = -1;                      // Socket-Descriptor   
struct sockaddr_storage clientAddr;         // zuletzt bekannte Client-Adresse
socklen_t addrLen = sizeof(clientAddr);     

unsigned long nextExpected = 0;             // nächste erwartete Sequenznummer

// Zeiger auf Anwendungscallbacks
appStartFn g_appStart;
appWriteFn g_appWrite;
appEndFn g_appEnd; 


/**
 * Initialisieren und binden einer Socket an gewünschten Port
 *
 * @param port Der Port an den gebunden werden soll (DEFAULT 3333)
 *
 * @return int  0 -> Erfolg
 * @return int -1 -> Fehler bei der Adressauflösung (getaddrinfo)
 * @return int -2 -> Fehler beim Erstellen oder Binden des Sockets
 */
int initServer(const char *port)
{
    if (port == NULL) {
        port = DEFAULT_PORT;
    }

    struct addrinfo prefs, *cur, *res;
    int status;

    // Adress-Optionen konfigurieren
    memset(&prefs, 0, sizeof prefs);
    prefs.ai_family   = DEFAULT_FAMILY;         // -> v6
    prefs.ai_socktype = DEFAULT_SOCKTYPE;       // -> udp
    prefs.ai_flags    = AI_PASSIVE;             // -> bind

    status = getaddrinfo(NULL, port, &prefs, &res);

    if (status != 0) {
        fprintf(stderr, "Kritischer Fehler: %s (Port: %s, Grund: %s)\n", 
                errorTable[ERR_INTERNAL], port, gai_strerror(status));
        return -1;
    }

    // versuchen an Einträge der Ergebnisliste zu binden
    for (cur = res; cur != NULL; cur = cur->ai_next) {

        // Socket erstellen
        int sockfd = socket(cur->ai_family, cur->ai_socktype, cur->ai_protocol);
        if (sockfd == -1) {
            continue;
        }

        printf("Socket created: %i\n", sockfd);

        // Socket an Port binden
        if (bind(sockfd, cur->ai_addr, cur->ai_addrlen) == -1) {
            close(sockfd);
            continue;
        }

        printf("Socket bound to port %s\n", port);
        globalSockfd = sockfd;

        break;
    }

    freeaddrinfo(res);

    // endgültiger Fehlerfall
    if (cur == NULL) {
        fprintf(stderr, "Fataler Fehler: %s (Konnte Socket nicht binden)\n", 
                errorTable[ERR_INTERNAL]);
        return -2;
    }

    return 0;
}


/**
 * Empfängt ein Request-Paket vom Client
 *
 * @return struct request* Zeiger auf die empfangenen Daten oder NULL im Fehlerfall
 */
struct request *getRequest(void)
{
    static struct request req;

    // Größe von addrLen zurücksetzten; Daten empfangen
    addrLen = sizeof(clientAddr);
    ssize_t bytes = recvfrom(globalSockfd, &req, sizeof(req), 0, 
                            (struct sockaddr *)&clientAddr, &addrLen);

    if (bytes < 0) {
        perror("recvfrom");
        return NULL;
    }

    // korrekte Größe prüfen
    if ((size_t)bytes < (sizeof(req.ReqType) + sizeof(req.FlNr) + sizeof(req.SeNr))) {
        fprintf(stderr, "Paket kleiner als erwartet!\n");
        return NULL;
    }

    return &req;
}


/**
 * Sendet eine Antwort an den zuletzt bekannten Client
 *
 * @param answerPtr Zeiger auf die zu sendende Antwort-Struktur
 *
 * @return int  0 = Erfolg
 * @return int -1 = Fehler (NULL-Pointer oder sendto() fehlgeschlagen)
 */
int sendAnswer(struct answer *answerPtr)
{
    if (answerPtr == NULL) {
        fprintf(stderr, "Fehler: %s (sendAnswer mit NULL aufgerufen)\n", 
                errorTable[ERR_INTERNAL]);
        return -1;
    }

    // Daten an gespeicherte Adresse schicken
    ssize_t bytes = sendto(globalSockfd, answerPtr, sizeof(*answerPtr), 0, (struct sockaddr *)&clientAddr, addrLen);

    if (bytes < 0) {
        perror("sendto");
        fprintf(stderr, "Warnung: %s (Antwort konnte nicht gesendet werden)\n", 
                errorTable[ERR_INTERNAL]);
        return -1;
    }

    return 0;
}


/**
 * Beendet den Server und räumt Ressourcen auf
 *
 * Schließt den Socket und setzt alle protokollrelevanten 
 * Zustandsvariablen auf ihre Initialwerte zurück
 *
 * @return int 0 (immer erfolgreich)
 */
int exitServer(void)
{
    if (globalSockfd >= 0) {
        if (close(globalSockfd) == -1) {
            perror("close");
        }

        globalSockfd = -1;
    }

    nextExpected = 0;

    printf("Server beendet und Ressourcen freigegeben.\n");
    return 0;
}


/* --------------------------------------------------------------- */
/*  ARQ-/GBN-Logik (Empfänger)                                     */
/* --------------------------------------------------------------- */


/** 
 * Verarbeitet einen eingegangenen Request gemäß der Go-Back-N Logik
 *
 * Prüft Sequenznummern, simuliert Paketverluste und interagiert mit der 
 * Anwendungsschicht
 *
 * @param reqPtr  Eingegangenes Paket vom Client
 * @param answPtr Puffer für die zu sendende Antwort
 * @param lossReq Wahrscheinlichkeit für simulierten Paketverlust (0.0 bis 1.0)
 *
 * @return struct answer* Zeiger auf answPtr bei Erfolg, 
 * @return struck answer* = NULL, wenn Paket verworfen wurde
 */
static struct answer *processRequest(struct request *reqPtr,
                                     struct answer *answPtr,
                                     double lossReq)
{
    const char *reqTypeStr = (reqPtr->ReqType == ReqHello) ? "Hello" :
                             (reqPtr->ReqType == ReqData)  ? "Data"  :
                             (reqPtr->ReqType == ReqClose) ? "Close" : "Unknown";

    // Simulation von Paketverlust
    if (reqPtr->ReqType == ReqData && (rand() % 101 / 100.0) < lossReq) {
        char msg[64];
        snprintf(msg, sizeof(msg), "Simulated Packet Loss (%li)", reqPtr->SeNr);
        log_event("###", "Server", "Data", reqPtr->SeNr, nextExpected, nextExpected, msg);
        return NULL; 
    }

    char msg[64];
    snprintf(msg, sizeof(msg), "Received Request: %s (%li)", reqTypeStr, reqPtr->SeNr);
    log_event("<<<", "Server", reqTypeStr, reqPtr->SeNr, nextExpected, nextExpected, msg);

    // Standardantwort deklarieren
    answPtr->SeNo     = nextExpected; 
    answPtr->AnswType = AnswOk;
    answPtr->ErrNo    = ERR_NONE;

    // Verarbeitung des Pakets
    switch (reqPtr->ReqType) {

        case ReqHello: {            // Hello-Request

            // GBN Neustarten
            nextExpected = 0;

            // versuchen Datei zu öffnen
            if (g_appStart && g_appStart() < 0) {
                answPtr->AnswType = AnswErr;
                answPtr->ErrNo    = ERR_FILE_ERROR;

            } else {
                answPtr->AnswType = AnswHello;
                answPtr->SeNo     = nextExpected;
            }

            break;
        }

        case ReqData: {             // Data-Request

            // prüfen ob das Paket erwartet wurde
            if (reqPtr->SeNr == nextExpected) {

                // versuchen in Datei zu schreiben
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

        case ReqClose: {            // Close-Request

            // prüfen ob Close-Paket erwartet wurde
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
                
                // nach fehlendem Paket fragen
                answPtr->SeNo = nextExpected;
                answPtr->AnswType = AnswOk;
            }
            break;
        }

        default:                    // fehlerhafter Paket-Typ
            answPtr->AnswType = AnswErr;
            answPtr->ErrNo    = ERR_ILLEGAL_REQUEST;
    }

    char msg2[64];
    snprintf(msg2, sizeof(msg2), "Processed: %s (%li)", reqTypeStr, reqPtr->SeNr);
    log_event("<<<", "Server", reqTypeStr, reqPtr->SeNr, nextExpected, nextExpected, msg2);

    return answPtr;
}

/* --------------------------------------------------------------- */
/*  ARQ-Server-Hauptschleife                                       */
/* --------------------------------------------------------------- */

/**
 * Hauptschleife des GBN-Servers
 * 
 * Verwaltet den Lebenszyklus des Servers, simuliert Netzwerkfehler 
 * und delegiert die Paketverarbeitung
 *
 * @return int  0 bei regulärem Beenden
 * @return int -1 bei Initialisierungsfehler
 */
int arqServerLoop(const char *port,
                  double lossReq,
                  double lossAck,
                  appStartFn appStart,
                  appWriteFn appWrite,
                  appEndFn appEnd)
{

    // Funktionszeiger global speichern
    g_appStart = appStart;
    g_appWrite = appWrite;
    g_appEnd   = appEnd;

    srand(time(NULL));

    // Socket erstellen
    if (initServer(port) < 0) {
        return -1;
    }

    struct request *req;
    struct answer  ans;

    int running = 1;

    while (running) {
        req = getRequest();
        
        if (req != NULL) {
            // Paket verarbeiten (Simulation von Request-Verlust intern in processRequest)
            struct answer *result = processRequest(req, &ans, lossReq);
            
            if (result != NULL) {

                // Simulieren von ACK-Verlust
                if ((rand() % 101 / 100.0) >= lossAck) {        // Kein Verlust: ACK senden

                    char ackMsg[64];
                    snprintf(ackMsg, sizeof(ackMsg), "Sending ACK %ld", result->SeNo);
                    log_event(">>>", "Server", "ACK", result->SeNo, nextExpected, nextExpected, ackMsg);

                    sendAnswer(result);
                } 
                else {                                          // ACK geht verloren
                    
                    char ackMsg[64];
                    snprintf(ackMsg, sizeof(ackMsg), "Simulated ACK Loss %ld", result->SeNo);
                    log_event("###", "Server", "ACK", result->SeNo, nextExpected, nextExpected, ackMsg);
                }

                // Wenn ein ReqClose erfolgreich verarbeitet wurde, Schleife beenden
                if (req->ReqType == ReqClose && req->SeNr == nextExpected) {
                    running = 0;
                    break;
                }
            }
        }
    }

    return exitServer();
}
