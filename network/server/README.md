# Server

Concurrent server running as a daemon on Linux, written in C++ (Network Programming).

Planned role: read and parse text measurement lines from the board over UART, convert measurements into binary TLV frames (`network/`), serve many clients concurrently over TCP, answer multicast discovery requests and keep a shared configuration that clients can change under synchronised access.
Messages on the network side are TLV frames (`docs/protocol.md`).

Status: architecture designed in `../docs/architecture.md`; implementation not started.
Outline: `../docs/` (Network Programming, 1 page A4 on UPEL).

Build: TODO (CMake, needs Linux).