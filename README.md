##RnKs_APL - File Transfer

Dieses Projekt implementiert eine verlässliche Dateiübertragung über UDP mittels Go-Back-N ARQ. Es erlaubt die Simulation von Netzwerkfehlern (Paketverlust und ACK-Verlust), um die Robustheit des Protokolls zu testen.


#Projekt bauen
Der Build-Prozess wird über das beigefügte Makefile gesteuert. Folgender Befehl erzeugt die ausführbaren Dateien für den Server und den Client.

> gcc -Wall -Wextra -g -o server server.c serverSy.c error.c logger.c

> gcc -Wall -Wextra -g -o client client.c clientSy.c error.c logger.c

oder mittels dem beigelieferten Makefile:

> make

#Projekt aufräumen
Zum Entfernen der temporär erstellten Dateien:

> make clean


##Server starten
Syntax: ./server -p <port> -f <outfile> [-r <lossReq>] [-a <lossAck>]

Parameter: 
-p <port>    : Server-Port (Standardmäßig: 3333) 
-f <outfile> : Ausgabedatei 
-r <lossReq> : Request-Verlustwahrscheinlichkeit (0.0..1.0) 
-a <lossAck> : ACK-Verlustwahrscheinlichkeit (0.0..1.0)

#Beispiele für den Server-Aufruf
Standardstart (Speichert in output.txt auf Port 3333):

> ./server -f output.txt

Simulation einer unzuverlässigen Verbindung (10% Paketverlust, 5% ACK-Verlust):

> ./server -f test.txt -r 0.1 -a 0.05


##Client starten
Syntax: ./client -a <server> -p <port> -f <file> -w <window>

Parameter: 
-a <server> : Server-Adresse (Standardmäßig: loopback) 
-p <port>   : Server-Port (Standardmäßig: 3333) 
-f <file>   : Eingabedatei 
-w <window> : Fenstergröße (1..10)

#Beispiele für den Client-Aufruf
Senden einer Datei an den lokalen Server mit Fenstergröße 4:

> ./client -f input.txt -w 4

Senden an eine spezifische IP-Adresse auf Port 8080:

> ./client -a 192.168.1.10 -p 8080 -f input.txt -w 8

