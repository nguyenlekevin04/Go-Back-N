#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "data.h"
#include "config.h"
#include "clientSy.h"
#include "logger.h"

/* usage-Ausgabe */
static void usage(const char *progName)
{
    fprintf(stderr, "Usage: %s -a <server> -p <port> -f <file> -w <window>\n", progName);
    fprintf(stderr, "       -a <server> : Server-Adresse (Default: %s)\n",
            (DEFAULT_SERVER == NULL) ? "loopback" : DEFAULT_SERVER);
    fprintf(stderr, "       -p <port>   : Server-Port (Default: %s)\n", DEFAULT_PORT);
    fprintf(stderr, "       -f <file>   : Eingabedatei\n");
    fprintf(stderr, "       -w <window> : Fenstergröße (1..10)\n");
    exit(EXIT_FAILURE);
}

/* Eine Zeile aus Datei in app_unit einlesen (Begrenzung BufferSize).
 *
 * Signatur ist vorgegeben und soll beibehalten werden.
 *
 * - Rückgabewerte:
 *        > 1 : es wurden Nutzdaten gelesen
 *        > 0 : EOF (keine Daten mehr)
 *        < 0 : Fehler (z.B. ferror(f) != 0)
 */
static int readAppUnit(struct app_unit *app, FILE *f)
{
    char buf[BufferSize];

    if (app == NULL || f == NULL) {
        return -1;
    }

    
    if (fgets(buf, (int)sizeof(buf), f) == NULL) {
        if (feof(f)) {
            return 0;   
        }
        return -1;
    }

    memset(app, 0, sizeof(struct app_unit));


    strncpy(app->data, buf, BufferSize);
    app->data[BufferSize - 1] = '\0';

    app->len = (unsigned int)strlen(app->data);

    return (int)app->len;

//TODO

}

int main(int argc, char *argv[])
{
    const char *server     = DEFAULT_SERVER;    //Standard kommt aus config.h
    const char *filename   = NULL;
    const char *port       = DEFAULT_PORT;      
    const char *windowSize = "1";

    FILE *fp = NULL;
    long i;

    /* Kommandozeilenparameter auswerten */
    if (argc > 1) {                                                     //argc = Anzahl der Argument
        for (i = 1; i < argc; i++) {
            if (((argv[i][0] == '-') || (argv[i][0] == '/')) &&         //argv = Array des Argumenten Strings
                (argv[i][1] != 0) && (argv[i][2] == 0)) {               //argv ist der Programmname

                switch (tolower((unsigned char)argv[i][1])) {           //tolower mahct klein Buchstaben gross, unsigned char sodass keine probleme mit negativen werten kommen

                case 'a': /* Server-Adresse */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {         //hinter -a muss ein Wert, z.B -a ::1
                        server = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'p': /* Server-Port */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        port = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'f': /* Eingabedatei */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        filename = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'w': /* Fenstergröße */
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        windowSize = argv[++i];
                        int w = atoi(windowSize);
                        if (w < 1 || w > GBN_MAX_WINDOW) {
                             fprintf(stderr, "Error: Window size must be between 1 and %d\n", GBN_MAX_WINDOW);
                             exit(EXIT_FAILURE);
                        }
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

    if (!filename) {
        usage(argv[0]);
    }

    //TODO
    fp = fopen(filename, "r");
    if (fp == NULL) {
    perror("fopen");
    return EXIT_FAILURE;
    }   
    (void)fp; /* Platzhalter, damit der Compiler nicht warnt */

    printf("Client: sending file '%s'\n", filename);

    log_config("transfer.log");
    log_clear();

    /* ARQ-Client initialisieren */
    initClient((char *)server, port);       //(char*)server ist ein casr

    /* Hello/Verbindungsaufbau */
    if (arqSendHello(atoi(windowSize)) != 0) {                  //atoi macht aus einer "5" eien 5
        fprintf(stderr, "Client: Hello failed, aborting.\n");
        /* TODO: Datei ggf. schließen, falls sie bereits geöffnet wurde */
        if (fp != NULL) {
        fclose(fp);
        fp = NULL;
        }
        closeClient();
        return EXIT_FAILURE;
    }

    /* Datei -> zeilenweise lesen und jede Zeile als app_unit an 
	 * arqSendData() übergeben 
     *
     *   - Fehlerfall (readAppUnit(..) < 0) behandeln
     */
    {
        struct app_unit app;
      
        (void)app;
        int readResult;
    
        while ((readResult = readAppUnit(&app, fp)) > 0) {
        printf("Client: Lese Datenpaket (Länge: %ld Bytes)\n", app.len);
        
        int sendResult;
        do {
            sendResult = arqSendData(&app, atoi(windowSize));
            // -1 means retry (timeout or window full)
        } while (sendResult == -1);

        if (sendResult != 0 && sendResult != -1) {
             fprintf(stderr, "Client: Fehler beim Senden: %d\n", sendResult);
             break;
        }
        }
    
        if (readResult < 0) {
            fprintf(stderr, "Client: Fehler beim Lesen der Datei\n");
            fclose(fp);
            closeClient();
            return EXIT_FAILURE;
        }
    
        if (readResult == 0) {
            printf("Client: Dateiende erreicht, alle Daten gesendet\n");
        }
    }

    /* Close / Verbindungsabbau */
    if (arqSendClose(atoi(windowSize)) != 0) {
        fprintf(stderr, "Client: error while sending close.\n");
    }

    //TODO
    if (fp != NULL) {
    fclose(fp);
    fp = NULL;
    }
    closeClient();
    
    return EXIT_SUCCESS;
}
