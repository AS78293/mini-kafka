    # Mini-Kafka build plan

Build in the order below. Each phase ends with passing tests and a commit. `DESIGN.md` has the exact formats and rules. Hours are estimates and add up to 16.

## Instructions for the coding assistant

Aahan is building this to learn. They know C++ from CS246 and are new to sockets, threads and binary formats.

1. Read `DESIGN.md` and this file first. Work on **one phase at a time**, starting at the first unticked box.
2. Before each phase, explain its new ideas briefly with a small example, and say which files will change.
3. **Aahan writes the core code** listed in each phase. Give a class outline and hints, then review what they write. Write it for them only when asked.
4. **You may write** CMake files, argument parsing, test scaffolding and repetitive code.
5. When reviewing, point to the problem and why it matters before giving a fix.
6. Follow the formats in `DESIGN.md` exactly. If something there looks wrong or unclear, stop and ask.
7. Do not add features outside the current phase, or anything on the "Not included" list.
8. A phase is done only when its tests pass in all three builds. Run them, show the result, tick the boxes, then suggest a commit message.
9. Never weaken or delete a test to make it pass.

## Overview

| Phase | Hours | Result | Requirements |
|---|---|---|---|
| **Day 1** | | | |
| 0. Setup | 1 | An empty project that builds and tests | |
| 1. Bytes and messages | 1.5 | Messages turn into bytes and back | |
| 2. Log | 2 | Messages are saved to a file and read by offset | R3 (log only) |
| 3. Recovery | 1.5 | The log survives crashes | R6 |
| 4. Sockets and frames | 2 | Two programs exchange whole messages | |
| **Day 2** | | | |
| 5. Broker | 2.5 | Send and fetch over TCP, one client at a time | R1, R2, R3, R8 |
| 6. Threads | 1.5 | Many clients at once | R7 |
| 7. Waiting reads | 1 | Consumers wait for new messages | R4 |
| 8. Committed offsets | 1 | Consumers resume where they stopped | R5 |
| 9. Commands and demo | 2 | A working demo and README | Durability, speed |

## Phase 0: Setup

**New ideas:** CMake targets, sanitizers.

- [x] Install tools: `xcode-select --install`, then `brew install cmake ninja`
- [x] Create a Git repository with the folder layout from `DESIGN.md`, and put both documents in `docs/`
- [x] Add a `.gitignore` for `build/` and `data/`
- [x] Set up CMake: C++20, warnings `-Wall -Wextra -Wpedantic`, one library for `src/`, one test program
- [x] Get GoogleTest through `FetchContent`, pinned to a release tag
- [x] Add three presets: `debug`, `asan` (address and undefined) and `tsan` (thread). The last two can't be combined in one build
- [x] Write one trivial test

**Done when** this works for `debug`, `asan` and `tsan`:

