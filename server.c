#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "data.h"
#include "config.h"
#include "serverSy.h"
#include "logger.h"

/* Anwendungszustand: Ausgabedatei */
static const char *gOutputFile = NULL;  // Pfad/Name der Zieldatei
static FILE       *gFp         = NULL;  // Datei-Objekt
static int         gFileOk     = 0;     // Zustand der Datei


/**
 * Gibt die Verwendungsweise des Programms auf stderr aus und beendet es
 *
 * @param progName Name des Programms
 */
static void usage(const char *progName)
{
    fprintf(stderr, "Usage: %s -p <port> -f <outfile> [-r <lossReq>] [-a <lossAck>]\n",
            progName);
    fprintf(stderr, "   -p <port>    : Server-Port (Default: %s)\n", DEFAULT_PORT);
    fprintf(stderr, "   -f <outfile> : Ausgabedatei\n");
    fprintf(stderr, "   -r <lossReq> : Request-Verlustwahrscheinlichkeit (0.0..1.0)\n");
    fprintf(stderr, "   -a <lossAck> : ACK-Verlustwahrscheinlichkeit (0.0..1.0)\n");
    exit(EXIT_FAILURE);
}

/* Anwendungscallbacks für die ARQ-Schicht */

/**
 * Callback: Öffnet die Ausgabedatei für den Schreibvorgang
 *
 * Wird von der ARQ-Schicht zu Beginn einer Übertragung (ReqHello) aufgerufen
 *
 * @return int  0 -> Erfolg, Datei geöffnet
 * @return int -1 -> Fehler, kein Dateiname oder fopen fehlgeschlagen
 */
static int appStartTransfer(void)
{
    gFileOk = 0;

    if (!gOutputFile) {
        fprintf(stderr, "Server: no output file specified.\n");
        return -1;
    }

    // Datei öffnen oder erstellen (Binärmodus)
    gFp = fopen(gOutputFile, "wb");
    
    if (gFp == NULL) {
        perror("Server: Error opening file");
        return -1;
    }

    gFileOk = 1;
    printf("Server: start transfer -> writing to '%s'\n", gOutputFile);
    return 0;
}


/**
 * Callback: Schreibt empfangene Nutzdaten in die geöffnete Datei
 *
 * Wird von der ARQ-Schicht für jedes validierte DATA-Paket aufgerufen
 *
 * @param buf Zeiger auf die zu schreibenden Daten
 * @param len Anzahl der zu schreibenden Bytes
 *
 * @return int  0 -> Erfolg
 * @return int -1 -> Fehler, Datei nicht offen oder Schreibfehler
 */
static int appWriteData(const char *buf, unsigned long len)
{
    // Prüfen ob die Datei bereit ist
    if (!gFileOk || gFp == NULL) {
        fprintf(stderr, "Server: appWriteData called without open file.\n");
        return -1;
    }

    size_t written = fwrite(buf, 1, len, gFp);
    
    if (written < len) {
        perror("Server: Error writing to file");
        return -1;
    }

    return 0;
}


/**
 * Callback: Schließt die Ausgabedatei und beendet den Transfer
 *
 * Wird von der ARQ-Schicht am Ende der Übertragung (ReqClose) aufgerufen
 */
static void appEndTransfer(void)
{
    // Datei schließen falls sie noch offen ist
    if (gFp != NULL) {
        fclose(gFp);
        gFp = NULL;
        printf("Server: transfer finished, file closed.\n");
    }
    
    gFileOk = 0;
}


/* --- main: Argumente auswerten, ARQ-Schicht starten --- */

/**
 * Einstiegspunkt
 *
 * Wertet Argumente aus und startet die ARQ-Server-Schleife
 *
 * @param argc Anzahl der Argumente
 * @param argv Array der Argumentstrings
 *
 * @return int EXIT_SUCCESS bei regulärem Ende
 * @return int EXIT_FAILURE bei Fehlern
 */
int main(int argc, char *argv[])
{
    const char *port = DEFAULT_PORT;
    double lossReq   = 0.0;
    double lossAck   = 0.0;
    long i;

    /* Programmargumente auswerten */
    if (argc > 1) {
        for (i = 1; i < argc; i++) {
            if (((argv[i][0] == '-') || (argv[i][0] == '/')) &&
                (argv[i][1] != 0) && (argv[i][2] == 0)) {

                switch (tolower((unsigned char)argv[i][1])) {

                case 'p': /* Server-Port */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        port = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'f': /* Ausgabedatei */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        gOutputFile = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'r': /* Request-Verlust */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        lossReq = atof(argv[++i]);
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'a': /* ACK-Verlust */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        lossAck = atof(argv[++i]);
                        break;
                    }
                    usage(argv[0]);
                    break;

                default:
                    usage(argv[0]);
                    break;
                }
            } else {
                usage(argv[0]);
            }
        }
    }

    if (!gOutputFile) {
        usage(argv[0]);
    }

    log_config("transfer.log");

    printf("Server: listening on port %s\n", port);
    printf("Server: lossReq = %f, lossAck = %f\n", lossReq, lossAck);

    // Hauptschleife starten
    if (arqServerLoop(port, lossReq, lossAck,
                      appStartTransfer, appWriteData, appEndTransfer) < 0) {
        fprintf(stderr, "Server: arqServerLoop failed\n");
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
