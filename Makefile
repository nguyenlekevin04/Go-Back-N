CC = gcc
CFLAGS = -Wall -Wextra -g
LDFLAGS = 

all: client server

client: client.c clientSy.c error.c logger.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o client client.c clientSy.c error.c logger.c

server: server.c serverSy.c error.c logger.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o server server.c serverSy.c error.c logger.c

clean:
	rm -f *.o client server *.csv transfer.log

.PHONY: all clean
