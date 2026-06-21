# Mini Multithreaded Web Crawler (C++17)

A small, breadth-first, multithreaded web crawler written in modern C++.
Built to demonstrate core concurrency primitives without the ceremony of
a larger codebase — the whole crawler is ~190 lines across two files.

## What it demonstrates

- **Thread pool** — a fixed number of `std::thread` workers pull work from
  a shared queue (producer/consumer pattern).
- **Thread-safe blocking queue** — `std::mutex` + `std::condition_variable`
  in `ThreadSafeQueue<T>`; `pop()` blocks until work is available or the
  crawl is finished.
- **Safe shared state** — a `std::mutex`-protected `unordered_set` dedupes
  URLs so the same page is never crawled twice, even with multiple threads
  discovering it concurrently.
- **Lock-free termination detection** — a single `std::atomic<int>`
  in-flight counter tracks how many tasks are queued or being processed;
  when it hits zero, every worker is woken up and exits cleanly. No
  thread ever needs to guess whether the crawl is "done."
- **HTTP via libcurl**, with basic HTML link extraction via `std::regex`
  and root-relative URL resolution.

## Build

Requires `g++` (C++17) and libcurl dev headers.

```bash
sudo apt-get install -y libcurl4-openssl-dev
make
```

## Run

```bash
bin/mini_crawler <start-url> [maxDepth=1] [threads=4]
```

Example:

```bash
bin/mini_crawler https://example.com 1 4
```

Output:
```
[depth 0] https://example.com
Crawl complete.
```

Crawling something with real outbound links (depth 1, 4 worker threads)
fans out and prints every discovered link as soon as a worker finds it —
interleaved across threads, which is itself a nice live demonstration of
the thread pool actually running concurrently.

## Project layout

```
include/ThreadSafeQueue.h   generic blocking thread-safe queue
src/main.cpp                fetch, link extraction, thread pool, main()
Makefile
```

## Design notes

- `inFlight_` is incremented *before* a task is pushed onto the queue, and
  decremented only *after* all of that task's child links have themselves
  been enqueued. This ordering is what makes the "are we done yet?" check
  race-free — the counter can never hit zero while there's still
  about-to-be-queued work.
- Link resolution intentionally only handles absolute (`http(s)://`) and
  root-relative (`/path`) links, skipping page-relative paths,
  `mailto:`/`javascript:`/fragment-only links, to keep the parser a few
  lines of regex instead of a full RFC 3986 resolver.
- Each fetch has a 10s timeout so a single slow/hanging server can't stall
  a worker thread (and therefore the whole pool) indefinitely.

## A note on safe usage

Always pass explicit `maxDepth` and `threads` arguments rather than
relying on defaults when pointing this at a real site — depth 2+ on a
link-heavy homepage can fan out to hundreds of requests very quickly.
Start with `maxDepth=1` on a small page to see expected behavior first.
