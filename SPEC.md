# lob-engine — Specification (frozen)

A C++20 limit order book and matching engine for one instrument, with a deterministic replay
harness, a correctness-first test suite, and an honest, measured performance report.

**The rule that overrides everything else:** an optimisation only counts once it passes the full
correctness suite (unit tests, differential tests against the reference engine, invariants and
sanitizers). A benchmark number from an implementation that fails any of these is never reported.

---

## 0. Goals and non-goals

**Goals**
- A matching engine with price-time priority: limit and market orders, cancel, modify,
  partial fills, many price levels, order-ID lookup and trade reports.
- Correctness evidence: a reference implementation, randomised differential testing,
  executable invariants, sanitizers, and deterministic replay with output hashes.
- Performance evidence: throughput and p50/p99/p99.9 latency, before and after each
  optimisation, measured with a documented method, including the optimisations that were dropped.

**Non-goals (do not build)**
- More than one instrument, auctions, halts, or any session state other than continuous trading.
- Order types beyond limit and market (no IOC, FOK, iceberg, stop or pegged orders).
- Self-trade prevention.
- A configurable venue-rules framework: one documented policy only.
- A frontend, a network or exchange gateway, FIX, kernel bypass, FPGA, or any persistence layer.
- ITCH parsing before week 8 (it's a stretch goal; see Phase 9).

---

## 1. Environment and toolchain

| Item | Choice |
|---|---|
| Language | C++20 |
| Build | CMake ≥ 3.20, Ninja |
| Compilers | GCC ≥ 13 and Clang ≥ 17 (CI builds with both) |
| Tests | GoogleTest (via CMake `FetchContent`) |
| Latency histograms | HdrHistogram_c (via `FetchContent`) |
| Profiling | Linux `perf` (`perf stat`, `perf record`, `perf report`) |
| CI | GitHub Actions on `ubuntu-latest` |

**Where to run what.** You develop on Windows, so:
- **Write code and run tests in WSL2** (Ubuntu). Everything except the final benchmarks works there.
- **Run the final benchmarks and `perf` on native Linux**: a dual-boot Ubuntu install or a
  dedicated (not shared) Linux machine. WSL2 is a virtual machine. CPU pinning there is only
  approximate, and `perf` hardware counters are often unavailable, so WSL2 numbers must be
  labelled as such and never mixed with native results.
- **Never benchmark on GitHub Actions or shared cloud VMs.** They are too noisy and the hardware is unknown.

**Build types**
| Preset | Flags | Used for |
|---|---|---|
| `debug` | `-O0 -g`, `LOB_CHECK_INVARIANTS=1` | Development |
| `asan` | `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer`, invariants on | All test jobs |
| `tsan` | `-O1 -g -fsanitize=thread` | SPSC queue and two-thread tests only |
| `bench` | `-O3 -march=native -DNDEBUG`, invariants **off** | Timed runs only |

Full-book invariant checks walk the entire book after every event, so they are compiled out of `bench`.

---

## 2. Repository layout

```
lob-engine/
├── CMakeLists.txt, CMakePresets.json
├── SPEC.md                     # this file
├── include/lob/
│   ├── types.hpp               # OrderId, Price, Qty, Side, Seq
│   ├── commands.hpp            # NewLimit, NewMarket, Cancel, Modify
│   ├── events.hpp              # Accepted, Rejected, Trade, Cancelled, Expired, Modified
│   ├── storage_map.hpp         # V0 reference storage (std::map)
│   ├── storage_*.hpp           # optimised storage variants (one file per variant)
│   ├── matching_engine.hpp     # Component A, templated on the storage type
│   ├── snapshot.hpp            # canonical snapshot serializer and hash
│   └── invariants.hpp          # executable invariants
├── src/                        # .cpp files where needed
├── tests/
│   ├── unit/                   # hand-written scenarios with exact expected outputs
│   ├── differential/           # randomised reference-vs-optimised comparison
│   └── regressions/            # saved failing event streams (*.events), replayed forever
├── tools/
│   ├── gen_events.cpp          # synthetic feed generator
│   ├── replay.cpp              # replay harness and benchmark driver
│   └── dump_events.cpp         # prints a binary event file as text
├── results/                    # one folder per benchmark run: raw histograms, env.txt, cmd.txt
├── docs/
│   ├── REPORT.md               # final performance report (Phase 8)
│   └── architecture.md
└── .github/workflows/ci.yml
```

Every storage variant stays in the repository and stays selectable, so every row of the
report can be reproduced later.

---

## 3. Domain model

### 3.1 Types
| Type | Representation | Notes |
|---|---|---|
| `OrderId` | `uint64_t` | Supplied by the client; unique among live orders |
| `Price` | `int64_t` ticks | No floating-point prices anywhere |
| `Qty` | `int64_t` | Signed, so a negative value is detectable and rejected rather than wrapping |
| `Side` | `enum class Side : uint8_t { Buy, Sell }` | |
| `Seq` | `uint64_t` | Global event sequence number, assigned by the engine |

The engine is configured at start-up with a price band `[min_price, max_price]` in ticks.
Tick-indexed storage needs this, and it is also a validation rule.

### 3.2 Commands (input to Component A)
- `NewLimit{id, side, price, qty}`
- `NewMarket{id, side, qty}`
- `Cancel{id}`
- `Modify{id, new_price, new_qty}`, where `new_qty` is the new **remaining** quantity

### 3.3 Events (output of Component A)
- `Accepted{seq, id}`
- `Rejected{seq, id, reason}`
- `Trade{seq, maker_id, taker_id, price, qty}`
- `Cancelled{seq, id, cancelled_qty}`
- `Expired{seq, id, unfilled_qty}`: the unfilled remainder of a market order
- `Modified{seq, id, new_price, new_qty, kept_priority}`

Events are emitted in a deterministic order. Replaying the same commands must always
produce the same event stream byte for byte.

---

## 4. Matching policy (documented, not configurable)

This is **the policy this engine implements**. It is not a universal exchange rule, and real venues differ.

1. **Price-time priority.** A better price matches first. At the same price, the earlier
   order matches first (FIFO by arrival in the book).
2. **Trade price = the resting (maker) order's price.**
3. **Limit order:** matches against the opposite side while it crosses. Any remainder rests at
   its limit price, at the back of that level's queue.
4. **Market order:** matches against the opposite side until it is filled or the opposite side
   is empty. Any remainder **never rests**; it is reported as `Expired`. A market order arriving
   when the opposite side is already empty is `Accepted`, then immediately `Expired` for its full quantity.
5. **Modify:**
   | Change | Result | Priority |
   |---|---|---|
   | Same price, quantity decreased | Reduce in place | **Kept** |
   | Same price, quantity increased | Remove, then re-add at the back | **Lost** |
   | Price changed (any quantity) | Remove, then re-add as a new limit order at the new price; **it may match immediately** if it crosses | **Lost** |
   | Same price, same quantity | No-op, `Modified` with `kept_priority=true` | Kept |
6. **Cancel:** removes the order's whole remaining quantity.
7. **Self-trade:** allowed (no prevention). Documented as out of scope.

### 4.1 Rejections (each is a `Rejected` event with a reason; the book is unchanged)
| Reason | Condition |
|---|---|
| `DuplicateId` | A new order's ID equals that of a **live** order. IDs of finished orders may be reused; this is documented |
| `UnknownId` | Cancel or modify of an ID that is not live (never existed, already filled or cancelled) |
| `BadQty` | Quantity ≤ 0 on a new order, or `new_qty` ≤ 0 on a modify (use cancel instead) |
| `BadPrice` | Price outside `[min_price, max_price]` |

### 4.2 Quantity ledger
For each order: `accepted = filled + cancelled + expired + remaining`, where
- a modify that decreases quantity adds the difference to `cancelled`, and
- a modify that increases quantity adds the difference to `accepted`.

The test harness keeps this ledger independently of the engine and checks it (see 6.2).

---

## 5. Architecture

```
                 ┌──────────────────────┐
Commands ──────► │  MatchingEngine (A)  │ ──► Events (trades, acks, rejects)
                 └──────────┬───────────┘
                            │ uses
                 ┌──────────▼───────────┐       ┌───────────────────────────┐
                 │   OrderBookStorage   │ ◄──── │ ITCHReconstructor (B)     │
                 │   (several variants) │       │ stretch goal, Phase 9     │
                 └──────────┬───────────┘       └───────────────────────────┘
                            │
                 ┌──────────▼───────────┐
                 │  SnapshotSerializer  │ ──► canonical text and 64-bit hash
                 └──────────────────────┘
```

The two components **share the storage layer and never the matching logic**. Replaying
exchange-reported events (B) does not test your own matching algorithm (A), and the write-up says so.

### 5.1 Storage interface (the only operations the storage layer provides)
| Operation | Meaning | Used by |
|---|---|---|
| `add(order)` | Append to the back of its price level | A, B |
| `reduce(id, qty)` | Lower an order's remaining quantity; removes it if it reaches 0 | A (partial fills, size decreases), B (executions, partial cancels) |
| `remove(id)` | Remove an order entirely | A, B |
| `find(id)` | Look up a live order | A, B |
| `best(side)` | Best price level on a side, or none | A |
| `front(level)` | Oldest order at a level | A |
| `for_each_level(side, fn)` | Ordered iteration over levels, for snapshots | Snapshot only |

Modify is built from these primitives inside each component. The priority policy never
lives in the storage layer.

`MatchingEngine<Storage>` is a template, so every storage variant is benchmarked through the same engine code.

### 5.2 Canonical snapshot (designed in week 1)
The output is identical for identical book states, whichever storage variant produced it.

```
B <price> <aggregate_qty> | <id>:<remaining> <id>:<remaining> ...
...
A <price> <aggregate_qty> | <id>:<remaining> ...
```
- Bid levels first, highest price to lowest; then ask levels, lowest to highest.
- Within a level, order IDs in queue order (front first).
- No empty levels. Plain decimal integers, single spaces, `\n` line endings.
- **Snapshot hash:** 64-bit FNV-1a over the snapshot text.
- **Run hash:** FNV-1a over the serialized event stream plus the final snapshot.

---

## 6. Correctness

### 6.1 Unit tests (hand-written, exact expected events)
At least one test for each of these:
- Price priority (better price fills first, on both sides).
- FIFO at the same price.
- A partial fill of the aggressor; a partial fill of the maker; one aggressor sweeping several levels.
- A market order: full fill, partial fill then `Expired`, and an empty opposite side.
- Cancel: of a live order, of an unknown ID, and of an already-filled ID.
- Each row of the modify table, including a price change that crosses and trades immediately.
- Each rejection reason.
- Quantity conservation across a scripted mixed sequence.
- ID reuse after an order has finished.

### 6.2 Executable invariants (after every event, in non-bench builds)
1. The book is not crossed: best bid < best ask whenever both exist.
2. No resting order has a remaining quantity ≤ 0.
3. Every resting order appears exactly once, and the ID index matches the book exactly (both directions).
4. Each level's aggregate quantity equals the sum of its orders' remaining quantities.
5. No empty levels exist.
6. The ledger in 4.2 holds for every order seen so far.

### 6.3 Differential testing (core evidence)
- The generator produces seeded random command streams (all command types, including invalid ones).
- Each stream goes through the **reference** `MatchingEngine<StorageMap>` and through the
  **variant** under test. After every command, compare the emitted events exactly, and compare snapshots.
- In CI: 1,000,000 commands × several seeds per variant on every push. Locally before a
  report run: ≥ 100,000,000 commands per variant.
- **On any mismatch:** shrink the stream (delete commands while the failure persists), save it
  to `tests/regressions/<name>.events`, and add a test that replays it forever.

### 6.4 Sanitizers
- The `asan` preset (Address + UndefinedBehavior sanitizers) runs every unit and differential test in CI.
- The `tsan` preset runs separately, on the SPSC queue and the two-thread replay tests.

### 6.5 Determinism
- Replaying the same event file gives the same run hash, every run and on every compiler. CI checks
  this with a golden-hash test.

---

## 7. Replay harness and synthetic feed

### 7.1 Event file format
A binary file of fixed-size records: `{scheduled_ns, command}`. `dump_events` prints it as text
for debugging and for regression files.

### 7.2 Generator (`gen_events`)
Parameters: seed, number of events, price band, starting mid price, mid-price drift
(random walk), depth distribution around the mid, and the command mix.

The default mix is **cancel-heavy**, because real feeds are dominated by adds and cancels, not
trades. The default proportions are a documented assumption until measured from real data
(Phase 9), for example:

| Command | Default share |
|---|---|
| New limit (passive, non-crossing) | ~45% |
| Cancel | ~40% |
| Modify | ~10% |
| Aggressive limit or market | ~5% |

The report states the mix used. Never present synthetic results as real-market results.

### 7.3 Replay modes
| | Saturation | Paced |
|---|---|---|
| Feed | All events preloaded in memory, as fast as possible | Each event released at its scheduled time |
| Main metric | Throughput (messages/second) | End-to-end latency distribution |
| Latency start | Engine processing start | **Scheduled arrival time** (avoids coordinated omission) |
| Latency end | Processing complete | Processing complete |
| Rates | One run at maximum speed | 50% and 80% of the measured saturation throughput |

In paced mode, if processing falls behind schedule, the lateness counts as latency. That is the point.

### 7.4 Measurement rules
- **Histograms:** HdrHistogram, recording nanoseconds. Report p50, p99, p99.9 and max, plus
  the count of samples.
- **Timer:** `clock_gettime(CLOCK_MONOTONIC)` (or `rdtsc` with calibration if justified). Measure
  and report the timer's own overhead (median and p99 of back-to-back reads).
- **Warm-up:** the first 1,000,000 events (or 10% of the run) are processed but not recorded.
- **Repetitions:** at least 5 runs per configuration; report the median run, plus min and max.
- **No I/O, logging or allocation in the timed loop** (except where allocation is the thing being measured).
- **Two-thread mode (Phase 7):** record queue wait, matching time and end-to-end time separately.
- **Every run writes `results/<date>-<variant>-<mode>/`** containing raw histograms, the exact command
  line, the git commit hash and `env.txt` (CPU model, cores used, frequency governor, turbo state,
  kernel, OS, compiler and version, flags, RAM).

---

## 8. Optimisation ladder

Do these one at a time, in this order. Each step: implement → pass the full correctness suite →
benchmark → record the result → keep the variant or drop it. **Keep the best variant, not the most sophisticated one.**

| Step | Variant | Question it answers |
|---|---|---|
| V0 | `std::map` price levels, `std::list` FIFO, `std::unordered_map` ID index | Baseline and reference |
| V1 | Flat array indexed by price tick, with best-price tracking | Does removing tree traversal help, at what memory cost? |
| V1b | Paged/sparse tick array | **Only if** V1 loses on memory or a wide price band. If V1 wins clearly, record it as "not needed" |
| V2 | Preallocated order pool with a free list (no `new` on the hot path) | How much does allocation cost? |
| V3 | Intrusive doubly-linked FIFO inside the pool (O(1) cancel) | Pointer and allocation overhead of `std::list` |
| V4 | ID index: open-addressing hash table, compared against `std::unordered_map` | Is the ID lookup a bottleneck? (Measure first with `perf`) |
| V5 | SPSC lock-free ring buffer: feed thread → matching thread | **A throughput experiment, not a latency optimisation.** A worse p99 is a legitimate result |
| V6 | CPU pinning of both threads (plus `isolcpus` if available) | How much do scheduling and migration add to tail latency? |

Use `perf stat` (cycles, instructions, cache misses, branch misses) on every variant, and
`perf record` on V0 and the final variant, to explain *why* each change helped or didn't.

---

## 9. Phases and weekly plan

Each week ends with a tagged commit (`week-1`, `week-2`, ...). Don't start a week until the
previous week's exit criterion is met.

### Phase 1 — Week 1: foundations
- [ ] Repository, CMake presets, GoogleTest, CI building with GCC and Clang
- [ ] `types.hpp`, `commands.hpp`, `events.hpp`
- [ ] V0 `StorageMap` behind the 5.1 interface
- [ ] Snapshot serializer and hashes (5.2), with tests
- [ ] Invariant checker (6.2), with tests that deliberately corrupt a book and expect detection
- **Exit:** add, remove, reduce and find pass tests; the snapshot is stable and canonical.

### Phase 2 — Week 2: matching engine
- [ ] `MatchingEngine<Storage>`: limit, market, cancel, modify, rejections (sections 4 and 4.1)
- [ ] Every unit test in 6.1
- [ ] The ledger tracker (4.2) in the test harness
- **Exit:** all unit tests are green under `asan`.

### Phase 3 — Week 3: correctness evidence
- [ ] Random command generator for tests (valid and invalid commands)
- [ ] Differential harness (6.3), with shrinking and saving of failing streams
- [ ] CI: an `asan` job running unit and differential tests; a golden-hash determinism test
- [ ] Make V0 compare against a second copy of itself, and a deliberately broken variant, to
      prove the harness catches bugs
- **Exit:** the harness detects the deliberately broken variant; CI is green.

### Phase 4 — Week 4: replay harness
- [ ] Event file format, `gen_events`, `dump_events`
- [ ] `replay` in saturation mode, producing a run hash
- **Exit:** the same file gives the same run hash every time, on both compilers.

### Phase 5 — Week 5: measurement
- [ ] HdrHistogram integration; timer-overhead benchmark
- [ ] Paced mode (7.3); warm-up and repetitions (7.4); `results/` and `env.txt` capture
- [ ] Baseline V0 numbers on native Linux
- **Exit:** a reproducible V0 baseline table (saturation throughput; paced p50/p99/p99.9 at 50% and 80%).

### Phase 6 — Week 6: single-thread optimisations
- [ ] V1, then V1b only if needed, then V2, V3 and V4, each through the full correctness suite before benchmarking
- [ ] `perf stat` for each
- **Exit:** a row in the results table for each variant, including any that were dropped.

### Phase 7 — Week 7: concurrency and profiling
- [ ] V5 SPSC ring buffer, with TSan tests and a two-thread replay recording queue wait, match time and end-to-end time separately
- [ ] V6 pinning
- [ ] `perf record` flame graphs for V0 and the final variant
- **Exit:** a throughput-versus-latency explanation for V5, backed by measurements.

### Phase 8 — Week 8: report and finish
- [ ] `docs/REPORT.md` using the templates in section 10
- [ ] `docs/architecture.md` with the diagram from section 5
- [ ] README: what it is, the headline measured numbers with their method, how to build, test and
      reproduce, and a link to the report
- [ ] A final full run of every variant from a clean checkout
- **Exit:** someone else can clone the repo, follow the README and reproduce the tables.

### Phase 9 — after week 8 (stretch): ITCH reconstruction (Component B)
- [ ] Start with LOBSTER sample files (small, already processed) to build and test reconstruction
- [ ] Then a raw NASDAQ TotalView-ITCH 5.0 binary parser (sample files are 5–10 GB compressed:
      stream them, never load a whole file into memory)
- [ ] Reconstruct the book with the shared storage, respecting system and trading-state messages
      (the crossed-book check is only valid during continuous trading)
- [ ] Measure the real message mix and update the generator's defaults (7.2) with real proportions
- [ ] Benchmark the storage variants on real data alongside synthetic data

### Phase 10 — later (optional): SEMN integration
Route a SEMN strategy's orders into this engine as a simulated execution venue. Only after both projects are complete.

---

## 10. Report templates (`docs/REPORT.md`)

**Environment:** CPU model, cores used and pinning, frequency governor, turbo, kernel, OS,
compiler and version, build flags, RAM, workload (generator parameters and seed, event count),
warm-up, repetitions, timer overhead.

**Table 1 — saturation (single thread)**
| Variant | Throughput (msg/s) | Mean ns/msg | vs V0 |
|---|---|---|---|

**Table 2 — paced latency at 50% and 80% of saturation**
| Variant | Load | p50 | p99 | p99.9 | max |
|---|---|---|---|---|---|

**Table 3 — two-thread (V5/V6) latency attribution**
| Variant | Load | Queue wait p50/p99 | Match p50/p99 | End-to-end p50/p99/p99.9 |
|---|---|---|---|---|

**Table 4 — tried and dropped**
| Change | Expected effect | Measured effect | Why dropped |
|---|---|---|---|

**Table 5 — `perf stat` per variant**
| Variant | Instructions/msg | Cycles/msg | IPC | LLC misses/msg | Branch misses/msg |
|---|---|---|---|---|---|

Every number in these tables comes from a folder in `results/`. Nothing is estimated or rounded up.
The report never claims exchange-grade latency: it reports what was measured on this machine, with this method.

---

## 11. CV entry (fill in only with measured numbers)

**C++20 Limit Order Book & Matching Engine** — C++20, CMake, Linux perf
- Built a price-time-priority matching engine (limit and market orders, cancel and modify, partial
  fills) verified against a reference implementation with [N]M randomised differential-test
  events, executable invariants and sanitizers; deterministic replay reproduces identical output hashes
- Benchmarked [K] storage, allocation and threading variants in saturation and paced modes
  (HdrHistogram, coordinated-omission-safe): [X]M msg/s, p99 [Y] ns on [CPU]; a [Z]× gain from
  [change], and dropped [change] after it [measured effect]

---

## 12. Interview questions this project must let you answer

- Why integer ticks rather than doubles?
- How does your book guarantee price-time priority, and what does modify do to priority? Why?
- How do you know the optimised engine is correct?
- What is coordinated omission, and how does your benchmark avoid it?
- Why did the SPSC queue make p99 worse (or better)? Where is the time spent?
- Why is a tick-indexed array faster here, and when would it be worse?
- What did `perf` show was the bottleneck at each step?
- What is false sharing, and how does your ring buffer avoid it?
- How would this design change for many instruments? For an exchange gateway?
- Why doesn't replaying ITCH test your matching logic?

---

## 13. Working rules

1. Correctness gate before every benchmark (rule at the top). No exceptions.
2. One optimisation per commit, with its `results/` folder committed alongside it.
3. Never invent, extrapolate or "estimate" a number. Write "not measured" if it wasn't measured.
4. Scope is frozen. New ideas go into a `docs/later.md` list, not into the code.
5. The 8 weeks constrain scope, never correctness: cut a stretch item before cutting a test.
