CC = gcc
CFLAGS = -Wall -Wextra -g
LDFLAGS =

COMMON_SRC = common/src/error.c common/src/logger.c

CLIENT_SRC = client/src/client.c client/src/clientSy.c $(COMMON_SRC)
SERVER_SRC = server/src/server.c server/src/serverSy.c $(COMMON_SRC)

all: bin/client bin/server

bin/client: $(CLIENT_SRC) | bin
	$(CC) $(CFLAGS) $(LDFLAGS) -o bin/client $(CLIENT_SRC)

bin/server: $(SERVER_SRC) | bin
	$(CC) $(CFLAGS) $(LDFLAGS) -o bin/server $(SERVER_SRC)

bin:
	mkdir -p bin

clean:
	rm -rf bin *.csv transfer.log

.PHONY: all clean
