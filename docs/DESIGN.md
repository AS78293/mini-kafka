# Mini-Kafka design

Mini-Kafka is a small message broker in C++20. Producers send messages to it over TCP, it saves them in append-only files, and consumers read them back in order.

This file says **what** to build and how it behaves. `PLAN.md` says in what order. If code and this file disagree, fix one of them before moving on.

## 1. Goals

- Learn crash-safe storage, binary formats, sockets, threads and locking by building them.
- Reuse CS246 ideas: RAII, move semantics, inheritance, factories, exception safety, low coupling.
- Stay small: about 16 hours of work, with a test for every requirement.

**Not included:** the real Kafka protocol, replication, consumer group rebalancing, deleting old messages, batching, compression, authentication, event loops. Do not add these without changing this file first.

## 2. Vocabulary

| Term | Meaning |
|---|---|
| Broker | The server program. It stores messages and answers requests. |
| Topic | A named category of messages, such as `orders`. |
| Partition | One ordered list of messages. A topic has one or more. |
| Log | The append-only file behind one partition. |
| Offset | A message's position in its partition, starting at 0. |
| End offset | The offset the next message will get. An empty partition has end offset 0. |
| Consumer group | A name under which consumers save their progress. |
| Committed offset | The next offset a group should read from a partition. |

## 3. Requirements

| ID | The broker must | Test that proves it |
|---|---|---|
| R1 | Append a message and return its partition and offset | 1,000 sends give offsets with no gaps in each partition |
| R2 | Send messages with the same key to the same partition | Same key, same partition, including after a restart |
| R3 | Return messages in order from any offset | In a log of 1,000 messages, read from 0, 500 and 999 and compare |
| R4 | Hold a read at the end of a partition until a message arrives or time runs out | A waiting read returns soon after a send, and returns empty at the timeout |
| R5 | Remember how far each group has read | Restart broker and consumer; reading resumes at the committed offset |
| R6 | Recover from a crash | Cut a log at every byte length; each reopen keeps every complete message and drops the partial one |
| R7 | Serve several clients at once | 8 producers send 10,000 messages each; all 80,000 are there exactly once |
| R8 | Survive bad input | Oversized, truncated and unknown requests fail while other clients keep working |

Quality targets:

- **Durability:** no acknowledged message is lost when the broker process is killed. A power cut may lose recent messages, because writes are not forced to disk.
- **Safety:** all tests pass under AddressSanitizer with UBSan, and separately under ThreadSanitizer.
- **Speed:** aim for 10,000 small messages per second. This is a goal, not a blocker.
- **Delivery:** at least once. A crash may repeat a message but must not skip one.

## 4. Architecture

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

Calls only go downward. `Log` knows nothing about topics, threads or sockets.

| Class | Job | Owns |
|---|---|---|
| `FileDescriptor` | Closes a file or socket exactly once. Move-only. | An `int` |
| `ByteWriter`, `ByteReader` | Encode and decode integers and byte strings. The reader checks bounds. | A buffer, or a view of one |
| `Log` | Append, read by offset, recover. Not thread-safe. | One file and its in-memory index |
| `Partition` | Makes a `Log` safe to share and lets readers wait | A `Log`, a mutex, a condition variable |
| `TopicManager` | Creates, finds and loads topics; picks partitions | All `Partition` objects |
| `OffsetStore` | Saves and looks up committed offsets. Thread-safe. | A `Log`, a map, a mutex |
| `RequestHandler` | Base class; one subclass per request type | Nothing; borrows the broker's objects |
| `Server` | Accepts connections and runs one thread for each | The listening socket and the threads |
| `Client` | Sends requests; used by the commands and the tests | One socket |

Never remove a topic while the broker runs. That keeps references to a `Partition` valid for the life of the broker.

### Folder layout

```text
mini-kafka/
  CMakeLists.txt
  CMakePresets.json
  docs/       DESIGN.md, PLAN.md
  src/
    common/   file_descriptor, bytes, crc32
    storage/  message, log
    broker/   partition, topic_manager, offset_store
    net/      socket, frame, server
    protocol/ protocol types, request handlers
    client/   client
  apps/       broker_main.cc, produce_main.cc, consume_main.cc
  scripts/    crash_test.py
  tests/
```

## 5. Encoding rules

These apply to both files and the network.

- Integers are unsigned and big-endian: `u8`, `u16`, `u32`, `u64`.
- `string` is a `u16` length, then that many bytes. Used for names and error text.
- `bytes` is a `u32` length, then that many bytes. Used for keys and values. They may contain any byte, including zero.
- Write each field separately. Never copy a C++ struct directly to a file or socket, because padding and byte order vary.