```text
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

## Phase 1: Bytes and messages

**New ideas:** big-endian integers, checksums, bounds checking. **Design:** sections 5 and 6.

**Aahan writes:** `ByteWriter`, `ByteReader`, `crc32`, `encodeMessage`, `decodeMessage`.

- [x] Write and read `u8`, `u16`, `u32`, `u64`, `string` and `bytes`
- [x] Make `ByteReader` throw instead of reading past the end
- [x] Compute CRC-32
- [x] Encode and decode a message

**Tests**

- [x] CRC-32 of `123456789` is `0xCBF43926`
- [x] The `k1` / `hello` message matches the bytes in `DESIGN.md`
- [x] Empty key, empty value, and values containing zero bytes survive a round trip
- [x] Changing any single byte of an encoded message is detected
- [x] Reading from every truncated length throws

**Check yourself:** why is the length included in the checksum?

## Phase 2: Log

**New ideas:** file descriptors, `open`, `pread`, `pwrite`, partial writes. **CS246 ideas:** RAII, Rule of Five, exception safety. **Design:** section 7.

**Aahan writes:** `FileDescriptor`, `Log::append`, `Log::read`.

- [x] Write the move-only `FileDescriptor`
- [x] Write helpers that loop until all bytes are read or written, and retry on `EINTR`
- [x] Append messages and keep each byte position in the index
- [x] Read a message by offset
- [x] Cut the file back if a write fails

**Tests**

- [x] Moving a `FileDescriptor` leaves the old one empty, and the file closes once
- [x] Append 1,000 messages, then read from 0, 500 and 999
- [x] Reading at the end offset throws
- [x] A message over 1 MiB is refused and the log is unchanged

**Check yourself:** why is the index updated only after the write succeeds?

## Phase 3: Recovery

**New ideas:** torn writes, testing failures on purpose. **Design:** the recovery table in section 7.

**Aahan writes:** the recovery scan.

- [ ] Scan the file when a `Log` opens and rebuild the index
- [ ] Cut off a half-written last message
- [ ] Refuse to open a file damaged in the middle, naming the file and position

**Tests**

- [ ] Close and reopen: same messages, same end offset
- [ ] **R6:** write 5 small messages, then for every length from 0 to the full size, cut a copy there and reopen it
- [ ] After each cut, a new append gets the right offset and can be read
- [ ] Changing a byte in the value of a middle message makes opening fail
- [ ] A huge fake length doesn't cause a huge allocation

**Check yourself:** why cut a bad last message but refuse a bad middle one?

## Phase 4: Sockets and frames

**Read first, about 75 minutes and not counted in the hours:** Beej's guide, [system calls](https://beej.us/guide/bgnet/html/split/system-calls-or-bust.html) from `socket` through `recv`, and the [client and server example](https://beej.us/guide/bgnet/html/split/client-server-background.html). Skip UDP and `fork`.

**New ideas:** `socket`, `bind`, `listen`, `accept`, `connect`, and TCP as a stream. **Design:** sections 10 and 11.

**Aahan writes:** `readFrame`, `writeFrame`, and the listen and connect code.

- [ ] Reuse `FileDescriptor` for sockets
- [ ] Listen on `127.0.0.1`, with port 0 support that reports the chosen port
- [ ] Send and receive whole frames
- [ ] Check the length limit before allocating
- [ ] Ignore `SIGPIPE`
- [ ] Write a temporary echo server that handles one client

**Tests**

- [ ] A 1 MiB frame echoes back intact
- [ ] A frame sent one byte at a time still arrives whole
- [ ] Two frames sent in one write arrive as two frames
- [ ] Closing the connection mid-frame is reported, with no crash or hang

**Check yourself:** why can't one `recv` call be treated as one message?

## Phase 5: Broker

The largest phase. Commit after each of its three parts. **CS246 ideas:** inheritance, factories, ownership. **Design:** sections 8, 10 and 12.

**Aahan writes:** `TopicManager`, partition choice, `ProduceHandler`, `FetchHandler`.

**Part A: topics**

- [ ] Write `Partition` as a thin wrapper around `Log`, with no lock yet
- [ ] Check topic names
- [ ] Create topics through a temporary folder and a rename, and load them at startup
- [ ] Pick partitions with FNV-1a, or in turn when there is no key

**Part B: requests**

- [ ] Write the `RequestHandler` base class and a factory that picks one by type
- [ ] Write Produce and Fetch. Fetch ignores the wait time for now
- [ ] Turn exceptions into status codes in the connection loop

**Part C: client**

- [ ] Replace the echo server with the real server, still one client at a time
- [ ] Write `Client` with `produce` and `fetch`

**Tests**

- [ ] The hash checks in section 8 pass
- [ ] The example request in section 10 gives exactly the example response
- [ ] **R1:** 1,000 sends give offsets with no gaps in each partition
- [ ] **R2:** the same key goes to the same partition, also after a restart with a different `--partitions`
- [ ] **R3:** fetching over TCP returns messages in order from any offset
- [ ] **R8:** unknown type, cut-off body, extra bytes, oversized frame and bad topic names such as `../x` all fail safely, and a new client still works

**Check yourself:** what would go wrong if two clients appended to one partition right now?

## Phase 6: Threads

**New ideas:** threads, data races, mutexes, `std::lock_guard`, ThreadSanitizer. **Design:** sections 8 and 11.

**Aahan writes:** the locking in `Partition` and `TopicManager`, and the thread per connection.

- [ ] Start with one thread per connection and **no locks**. Run the R7 test in the `tsan` build and read the race report
- [ ] Add a mutex to `Partition`
- [ ] Add a mutex to `TopicManager`, so two clients creating the same topic get one topic
- [ ] Write a clean `Server::stop()` that joins every thread
- [ ] Join finished connection threads while running

**Tests**

- [ ] **R7:** 8 producers send 10,000 messages each, and all 80,000 are there exactly once
- [ ] Eight clients create the same topic at once
- [ ] **R8 again:** one client sends bad data while another keeps working
- [ ] `stop()` returns while idle clients are connected
- [ ] No ThreadSanitizer warnings

**Check yourself:** why must the end offset be read under the same lock as the append?

## Phase 7: Waiting reads

**New ideas:** condition variables, false wakeups, deadlines. **Design:** "Waiting reads" in section 8.

**Aahan writes:** the wait in `Partition`.

- [ ] Wait until there is data, the deadline passes, or the broker stops
- [ ] Notify waiting readers after each append
- [ ] Make `stop()` wake all waiting readers

**Tests**

- [ ] **R4:** a waiting fetch returns within 200 ms of a send
- [ ] **R4:** a fetch with a 300 ms wait and no messages returns empty after about 300 ms
- [ ] Several readers waiting on one partition all wake
- [ ] `stop()` returns quickly while a fetch waits with a 30-second limit

**Check yourself:** why wait with a condition instead of just waiting for the notification?

## Phase 8: Committed offsets

**New ideas:** rebuilding state from a log, at-least-once delivery. **Design:** section 9.

**Aahan writes:** `OffsetStore`.

- [ ] Save commits to `__offsets.log` and replay them at startup
- [ ] Add the Commit and GetOffset handlers and client methods

**Tests**

- [ ] **R5:** commit 5, restart the broker, and the next fetch starts at 5
- [ ] Two groups on one topic don't affect each other
- [ ] A group that never committed gets 0
- [ ] Committing past the end offset fails
- [ ] Processing a message and stopping before the commit gives the same message again

**Check yourself:** what would be lost if the consumer committed before processing?

## Phase 9: Commands and demo

**New ideas:** end-to-end testing, measuring speed. **Design:** section 13.

- [ ] Write `mk-broker`, `mk-produce` and `mk-consume`
- [ ] Write a crash test script: send messages in a loop, record each acknowledged one, `kill -9` the broker, restart it, and check that every recorded message is there. Run it 20 times
- [ ] Time the R7 test in an optimised build and write down messages per second
- [ ] Check for leaks with `leaks --atExit -- <test program>`, since Apple's Clang doesn't include leak detection in its AddressSanitizer
- [ ] Write a README: what it is, how to run it, the diagram, what you learned, measured speed

**Demo:** run a producer and a consumer in two terminals. Kill the broker mid-stream, restart it, and restart the clients if they stopped. Show that no acknowledged message was lost.

## If time runs short

Cut in this order:

1. Waiting reads (phase 7). The consumer retries every 200 ms instead.
2. Several partitions. Use `--partitions 1`.
3. The speed measurement.

Keep the recovery and thread tests. Most of the learning is there.

## If there is a third day

Pick one: message batching with a before-and-after speed comparison, or an event loop using `kqueue`. Update `DESIGN.md` first.
