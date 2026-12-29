# mini-kafka

A small message broker in C++20, built to learn crash-safe storage, binary formats, sockets, threads and locking. Producers send messages over TCP, the broker saves them in append-only files, and consumers read them back in order. It does not speak the real Kafka protocol.

The behaviour and formats are in [docs/DESIGN.md](docs/DESIGN.md), and the build order in [docs/PLAN.md](docs/PLAN.md).

## Build and test

Needs macOS with the Xcode command line tools, CMake 3.24 or later and Ninja.

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

Other presets: `asan` (address and undefined behaviour), `tsan` (threads) and `release` (optimised).

## Run it

In three terminals:

```bash
./build/debug/mk-broker --port 9000 --data ./data --partitions 3
./build/debug/mk-consume --topic orders --partition 2 --group kitchen
./build/debug/mk-produce --topic orders --key customer-42 --value "2 pizzas"
```

Messages with the key `customer-42` go to partition 2. `mk-produce --topic orders --stdin` sends one message per line, spread over the partitions.

Run only one broker per data folder.

## How it fits together

```mermaid
flowchart TD
    P[mk-produce] -->|TCP| S
    C[mk-consume] -->|TCP| S
    subgraph Broker process
        S[Server: one thread per connection] --> H[Request handlers]
        H --> T[TopicManager]
        H --> O[OffsetStore]
        T --> PA[Partition: lock and waiting readers]
        PA --> L1[Log]
        O --> L2[Log]
    end
    L1 --> F1[(One file per partition)]
    L2 --> F2[(__offsets.log)]
```

## What it guarantees

- An acknowledged message survives the broker being killed. A power cut may lose recent messages, because writes are not forced to disk.
- Delivery is at least once: a consumer may see a message again after a crash, but doesn't skip one.
- A half-written message at the end of a log is cut off at startup. Damage elsewhere stops the broker. One exception is described under "Known limit" in section 7 of the design.

To check the first point, this kills the broker 20 times while a producer is sending:

```bash
python3 scripts/crash_test.py
```

## Measured speed

About 134,000 messages per second on an Apple M4 Max, in a release build: 8 producers on the same machine, 3 partitions, messages of a few bytes each. Measure it yourself:

```bash
cmake --preset release && cmake --build --preset release
./build/release/mk_tests --gtest_filter='Concurrency.Eight*Producers*'
```

## What I learned

<!-- To write in your own words. -->