| Limit | Value |
|---|---|
| Key plus value | 1 MiB (1,048,576 bytes) |
| Frame, not counting its 4-byte length | 2 MiB |
| Topic name | 1 to 100 characters from `a-z 0-9 . _ -`, starting with a letter or digit |
| Group name | 1 to 100 bytes |
| Fetch wait | 30,000 ms; larger values are lowered to this |
| Messages per fetch | 1,000; larger values are lowered to this |

Topic names become folder names. The name rule blocks paths such as `../x`, and lowercase only avoids `Orders` and `orders` colliding on a Mac.

## 6. Message on disk

| Field | Type | Notes |
|---|---|---|
| `length` | `u32` | Bytes after the checksum: 4 + key size + value size |
| `checksum` | `u32` | CRC-32 of the `length` field and everything after the checksum |
| `key_length` | `u32` | 0 means no key |
| `key` | raw bytes | |
| `value` | raw bytes | Size is `length` - 4 - `key_length` |

The offset is not stored. The first message in a file is offset 0, the second is 1, and so on.

CRC-32 is the common reflected version: polynomial `0xEDB88320`, start value and final XOR `0xFFFFFFFF`. The checksum of the text `123456789` must be `0xCBF43926`.

Check your encoder against this example, key `k1` and value `hello`:

```text
00 00 00 0b  52 c1 3d 18  00 00 00 02  6b 31  68 65 6c 6c 6f
length 11    checksum     key length   k1     hello
```

## 7. Log

```cpp
class Log {
 public:
  explicit Log(const std::filesystem::path& path);        // opens, creates and recovers
  std::uint64_t append(std::string_view key, std::string_view value);
  Message read(std::uint64_t offset) const;               // throws if offset >= endOffset()
  std::uint64_t endOffset() const;
};
```

The index is a `std::vector<std::uint64_t>` holding the byte position of each message. It lives in memory only.

**Append:** encode the whole message into one buffer, then write it at the end of the file, looping because a write can be partial and retrying on `EINTR`. Add to the index only after the full write succeeds. If a write fails, cut the file back to its old length and throw. If the cut also fails, refuse all later appends.

**Recovery** runs in the constructor. Scan from byte 0 and check each message:

| What the scan finds | Action |
|---|---|
| A complete message with a correct checksum | Add it to the index and continue |
| Fewer than 8 bytes left, or a message that runs past the end of the file | Cut the file at the start of that message |
| A bad checksum on the last message in the file | Cut the file at the start of that message |
| A bad checksum with more data after it | Throw. This is damage, not a crash, and cutting would delete good messages |
| An impossible length (under 4 or over the limit), or a key length that doesn't fit | Throw, for the same reason |

Check `length` against the limit before allocating memory for it.

**Known limit:** `length` has no checksum of its own. If disk damage or an outside edit makes a middle message's `length` run past the end of the file, but stay within the limit, it looks like an unfinished last message. Recovery then cuts that message **and every message after it**. A killed broker can't cause this, so we accept it rather than change the format.

## 8. Partitions and topics

`Partition` holds one mutex for every `Log` call, including reads. This is simple and correct; letting reads run in parallel is a later improvement.

**Waiting reads:** if the requested offset equals the end offset, wait on the condition variable with a deadline. The wait condition is "end offset is greater than the requested offset, or the broker is stopping". An append notifies all waiting readers. Always wait with a condition, because threads can wake for no reason.

**Choosing a partition:** with a key, use 64-bit FNV-1a of the key modulo the partition count. Without one, take turns using an atomic counter. Don't use `std::hash`, because its result can change between builds.

FNV-1a starts at `14695981039346656037`. For each byte, XOR it in, then multiply by `1099511628211`. Checks: `a` hashes to `0xaf63dc4c8601ec8c`. With 3 partitions, `customer-42` goes to 2 and `customer-7` goes to 0.

**Files:**

```text
data/
  __offsets.log
  orders/
    0.log
    1.log
    2.log
```

A topic is created by the first message sent to it, with the broker's configured partition count (default 3). Its files are created in a folder named `.tmp-<topic>`, which is then renamed, so a crash can't leave a topic with missing partitions. At startup, delete `.tmp-` folders and load the rest. An existing topic keeps the partition count it has on disk, because changing it would move keys.

## 9. Committed offsets

`OffsetStore` keeps a map from (group, topic, partition) to the next offset to read. Each commit appends to `__offsets.log` first, then updates the map.

It uses the same `Log` class. The message key is group (`string`), topic (`string`), partition (`u32`). The value is the next offset (`u64`). At startup it replays the log, and the last value for each key wins.

A consumer that has processed offsets 0 to 4 commits 5. It commits after processing, never before.

