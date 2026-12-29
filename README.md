# mini-kafka

A small message broker written from scratch in C++20. Producers send messages to it over TCP, it saves them in append-only files, and consumers read them back in order.

It borrows Kafka's core ideas (topics, partitions, offsets and consumer groups) to explore crash-safe storage, binary formats, sockets and threads. It is a learning project: it does **not** speak the real Kafka protocol and isn't meant for production.

## Features

- **Topics split into partitions.** Messages with the same key always go to the same partition, so they stay in order.
- **Durable, append-only logs** with a CRC-32 checksum on every message.
- **Crash recovery.** A half-written message is cut off at startup.
- **Consumer groups** that remember how far they've read.
- **Waiting reads.** A consumer at the end of a partition waits for new messages instead of asking repeatedly.
- **Many clients at once,** with one thread per connection.

## Quick start

You need CMake 3.24 or later, Ninja and a C++20 compiler. The project has been built and tested on macOS with Apple Clang; other systems are untested. The first configure downloads GoogleTest.

```bash
cmake --preset debug
cmake --build --preset debug
```

Then use three terminals:

```bash
# 1. Start the broker
./build/debug/mk-broker --port 9000 --data ./data --partitions 3

# 2. Read partition 2 of "orders" (waits until the topic exists)
./build/debug/mk-consume --topic orders --partition 2 --group kitchen

# 3. Send a message
./build/debug/mk-produce --topic orders --key customer-42 --value "2 pizzas"
```

The producer prints where the message was stored:

```text
partition 2 offset 0
```

The consumer prints the offset, key and value, separated by tabs:

```text
0	customer-42	2 pizzas
```

To send one message per line, without keys:

```bash
printf 'soup\nsalad\n' | ./build/debug/mk-produce --topic orders --stdin
```

## High-level design

```mermaid
flowchart TD
    P[mk-produce] -->|TCP| S
    C[mk-consume] -->|TCP| S
    subgraph Broker
        S[Server] --> H[Request handlers]
        H --> T[TopicManager]
        H --> O[OffsetStore]
        T --> PA[Partition]
        PA --> L1[Log]
        O --> L2[Log]
    end
    L1 --> F1[(One file per partition)]
    L2 --> F2[(__offsets.log)]
```

Calls only go downward. The storage layer knows nothing about topics, threads or sockets.

| Component | What it does | Code |
|---|---|---|
| `Server` | Accepts connections and gives each one a thread | [src/net](src/net) |
| Request handlers | Decode a request, check it, act on it and reply. One class per request type | [src/protocol](src/protocol) |
| `TopicManager` | Creates and loads topics, and picks a partition for each message | [src/broker](src/broker) |
| `Partition` | Makes a log safe to share between threads, and lets readers wait | [src/broker](src/broker) |
| `OffsetStore` | Saves each consumer group's progress | [src/broker](src/broker) |
| `Log` | Appends, reads by offset and recovers one file | [src/storage](src/storage) |
| `Client` | Used by the two commands and the tests | [src/client](src/client) |

### The life of a message

```mermaid
sequenceDiagram
    participant Producer
    participant Broker
    participant Disk
    participant Consumer

    Consumer->>Broker: Fetch from offset 0 (wait if empty)
    Producer->>Broker: Produce (topic, key, value)
    Broker->>Broker: Pick the partition from the key
    Broker->>Disk: Append to the partition's log
    Broker-->>Producer: Partition and offset
    Broker-->>Consumer: The new message
    Consumer->>Consumer: Print it
    Consumer->>Broker: Commit offset 1
    Broker->>Disk: Append to __offsets.log
```

The consumer commits **after** processing. If it crashes in between, it sees the message again instead of losing it. This is called *at-least-once* delivery.

### Storage

Each partition is one file, and messages are only ever added to the end:

```text
data/
  __offsets.log
  orders/
    0.log
    1.log
    2.log
```

A message on disk looks like this, with numbers stored big-endian:

```text
| length (4) | checksum (4) | key length (4) | key | value |
```

A message's offset is its position in the file (0, 1, 2 and so on), so it isn't stored. The broker keeps an index of byte positions in memory and rebuilds it at startup.

### Network protocol

Requests and responses are length-prefixed frames, because TCP delivers a stream of bytes rather than separate messages. There are four request types: **Produce**, **Fetch**, **Commit** and **GetOffset**. A bad request gets an error status back without affecting other clients.

### Concurrency

- Each partition has its own mutex, so writes to different partitions don't block each other.
- A condition variable wakes waiting consumers when a message arrives.
- No thread ever holds two locks at once, which rules out deadlock between them.

### Design choices

| Chosen | Instead of | The cost |
|---|---|---|
| A small protocol of its own | The Kafka protocol | Kafka tools can't connect |
| One thread per connection | An event loop | Won't scale to thousands of clients |
| One file per partition | Rolling segments | Old messages are never deleted |
| Index held in memory | An index file | Startup slows as files grow |
| Letting the system flush writes | `fsync` on every write | A power cut can lose recent messages |

The full formats and rules are in [docs/DESIGN.md](docs/DESIGN.md).

## Guarantees and limits

- A message the broker has acknowledged survives the broker process being killed. It may **not** survive a power cut.
- Delivery is at least once: messages can repeat after a crash but aren't skipped.
- At startup, an unfinished last message is removed. Damage found elsewhere stops the broker rather than deleting data, with [one known exception](docs/DESIGN.md#7-log).
- There is no replication, authentication or encryption. The broker listens on `127.0.0.1` only.
- Run one broker per data folder, and one consumer per partition in each group. Neither rule is enforced.

## Testing

```bash
ctest --preset debug
```

The tests also run under AddressSanitizer with UndefinedBehaviorSanitizer (`asan`) and under ThreadSanitizer (`tsan`). To use one, replace `debug` with its name in the configure, build and test commands:

```bash
cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan
```

A separate script kills the broker 20 times while a producer is sending, then checks that every acknowledged message is still there (needs Python 3):

```bash
python3 scripts/crash_test.py
```

## Performance

About **134,000 messages per second** in a release build on an Apple M4 Max, with 8 producers on the same machine, 3 partitions and messages of a few bytes each. Writes are not forced to disk.

```bash
cmake --preset release && cmake --build --preset release
./build/release/mk_tests --gtest_filter='Concurrency.Eight*Producers*'
```
