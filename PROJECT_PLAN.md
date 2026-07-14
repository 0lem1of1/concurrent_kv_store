# Concurrent Key-Value Store in C++

A high-performance, thread-safe, in-memory key-value store with optional persistence, built from scratch in modern C++ (C++20). The project is structured in phases so each stage produces a working, testable artifact.

---

## 1. Goals & Non-Goals

### Goals
- **Correctness under concurrency** — no data races, no torn reads/writes, verified with ThreadSanitizer and stress tests.
- **High throughput & low latency** — scale near-linearly with reader threads; minimize contention on mixed read/write workloads.
- **Clean, modern C++ design** — C++20, RAII everywhere, no raw `new`/`delete`, clear ownership semantics.
- **Progressive architecture** — start with a coarse-locked map, evolve to sharded locking, then explore lock-free/optimistic techniques.
- **Durability (stretch)** — write-ahead log (WAL) + snapshotting for crash recovery.
- **Observability** — built-in metrics (ops/sec, latency percentiles, lock contention counters).

### Non-Goals
- Distributed replication / consensus (Raft etc.) — out of scope for v1.
- Full SQL or complex query language — the API is get/put/delete/scan only.
- Cross-language client protocol (may add a simple TCP/RESP-like server as a stretch goal).

---

## 2. High-Level Architecture

```
┌─────────────────────────────────────────────────────┐
│                    Client API                       │
│        get / put / erase / contains / scan          │
├─────────────────────────────────────────────────────┤
│                  KVStore Facade                     │
│   (routing, statistics, TTL sweeper, snapshots)     │
├──────────────┬──────────────┬───────────────────────┤
│   Shard 0    │   Shard 1    │   ...   Shard N-1     │
│ ┌──────────┐ │ ┌──────────┐ │      ┌──────────┐     │
│ │ RWMutex  │ │ │ RWMutex  │ │      │ RWMutex  │     │
│ │ HashMap  │ │ │ HashMap  │ │      │ HashMap  │     │
│ └──────────┘ │ └──────────┘ │      └──────────┘     │
├──────────────┴──────────────┴───────────────────────┤
│              Persistence Layer (optional)           │
│         WAL (append-only)  +  Snapshot files        │
└─────────────────────────────────────────────────────┘
```

**Key idea:** keys are hashed to one of N shards (N = power of two, default `4 × hardware_concurrency`). Each shard owns an independent hash map guarded by its own reader-writer lock, so threads operating on different shards never contend.

---

## 3. Public API Design

```cpp
namespace ckv {

template <typename K, typename V,
          typename Hash = std::hash<K>>
class KVStore {
public:
    explicit KVStore(Config cfg = {});

    // Core operations
    bool put(const K& key, V value);                 // insert or overwrite
    std::optional<V> get(const K& key) const;        // copy-out (safe)
    bool erase(const K& key);
    bool contains(const K& key) const;

    // Atomic read-modify-write without exposing references
    template <typename F>                            // F: (std::optional<V>&) -> void
    void update(const K& key, F&& fn);

    // Conditional ops
    bool put_if_absent(const K& key, V value);
    bool compare_and_swap(const K& key, const V& expected, V desired);

    // TTL support
    bool put_with_ttl(const K& key, V value, std::chrono::milliseconds ttl);

    // Bulk / iteration (snapshot semantics, not live view)
    std::vector<std::pair<K, V>> snapshot() const;
    template <typename F> void for_each(F&& fn) const;

    // Introspection
    size_t size() const;
    Stats stats() const;
};

struct Config {
    size_t shard_count      = 0;      // 0 => auto (4 × hw threads, rounded to pow2)
    bool   enable_ttl       = false;
    bool   enable_wal       = false;
    std::filesystem::path wal_path;
};

} // namespace ckv
```

**Design decisions worth documenting in the README:**
- `get` returns `std::optional<V>` **by value** — never a reference into the map, because a reference could be invalidated by a concurrent writer after the lock is released.
- `update()` is the escape hatch for read-modify-write patterns (e.g., counters) so users don't write racy `get`-then-`put` code.
- Iteration is snapshot-based: `for_each` locks shards one at a time (copies entries out) rather than freezing the whole store.

---

## 4. Implementation Phases

### Phase 0 — Project Scaffolding (½ day)
- [ ] CMake project layout (see §6), C++20, warnings-as-errors (`-Wall -Wextra -Wpedantic -Werror`).
- [ ] Sanitizer build presets: `CMakePresets.json` with `debug`, `release`, `tsan`, `asan-ubsan`.
- [ ] GoogleTest + Google Benchmark via `FetchContent`.
- [ ] CI (GitHub Actions): build + unit tests + TSAN suite on Linux (gcc & clang).
- [ ] clang-format + clang-tidy configs.

### Phase 1 — Single-Lock Baseline (1 day)
- [ ] `CoarseKVStore`: `std::unordered_map` + one `std::shared_mutex`.
- [ ] Full API surface implemented and unit-tested single-threaded.
- [ ] Multithreaded smoke tests (N writers + M readers) pass under TSAN.
- **Purpose:** correctness reference implementation and benchmark baseline. Keep it forever — it's the oracle for differential testing.