## 10. Network protocol

Every request and response is a **frame**: a `u32` length, then that many bytes. TCP delivers a stream, not messages, so always loop until the whole frame has been read or written.

A request is a type (`u8`) and a body. A response is a status (`u8`) and a body. Requests on one connection are answered one at a time, in order.

| Type | Request body | Body when status is OK |
|---|---|---|
| 1 Produce | topic `string`, key `bytes`, value `bytes` | partition `u32`, offset `u64` |
| 2 Fetch | topic `string`, partition `u32`, offset `u64`, max messages `u32`, wait ms `u32` | end offset `u64`, count `u32`, then for each message: offset `u64`, key `bytes`, value `bytes` |
| 3 Commit | group `string`, topic `string`, partition `u32`, next offset `u64` | empty |
| 4 GetOffset | group `string`, topic `string`, partition `u32` | next offset `u64`, or 0 if never committed |

| Status | Meaning |
|---|---|
| 0 OK | Success |
| 1 BAD_REQUEST | Body can't be decoded, has extra bytes, or breaks a naming rule |
| 2 UNKNOWN_TYPE | No such request type |
| 3 UNKNOWN_TOPIC_OR_PARTITION | Not found. Only Produce creates topics |
| 4 OFFSET_OUT_OF_RANGE | Fetch or Commit offset is past the end offset |
| 5 TOO_LARGE | Message or frame over its limit |
| 6 INTERNAL_ERROR | For example, the disk is full |

The body of every error response is one `string` that explains it.

- **Fetch size:** stop adding messages before keys plus values pass 1 MiB, but always include at least one if available. A fetch that times out returns OK with a count of 0. A max messages of 0 is BAD_REQUEST.
- **Bad frame length** (0 or over 2 MiB): send an error, then close, because the next frame can't be found.
- **Bad body in a valid frame:** send an error and keep the connection open.
- **Client disconnects mid-frame:** close quietly. This isn't a broker error.

Check your code against this example, sending `k1` / `hello` to a new `orders` topic with 3 partitions:

```text
Request:   00 00 00 18  01  00 06 6f 72 64 65 72 73  00 00 00 02 6b 31  00 00 00 05 68 65 6c 6c 6f
Response:  00 00 00 0d  00  00 00 00 02  00 00 00 00 00 00 00 00      (partition 2, offset 0)
```

## 11. Server and threads

- One thread accepts connections. Each connection gets its own thread.
- Listen on `127.0.0.1` only, since there is no authentication. The default port is 9000; port 0 asks the system for a free one, which tests should use.
- Ignore `SIGPIPE` at startup. Otherwise, writing to a client that disconnected kills the whole broker.
- Join finished connection threads as you go, so they don't pile up.

**Stopping (needed by tests):** set a stopping flag, wake all waiting reads, shut down every client socket, then join every thread. The accept loop uses `poll` with a 200 ms timeout so it notices the flag; closing a listening socket from another thread is not a reliable way to wake it.

Pressing Ctrl-C can simply end the process. Recovery already handles a sudden stop.

**Locking rule:** never hold two locks at once. Read what you need, release, then take the next.

## 12. Errors

- Inside the broker, use exceptions for disk failures, damaged files and invalid requests.
- The connection loop catches them and turns them into a status code. One bad request must never end the broker.
- Destructors never throw.
- A damaged log at startup stops the broker with a message that names the file and byte position.

## 13. Commands

```text
mk-broker   --port 9000 --data ./data --partitions 3
mk-produce  --topic orders [--key customer-42] --value "2 pizzas"
mk-produce  --topic orders --stdin             (one message per line, no key)
mk-consume  --topic orders --partition 0 --group kitchen
```

`mk-produce` and `mk-consume` also take `--port` (default 9000). `mk-consume` prints one line per message: offset, key and value, separated by tabs.

`mk-produce` prints the partition and offset. `mk-consume` asks for its committed offset, then loops: fetch, print, commit. If the topic doesn't exist yet, it retries every second. Only one consumer should read a given partition in a group; the broker doesn't enforce this.

## 14. Main tradeoffs

| Chosen | Instead of | Cost |
|---|---|---|
| A small protocol of our own | The real Kafka protocol | Kafka tools can't connect |
| One thread per connection | An event loop | Doesn't scale to thousands of clients |
| One file per partition | Rolling segments | Old messages are never deleted |
| Index in memory | An index file | Startup slows as files grow |
| Broker picks the partition | Client picks, as in Kafka | Less like real Kafka |
| Consumer names its partition | Automatic rebalancing | You start one consumer per partition by hand |
| System flushes writes | `fsync` on every write | A power cut can lose recent messages |
