# Go-Back-N — A Reliable File Transfer Protocol over UDP

Go-Back-N implements reliable file transfer over UDP using the Go-Back-N ARQ (Automatic Repeat reQuest) protocol, written from scratch in C without any frameworks. It supports a sliding window, timeouts with retransmission, and simulated network errors (packet loss and ACK loss) to test the robustness of the protocol. It is built to run on Linux and macOS.


## Quickstart

### Requirements
- `gcc`
- `make`

### Build the project
```bash
make
```

### Start the server
```bash
bin/server -f output.txt
```

### Start the client
```bash
bin/client -f input.txt -w 4
```

### Remove build output
```bash
make clean
```


## Examples

### Default transfer
Server listens on the default port (3333) and writes to `output.txt`:
```bash
bin/server -f output.txt
```
Client sends `input.txt` with a window size of 4:
```bash
bin/client -f input.txt -w 4
```

### Simulating an unreliable connection
Server drops 10% of requests and 5% of ACKs:
```bash
bin/server -f test.txt -r 0.1 -a 0.05
```
The client's timeout and retransmission logic recovers the lost packets automatically.

### Sending to a remote host
```bash
bin/client -a 192.168.1.10 -p 8080 -f input.txt -w 8
```


## Architecture

The protocol is built around a simple pipeline on each side:

```
Client:  input file → app_unit → ARQ window/timers → UDP socket → network
Server:  network → UDP socket → ARQ request handling → app callbacks → output file
```


## Components

- **client / client.c** — CLI entry point; parses arguments, reads the input file, drives the transfer
- **client / clientSy.c** — ARQ client logic: connection setup, sliding window, timeouts, retransmission
- **server / server.c** — CLI entry point; parses arguments, opens the output file, registers app callbacks
- **server / serverSy.c** — ARQ server logic: request dispatch, cumulative ACKs, loss simulation
- **common / error.c** — table of protocol error messages
- **common / logger.c** — writes protocol events to `transfer.log`
- **common / data.h** — shared protocol structures (`app_unit`, `request`, `answer`) and error codes
- **common / config.h** — shared configuration constants (ports, buffer sizes, defaults)


## Features

- **Sliding window** — configurable window size (1..10 packets)
- **Timeout & retransmission** — lost packets are automatically resent (Go-Back-N: on timeout, the whole window is resent)
- **Cumulative ACKs** — a single ACK confirms all packets up to that sequence number
- **Loss simulation** — independently configurable request-loss and ACK-loss probabilities on the server for testing
- **Non-blocking sockets** — client and server use non-blocking UDP sockets with timeout-driven polling
- **Event logging** — every sent/received request and answer is logged to `transfer.log` with sequence numbers and window state


## Limitations / possible future improvements

- **Cumulative ACK only** — no selective repeat, so a single lost packet triggers retransmission of the whole window
- **No congestion control** — the window size is fixed for the whole transfer, not adapted to network conditions
- **No flow control** — the receiver cannot signal the sender to slow down
- **Single transfer per server run** — the server handles one client transfer at a time
- **No automated test suite yet**