### Phase 2 — Sharded Store (2–3 days)
- [ ] `ShardedKVStore<K,V>`: array of shards, each `{std::shared_mutex, std::unordered_map}`.
- [ ] Shard selection: `hash(key) & (shard_count - 1)`; document why shard count is a power of two.
- [ ] Padding/alignment: `alignas(std::hardware_destructive_interference_size)` on the shard struct to prevent false sharing between adjacent shard locks.
- [ ] `size()` as a sum over shards (accept that it's a moment-in-time approximation) or maintain a relaxed `std::atomic<size_t>` counter — benchmark both.
- [ ] Cross-shard `snapshot()` with per-shard locking (no global freeze; document the consistency model: per-shard atomic, globally fuzzy).
- [ ] Differential stress test: random op streams applied to both `CoarseKVStore` and `ShardedKVStore`, results must match (run ops per key through the same shard order or compare final states).

### Phase 3 — Benchmarking & Tuning (2 days)
- [ ] Google Benchmark suite:
  - read-heavy (95/5), balanced (50/50), write-heavy (5/95) workloads
  - Zipfian vs uniform key distribution (hot-key contention matters!)
  - thread scaling curves: 1, 2, 4, 8, 16, … threads
- [ ] Compare: coarse lock vs sharded vs `std::mutex` vs `std::shared_mutex` per shard (shared_mutex has higher uncontended cost — measure it).
- [ ] Contention metrics: per-shard op counters (relaxed atomics), optional lock-wait timing behind a compile-time flag.
- [ ] Produce a `BENCHMARKS.md` with tables/plots and a written analysis.

### Phase 4 — Advanced Concurrency (3–5 days, pick at least one)
Choose based on what you want to learn:

**Option A — Optimistic reads with sequence locks (seqlock)**
- Readers read a version counter, copy data, re-check counter; retry on change.
- Great for small trivially-copyable values; teaches memory-order reasoning (`acquire`/`release`, and why you need atomics to avoid UB on the data race).

**Option B — Reference-counted values (`std::shared_ptr` + `std::atomic<std::shared_ptr<V>>`)**
- Writers swap the pointer; readers grab a snapshot without holding the shard lock during value access.
- Teaches RCU-flavored thinking with standard tools; measure the atomic refcount cost.

**Option C — Open-addressing concurrent hash map with fine-grained bucket CAS**
- Lock-free reads, CAS-based inserts on a fixed-capacity table, with striped-lock resize.
- Hardest option; requires an epoch-based or hazard-pointer reclamation scheme for safely freeing old tables. Only attempt after Phases 1–3 are solid.

### Phase 5 — TTL & Eviction (1–2 days)
- [ ] Per-entry expiry timestamp; lazy expiry on `get` + a background sweeper thread (`std::jthread` + `std::stop_token`).
- [ ] Sweeper scans one shard at a time to bound pause per shard.
- [ ] Optional: LRU eviction with a per-shard intrusive list (document why global LRU is a concurrency bottleneck and per-shard LRU is the standard compromise).

### Phase 6 — Persistence (stretch, 3–4 days)
- [ ] **WAL:** binary append-only log; each record = `{op, key_len, key, val_len, val, crc32}`. Group commit with a dedicated writer thread and a bounded MPSC queue.
- [ ] **Recovery:** replay WAL on startup; truncate torn tail records (CRC mismatch).
- [ ] **Snapshot + compaction:** periodically write a full snapshot, then truncate the WAL. Snapshot uses the per-shard copy mechanism from Phase 2.
- [ ] Crash tests: kill the process mid-write (fork + `_exit` in tests), reopen, verify no acknowledged write is lost and no corrupt record is served.

### Phase 7 — Network Server (stretch, 2–3 days)
- [ ] Minimal TCP server speaking a RESP-like text protocol (`GET key`, `SET key value`, `DEL key`).
- [ ] Thread-per-connection first; then epoll/io_uring event loop if motivated.
- [ ] Makes the store demo-able with `redis-cli`-style interaction and enables cross-process load testing.

---

## 5. Concurrency Design Notes (the hard parts)

| Problem | Approach |
|---|---|
| Returning references from `get` | Never do it — return copies (`std::optional<V>`), or `shared_ptr<const V>` for large values |
| Read-modify-write races | `update(key, fn)` holds the shard's exclusive lock across the callback |
| False sharing between shard locks | `alignas(hardware_destructive_interference_size)` on shard struct |
| Hot-key contention | Measure with Zipfian benchmarks; mitigations: seqlock or atomic-shared_ptr values (Phase 4) |
| Global `size()` | Relaxed atomic counter (fast, eventually consistent) — document the semantics |
| Deadlock in multi-shard ops | Always acquire shard locks in ascending index order, or avoid holding two at once |
| Iteration vs mutation | Snapshot semantics; never hand out live iterators |
| TTL sweeper vs writers | Sweeper takes exclusive lock per shard for short bounded scans |
| Memory reclamation (Phase 4C) | Epoch-based reclamation or hazard pointers — required reading: Fraser's epochs, folly's hazptr |

**Memory-ordering rules of thumb to follow in code review:**
- Statistics counters: `memory_order_relaxed`.
- Publish/consume of data via pointer swap: `release` on store, `acquire` on load.
- Never "fix" a TSAN report by switching to relaxed atomics without a written justification comment.

---

## 6. Repository Layout

```
concurrent-kv-store/
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── BENCHMARKS.md
├── include/ckv/
│   ├── kv_store.hpp          # public facade + Config
│   ├── coarse_store.hpp      # Phase 1 baseline
│   ├── sharded_store.hpp     # Phase 2
│   ├── shard.hpp
│   ├── ttl.hpp               # Phase 5
│   ├── wal.hpp               # Phase 6
│   └── stats.hpp
├── src/                      # non-template impl (wal.cpp, server.cpp, …)
├── tests/
│   ├── unit/                 # gtest: API contracts, edge cases
│   ├── stress/               # multithreaded differential & invariant tests
│   └── crash/                # Phase 6 recovery tests
├── bench/
│   └── bench_main.cpp        # Google Benchmark scenarios
├── tools/
│   └── ckv_cli.cpp           # tiny REPL for manual poking
└── .github/workflows/ci.yml
```

Header-only templates for the store itself; `src/` only for concrete pieces (WAL, server, CLI).

---

## 7. Testing Strategy

1. **Unit tests (gtest)** — API contracts: overwrite semantics, erase-missing returns false, `put_if_absent`, CAS success/failure, TTL expiry boundaries.
2. **Stress tests** — N threads × M seconds of random ops; invariants checked continuously (e.g., a key inserted and never erased must remain gettable). Run in CI under **TSAN** (data races) and **ASAN+UBSAN** (lifetime bugs).
3. **Differential testing** — same seeded op stream against `CoarseKVStore` (oracle) and `ShardedKVStore`; compare final state.
4. **Linearizability spot-checks (advanced)** — record per-thread operation histories with timestamps for a small key space and verify with a checker (either a tiny homegrown checker for single-key histories, or export to a Jepsen/Knossos-style format). Great learning exercise even if only for `put`/`get`/`cas` on one key.
5. **Crash-recovery tests** (Phase 6) — fork, write, `_exit()` at random points, recover, verify.
6. **Fuzzing (optional)** — libFuzzer target for the WAL record parser (it consumes untrusted bytes after a crash).

---

## 8. Benchmarks & Success Criteria

Measured on release build, pinned threads, uniform 8-byte keys / 64-byte values, 1M-key working set:

| Metric | Target |
|---|---|
| Read throughput scaling (95% reads) | ≥ 6× speedup at 8 threads vs 1 thread |
| Sharded vs coarse (50/50, 8 threads) | ≥ 5× throughput improvement |
| p99 `get` latency under mixed load | < 5 µs (in-process) |
| TSAN/ASAN stress suite | zero reports |
| WAL group-commit overhead (Phase 6) | < 30% throughput loss vs no-WAL, fsync batched |

Record all numbers with hardware details in `BENCHMARKS.md` — the analysis writeup is a deliverable, not just the numbers.

---

## 9. Tooling & Dependencies

| Tool | Purpose |
|---|---|
| CMake ≥ 3.25 + presets | Build system |
| GCC 13+ / Clang 17+ | C++20 support (`jthread`, `atomic<shared_ptr>`, `hardware_destructive_interference_size`) |
| GoogleTest | Unit & stress tests |
| Google Benchmark | Microbenchmarks |
| TSAN / ASAN / UBSAN | Sanitizers (non-negotiable for this project) |
| perf / VTune | Contention & cache-miss profiling (Phase 3) |
| clang-format / clang-tidy | Style & static analysis |

No third-party concurrency libraries in the core (that's the point) — but reading folly's `ConcurrentHashMap` and Boost.Concurrent sources is encouraged for Phase 4.

---

## 10. Milestones & Timeline (~3–4 weeks part-time)

| Week | Deliverable |
|---|---|
| 1 | Phases 0–2: scaffolding, coarse baseline, sharded store, all tests green under TSAN |
| 2 | Phase 3: full benchmark suite + written performance analysis |
| 3 | Phase 4 (one option) + Phase 5: advanced concurrency experiment, TTL sweeper |
| 4 | Phase 6 or 7 (stretch): WAL persistence or TCP server; final README polish |

**Definition of done for v1.0:** Phases 0–5 complete, CI green on gcc+clang with all three sanitizer configs, `BENCHMARKS.md` shows the scaling targets met, README documents the API, consistency model, and design trade-offs.

---

## 11. Learning Resources

- *C++ Concurrency in Action* (2nd ed.), Anthony Williams — chapters 5–8 map directly to Phases 2–4.
- Preshing on Programming blog — memory ordering, acquire/release semantics.
- folly `ConcurrentHashMap` & `hazptr` source — production reference for Phase 4C.
- "Read-Copy Update" (McKenney) — background for Option B/C reclamation.
- Hermitage / Jepsen writeups — consistency-model vocabulary for the README.
