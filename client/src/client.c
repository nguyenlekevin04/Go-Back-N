#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "../../common/include/data.h"
#include "../../common/include/config.h"
#include "../../common/include/logger.h"
#include "../include/clientSy.h"

static void usage(const char *progName)
{
    fprintf(stderr, "Usage: %s -a <server> -p <port> -f <file> -w <window>\n", progName);
    fprintf(stderr, "       -a <server> : server address (default: %s)\n",
            (DEFAULT_SERVER == NULL) ? "loopback" : DEFAULT_SERVER);
    fprintf(stderr, "       -p <port>   : server port (default: %s)\n", DEFAULT_PORT);
    fprintf(stderr, "       -f <file>   : input file\n");
    fprintf(stderr, "       -w <window> : window size (1..10)\n");
    exit(EXIT_FAILURE);
}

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
}

int main(int argc, char *argv[])
{
    const char *server     = DEFAULT_SERVER;
    const char *filename   = NULL;
    const char *port       = DEFAULT_PORT;
    const char *windowSize = "1";

    FILE *fp = NULL;
    long i;

    if (argc > 1) {
        for (i = 1; i < argc; i++) {
            if (((argv[i][0] == '-') || (argv[i][0] == '/')) &&
                (argv[i][1] != 0) && (argv[i][2] == 0)) {

                switch (tolower((unsigned char)argv[i][1])) {

                case 'a':
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        server = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'p':
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        port = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'f':
                    if (argv[i + 1] && argv[i + 1][0] != '-') {
                        filename = argv[++i];
                        break;
                    }
                    usage(argv[0]);
                    break;

                case 'w':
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

    fp = fopen(filename, "r");
    if (fp == NULL) {
        perror("fopen");
        return EXIT_FAILURE;
    }

    printf("Client: sending file '%s'\n", filename);

    log_config("transfer.log");
    log_clear();

    initClient((char *)server, port);

    if (arqSendHello(atoi(windowSize)) != 0) {
        fprintf(stderr, "Client: Hello failed, aborting.\n");
        fclose(fp);
        closeClient();
        return EXIT_FAILURE;
    }

    {
        struct app_unit app;
        int readResult;

        while ((readResult = readAppUnit(&app, fp)) > 0) {
            printf("Client: reading data packet (length: %ld bytes)\n", app.len);

            int sendResult;
            do {
                sendResult = arqSendData(&app, atoi(windowSize));
            } while (sendResult == -1);

            if (sendResult != 0 && sendResult != -1) {
                fprintf(stderr, "Client: error while sending: %d\n", sendResult);
                break;
            }
        }

        if (readResult < 0) {
            fprintf(stderr, "Client: error while reading the file\n");
            fclose(fp);
            closeClient();
            return EXIT_FAILURE;
        }

        if (readResult == 0) {
            printf("Client: end of file reached, all data sent\n");
        }
    }

    if (arqSendClose(atoi(windowSize)) != 0) {
        fprintf(stderr, "Client: error while sending close.\n");
    }

    fclose(fp);
    closeClient();

    return EXIT_SUCCESS;
}
