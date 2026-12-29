#!/usr/bin/env python3
"""Kill the broker while a producer is sending, restart it, and check that every
acknowledged message is still there.

Usage: python3 scripts/crash_test.py [--build build/debug] [--rounds 20]
"""
import argparse
import pathlib
import random
import subprocess
import sys
import tempfile
import threading
import time


def start_broker(build, data):
    broker = subprocess.Popen(
        [build / "mk-broker", "--port", "0", "--data", data],
        stdout=subprocess.PIPE, text=True)
    line = broker.stdout.readline()
    if not line.startswith("listening on"):
        sys.exit("the broker did not start")
    return broker, line.rsplit(":", 1)[1].strip()


def feed(producer, round_number):
    """Sends numbered lines until the producer goes away."""
    try:
        for i in range(10_000_000):
            producer.stdin.write(f"r{round_number}-{i}\n")
        producer.stdin.close()
    except (BrokenPipeError, ValueError, OSError):
        pass


def read_partition(build, port, topic, partition, group, last_offset):
    """Returns {offset: value} for offsets 0 to last_offset."""
    consumer = subprocess.Popen(
        [build / "mk-consume", "--port", port, "--topic", topic,
         "--partition", str(partition), "--group", group],
        stdout=subprocess.PIPE, text=True)
    # A missing message would leave the consumer waiting, so set a time limit.
    timer = threading.Timer(20, consumer.kill)
    timer.start()
    values = {}
    for line in consumer.stdout:
        offset, _key, value = line.rstrip("\n").split("\t")
        values[int(offset)] = value
        if int(offset) >= last_offset:
            break
    timer.cancel()
    consumer.kill()
    consumer.wait()
    return values


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--build", default="build/debug", type=pathlib.Path)
    parser.add_argument("--rounds", default=20, type=int)
    args = parser.parse_args()
    build = args.build.resolve()

    acked = {}  # (partition, offset) -> value
    with tempfile.TemporaryDirectory() as data:
        for round_number in range(args.rounds):
            broker, port = start_broker(build, data)
            producer = subprocess.Popen(
                [build / "mk-produce", "--port", port, "--topic", "orders",
                 "--stdin"],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=subprocess.DEVNULL, text=True)
            threading.Thread(target=feed, args=(producer, round_number),
                             daemon=True).start()
            timer = threading.Timer(random.uniform(0.05, 0.5), broker.kill)
            timer.start()  # kill() sends SIGKILL, the same as kill -9

            # The nth reply acknowledges the nth line sent.
            count = 0
            for line in producer.stdout:
                if not line.endswith("\n"):
                    break
                _, partition, _, offset = line.split()
                place = (int(partition), int(offset))
                if place in acked:
                    sys.exit(f"FAIL: {place} was given out twice")
                acked[place] = f"r{round_number}-{count}"
                count += 1
            timer.join()
            broker.wait()
            producer.wait()

            broker, port = start_broker(build, data)
            try:
                for partition in sorted({p for p, _ in acked}):
                    wanted = {o: v for (p, o), v in acked.items()
                              if p == partition}
                    got = read_partition(build, port, "orders", partition,
                                         f"check-{round_number}", max(wanted))
                    lost = [o for o, v in wanted.items() if got.get(o) != v]
                    if lost:
                        sys.exit(f"FAIL: partition {partition} lost offsets "
                                 f"{lost[:10]}")
            finally:
                broker.kill()
                broker.wait()
            print(f"round {round_number + 1:2}: {count:5} acknowledged before "
                  f"the kill, {len(acked):6} checked", flush=True)
    print(f"PASS: no acknowledged message was lost in {args.rounds} rounds")


if __name__ == "__main__":
    main()
