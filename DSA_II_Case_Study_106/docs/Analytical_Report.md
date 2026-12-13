# Analytical Report: Event Log Deduplication at Scale

**Case Study No.:** 106  
**Course:** Data Structures and Algorithm II (B.Tech CSE)  
**Author:** B.Tech CSE Student (Semester III, Sprint II)  
**Repository:** `DSA_II_Case_Study_106`  

---

## 1. Introduction

Modern distributed backends, telemetry pipelines, and microservice architectures rely on event logs to record state changes, user actions, and service diagnostics. Under at-least-once delivery semantics—standard in message brokers and HTTP/RPC retry loops—network timeouts or worker crashes frequently cause the same event to be emitted multiple times. If downstream analytics, billing, or auditing systems ingest these duplicate records without filtering, metrics become inflated and state machines may execute redundant side effects.

However, deduplicating distributed event logs at scale is subtler than simply discarding repeated identifiers. A single logical entity or `event_id` often emits legitimately distinct records over its lifecycle when its `payload` changes (for example, `status=CREATED` followed by `status=AUTHORIZED` and `status=CAPTURED`). Treating `event_id` alone as the duplicate key introduces **false duplicate decisions**, silently dropping valid updates. Conversely, storing every historical key forever in an unbounded hash set eventually exhausts memory on long-running streams.

This report investigates three algorithmic solutions to **Event Log Deduplication at Scale** implemented in C++17:
1. **Hash Set Deduplication** (Primary Algorithm — $O(n)$ expected time, $O(u)$ space)
2. **Sort-and-Scan Batch Deduplication** (Alternative Algorithm — $O(n \log n)$ worst-case time, $O(n)$ space)
3. **Bounded Time-Window Deduplication** (Memory-Bounded Streaming Algorithm — $O(n \log K_W)$ time, $O(K_W)$ space)

All three approaches are verified against an $O(n^2)$ **Brute-Force Reference Oracle** and evaluated empirically across controlled input scales ($N = 1{,}000$ to $100{,}000$) and adversarial scenarios.

---

## 2. Problem Statement

A distributed service writes repeated event records when retries occur. Analysts need to distinguish **exact duplicates** (retries carrying the same identifier and identical payload) from **distinct events sharing an identifier** (records with the same `event_id` but different `payload`), while respecting ordering semantics and limiting auxiliary memory consumption as log volume grows.

Formally, given an input stream $E = [e_0, e_1, \dots, e_{n-1}]$ where each record $e_i = (\text{timestamp}_i, \text{event\_id}_i, \text{payload}_i)$, the system must:
* Define an exact composite duplicate key without delimiter-collision hazards.
* Apply a deterministic **First-Occurrence Rule** in arrival order.
* Handle empty inputs, single-record streams, out-of-order timestamps, same-ID payload updates, and duplicates arriving beyond a sliding time window $W$.

---

## 3. Objectives

1. **Formalize Specification & Key Semantics:** Define the input/output contract, the composite key `(event_id, payload)`, the First-Occurrence tie-breaking rule, and four verifiable correctness invariants.
2. **Implement Three Core Approaches + Oracle:** Build clean, modular C++17 implementations of Hash Set, Sort-and-Scan, and Bounded Time-Window deduplication, alongside an $O(n^2)$ Brute-Force correctness oracle and an ID-only faulty-key demonstration.
3. **Validate Rigorously:** Construct 12 normal, boundary, and adversarial test cases (`tests/test_cases.txt`) with expected outputs (`tests/expected_outputs.txt`) and independent oracle cross-checking.
4. **Benchmark Empirically:** Execute controlled multi-trial experiments across $N \in \{1{,}000,\; 5{,}000,\; 10{,}000,\; 50{,}000,\; 100{,}000\}$ plus stress workloads, measuring execution time, throughput, auxiliary memory, operation counts, and output correctness.
5. **Analyze Trade-Offs & Recommend Architecture:** Separate theoretical asymptotic bounds from observed hardware behavior, document limitations, and recommend the best strategy per operational scenario.

---

## 4. Methodology

### 4.1 Duplicate Key and Occurrence Semantics
* **Composite Key:** $\text{Key}(e) = (e.\text{event\_id},\; e.\text{payload})$. Using a C++ `struct EventKey` with field-wise `operator==` and Boost-style `hash_combine` avoids delimiter-collision bugs (e.g., `"EVT-20;A" + "B"` vs. `"EVT-20" + "A;B"`, verified in `TC03_Same_ID_Different_Payload`).
* **Unsuitable Key Demonstration (`deduplicateIdOnly`):** Keying solely on `event_id` treats payload updates as duplicates. On our 7-record demo stream (`src/main.cpp`), Hash Set keeps 4 valid unique events (including the `PAID` state transition for `EVT-101`), whereas ID-only drops the `PAID` update and keeps only 3 records—a **1-record silent data loss**.
* **First-Occurrence Rule:** Whenever multiple records share `(event_id, payload)`, the earliest record in arrival order is retained and later retries are discarded. In Sort-and-Scan, every record carries its `arrival_index` so that sorting by `(event_id, payload, arrival_index)` and then reconstructing output order by `arrival_index` produces byte-for-byte identical output to Hash Set.

### 4.2 Experimental Hardware & Software Context
All benchmarks were compiled with optimizations enabled (`-O2`) and executed locally on a single machine under identical idle conditions:
* **Processor:** Apple M4 (10-core ARM64 CPU)
* **Memory:** 16 GB Unified RAM (`17,179,869,184` bytes)
* **Operating System:** macOS 26.7.1 (Darwin Kernel 25.6.0, `arm64`)
* **Compiler:** Apple Clang 21.0.0 (`g++ -std=c++17 -O2 -Wall -Wextra`)
* **Timing Methodology:** `std::chrono::steady_clock` around pure in-memory algorithm calls (excluding file I/O and workload generation), 1 warm-up call + **5 measured trials** per `(N, approach)` pair.

### 4.3 Synthetic Workload Design
Using a deterministic PRNG seed (`1062026 + N`), `benchmarks/benchmark.cpp` generates streams advancing at ~20 events/second with a realistic enterprise distribution:
* **~60%** fresh unique events (`EVT-<id>`)
* **~25%** exact retry duplicates delayed by 1–30 seconds (inside $W = 60\text{s}$)
* **~10%** same `event_id` with updated payload (`status=UPDATED;ver=...`)
* **~5%** exact duplicates delayed beyond 90 seconds (outside $W = 60\text{s}$, once stream clock $\ge 90\text{s}$)
* **~15%** small out-of-order timestamp jitter ($[-3, +3]$ seconds)

### 4.4 Independent Validation
Every test case in `tests/test_cases.txt` (11 structured cases + a 20,000-event stress test) and every benchmark run for $N \le 10{,}000$ is cross-checked against `deduplicateBruteForce` (the $O(n^2)$ baseline oracle) and against conservation-of-count invariants (`unique_count + duplicate_count == input_count`). All 12 test cases and all 90 benchmark trials reported `PASS`.

---

## 5. Algorithm Comparison

| Dimension | Approach A: Hash Set | Approach B: Sort-and-Scan | Approach C: Bounded Window ($W=60\text{s}$) | Baseline: Brute-Force |
| :--- | :--- | :--- | :--- | :--- |
| **Core Data Structure** | `std::unordered_set<EventKey>` | `std::vector<IndexedRecord>` + `std::sort` | `std::unordered_set<EventKey>` + Min-Heap (`priority_queue`) | `std::vector<EventRecord>` |
| **Processing Model** | Online / Streaming | Offline / Full-Batch | Online / Streaming | Online |
| **Exact Global Recall** | Yes (100%) | Yes (100%) | Within $[w - W, w]$ only | Yes (100%) |
| **Order Preservation** | Native (single pass) | Requires `arrival_index` re-sort | Native (single pass) | Native |
| **Out-of-Order Handling** | Exact (arrival-order first) | Exact (via `arrival_index`) | Watermark eviction + late-arrival guard | Exact |
| **Memory Growth with $N$** | Linear in unique keys $O(u)$ | Linear in total records $O(n)$ | Bounded by active window $O(K_W)$ | Linear in unique keys $O(u)$ |
| **Dominant Operation** | Key hashing + bucket lookup | String comparisons during two sorts | Hash lookup + $O(\log K_W)$ heap push/pop | Pairwise string equality scans |

### How the Bounded Time-Window Handles Out-of-Order Events
A naive FIFO `std::deque` assumes timestamps arrive monotonically. If `t=100` arrives after `t=50` and `t=20` arrived out of order, a FIFO queue cannot evict `t=20` before `t=50`. Our implementation pairs `std::unordered_set<EventKey>` with a **min-heap (`std::priority_queue`) ordered by timestamp** and tracks the stream high-watermark $w = \max(\text{timestamps seen})$. Whenever $w - \text{top.timestamp} > W$, the oldest key is popped and erased from `active_keys`. If a late out-of-order event arrives with $w - \text{rec.timestamp} > W$, it is emitted without polluting the active window.

---

## 6. Complexity Analysis

Let $n$ be total input records, $u \le n$ be total unique `(event_id, payload)` pairs, and $K_W$ be the peak number of unique active keys inside any $W$-second window.

| Approach | Best-Case Time | Average-Case Time | Worst-Case Time | Space Complexity |
| :--- | :--- | :--- | :--- | :--- |
| **Hash Set (A)** | $\Omega(n)$ | $\Theta(n)$ | $O(n^2)$ (hash collision attack) | $O(u)$ |
| **Sort-and-Scan (B)** | $\Omega(n \log n)$ | $\Theta(n \log n)$ | $O(n \log n)$ (introsort guarantee) | $O(n)$ |
| **Bounded Window (C)** | $\Omega(n)$ | $\Theta(n \log K_W)$ | $O(n \log K_W + n^2)$ | $O(K_W)$ |
| **Brute-Force Baseline** | $\Omega(n)$ (all identical) | $\Theta(n \cdot u)$ | $O(n^2)$ (all unique) | $O(u)$ |

### Separating Theoretical Complexity from Observed Performance
1. **Hash Set Rehashing & Cache Effects:** Asymptotically Hash Set is $\Theta(n)$, yet throughput changes across scales: at $N = 1{,}000$ throughput is $6.58\text{M ev/s}$ (vector/table allocation overhead), peaks at $10.81\text{M ev/s}$ at $N = 10{,}000$ (916 KB fits inside Apple M4 L2 cache), and dips slightly to $8.95\text{M ev/s}$ at $N = 100{,}000$ (9.0 MB spills past L2 cache and triggers dynamic `unordered_set` bucket array reallocations).
2. **Output Reconstruction Cost in Sort-and-Scan:** Unlike Hash Set—which emits surviving records in arrival order directly—Sort-and-Scan must carry `arrival_index` through an initial $O(n \log n)$ sort on `(event_id, payload, arrival_index)` and then perform a **second** $O(u \log u)$ sort on surviving records by `arrival_index` to reconstruct arrival order. Across $N = 100{,}000$, this produces **3,302,345 comparison/scan operations**, over **33x** more operations than Hash Set's **100,000** lookups.
3. **Bounded Window Heap Overhead:** Bounded Window runs 100,000 events in `19.396 ms` vs. Hash Set's `11.183 ms` (a $1.73\times$ runtime cost). The extra `8.21 ms` comes from maintaining the min-heap (`249,428` total operations vs. `100,000` in Hash Set) as keys are pushed and evicted.

---

## 7. Experimental Results

### 7.1 Controlled Scaling Benchmark Summary (`benchmarks/results.csv`, 5 Trials)

| Input Size ($N$) | Approach | Mean Time (ms) | Median (ms) | Std Dev (ms) | Throughput (ev/s) | Aux Memory (KB) | Peak Items | Operations | Unique Out | Status |
| ---: | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: |
| **1,000** | HashSet | 0.157 | 0.141 | 0.036 | 6,582,146 | 95.7 | 779 | 1,000 | 779 | PASS |
| **1,000** | SortAndScan | 0.346 | 0.287 | 0.099 | 3,068,472 | 169.5 | 1,000 | 20,937 | 779 | PASS |
| **1,000** | BoundedWindow | 0.272 | 0.310 | 0.078 | 3,959,812 | 112.5 | 627 | 2,010 | 779 | PASS |
| **1,000** | BruteForce | 1.115 | 1.072 | 0.122 | 905,527 | 42.6 | 779 | 361,362 | 779 | PASS |
| **5,000** | HashSet | 0.526 | 0.524 | 0.008 | 9,500,836 | 465.5 | 3,589 | 5,000 | 3,589 | PASS |
| **5,000** | SortAndScan | 1.102 | 1.086 | 0.069 | 4,550,120 | 851.6 | 5,000 | 123,092 | 3,589 | PASS |
| **5,000** | BoundedWindow | 0.924 | 0.868 | 0.105 | 5,464,539 | 128.3 | 717 | 11,902 | 3,720 | PASS |
| **5,000** | BruteForce | 11.928 | 11.970 | 0.211 | 419,297 | 196.3 | 3,589 | 8,524,795 | 3,589 | PASS |
| **10,000** | HashSet | 0.925 | 0.923 | 0.006 | 10,813,465 | 916.2 | 7,038 | 10,000 | 7,038 | PASS |
| **10,000** | SortAndScan | 2.020 | 2.019 | 0.063 | 4,954,354 | 1,705.4 | 10,000 | 262,115 | 7,038 | PASS |
| **10,000** | BoundedWindow | 1.654 | 1.661 | 0.050 | 6,049,301 | 129.0 | 719 | 24,312 | 7,426 | PASS |
| **10,000** | BruteForce | 53.639 | 53.636 | 0.215 | 186,434 | 384.9 | 7,038 | 33,697,713 | 7,038 | PASS |
| **50,000** | HashSet | 4.977 | 4.905 | 0.151 | 10,053,984 | 4,507.9 | 35,178 | 50,000 | 35,178 | PASS |
| **50,000** | SortAndScan | 11.546 | 11.528 | 0.365 | 4,333,846 | 8,569.1 | 50,000 | 1,522,073 | 35,178 | PASS |
| **50,000** | BoundedWindow | 8.645 | 8.573 | 0.125 | 5,784,618 | 136.3 | 759 | 124,398 | 37,480 | PASS |
| **100,000** | HashSet | 11.183 | 11.136 | 0.317 | 8,948,175 | 8,999.7 | 70,106 | 100,000 | 70,106 | PASS |
| **100,000** | SortAndScan | 24.762 | 24.670 | 0.740 | 4,041,344 | 17,157.2 | 100,000 | 3,302,345 | 70,106 | PASS |
| **100,000** | BoundedWindow | 19.396 | 19.671 | 1.367 | 5,176,125 | 138.3 | 769 | 249,428 | 74,976 | PASS |

*(Note: At $N=100{,}000$, Bounded Window outputs 74,976 records instead of 70,106 because ~4,870 long-delayed retries arrived $> 60\text{s}$ after the original event was evicted—a deliberate space-accuracy trade-off.)*

### 7.2 Scenario-Specific Stress Tests ($N = 100{,}000$, $W = 60\text{s}$, plus $N = 100$)

1. **Stream Stressing HashSet Memory (100% Unique Keys over 5,000 seconds):**
   * `HashSet`: `11.7 ms`, peak `100,000` keys, **`11,035.9 KB` (~10.8 MB)**
   * `BoundedWindow`: `18.8 ms`, peak `1,220` keys, **`204.3 KB`** (**54x memory savings**)
2. **Adversarial Input Stressing BoundedWindow (All 100,000 Unique Events Inside a 30s Burst $< W$):**
   * `HashSet`: `5.7 ms`, peak `100,000` keys, **`10,743.0 KB`**
   * `BoundedWindow`: `9.0 ms`, peak `100,000` keys, **`16,211.7 KB`** (**51% more memory** than HashSet because no events can expire before the burst ends, so both the hash set and the min-heap hold all 100,000 items simultaneously!)
3. **Small Input Favoring Brute-Force Baseline ($N = 100$):**
   * `BruteForce`: `< 0.05 ms`, **`3.8 KB`** memory, `2,827` operations
   * `HashSet`: `< 0.05 ms`, **`8.6 KB`** memory (hash bucket table overhead exceeds vector scan on tiny $N$).

---

## 8. Graph Interpretation

![Performance and Memory Comparison](../benchmarks/performance_graph.png)

Examining the three-panel chart generated from `benchmarks/results.csv`:

1. **Panel 1 — Execution Time vs. Input Size:**  
   All three main approaches scale smoothly up to $N=100{,}000$, but with markedly different slopes. **Hash Set** exhibits the flattest linear slope, reaching `11.18 ms` at $N=100{,}000$ events—**2.21x faster** than **Sort-and-Scan** (`24.76 ms`) and **1.73x faster** than **Bounded Window** (`19.40 ms`). Low error bars ($\sigma \le 0.32\text{ ms}$ for Hash Set; $\sigma \le 1.37\text{ ms}$ overall across the 5 trials) confirm consistent run-to-run behavior. Meanwhile, the Brute-Force baseline (excluded from Panel 1's scale so the linear curves remain legible) already requires `53.64 ms` at $N=10{,}000$—more than double Sort-and-Scan at $100{,}000$.
2. **Panel 2 — Auxiliary Memory Usage vs. Input Size:**  
   This panel exposes the core architectural trade-off. **Sort-and-Scan** climbs steeply to `17,157.2 KB` (`~16.8 MB`) because it buffers all $N$ indexed records plus the surviving array. **Hash Set** cuts memory nearly in half to `8,999.7 KB` (`~8.8 MB`) because it stores only unique keys ($u = 70{,}106$). In stark contrast, **Bounded Time-Window** forms a virtually horizontal line along the bottom (`112.5 KB` $\rightarrow$ `128.3 KB` $\rightarrow$ `129.0 KB` $\rightarrow$ `136.3 KB` $\rightarrow$ `138.3 KB`), achieving a **65x memory reduction** over Hash Set and **124x reduction** over Sort-and-Scan at $N=100{,}000$.
3. **Panel 3 — Throughput vs. Input Size:**  
   Hash Set throughput rises from `6.58M ev/s` ($N=1{,}000$) to a cache-resident peak of **`10.81M ev/s`** ($N=10{,}000$), then settles near `8.95M ev/s` ($N=100{,}000$) as working-set memory exceeds CPU L2 cache. Bounded Window sustains **`5.18M–6.05M ev/s`** from $N=5{,}000$ to $100{,}000$, while Sort-and-Scan trails at `3.07M–4.95M ev/s` due to $O(n \log n)$ comparison overhead. Brute-Force collapses rapidly toward zero (`0.91M` $\rightarrow$ `0.19M ev/s` by $N=10{,}000$).

---

## 9. Limitations

1. **Hash Set Unbounded Memory Growth:** Over days or weeks of continuous streaming, `u` grows without bound, eventually causing out-of-memory failures unless rotated or backed by disk.
2. **Sort-and-Scan Latency & Batch Requirement:** Sort-and-Scan cannot emit the first deduplicated record until the entire batch has arrived ($O(n)$ buffering latency), making it unsuitable for real-time streaming.
3. **Bounded Window Recall Trade-Off:** Any duplicate arriving after $W$ seconds has elapsed is treated as new (`4,870` extra emissions at $N=100{,}000$), and an intense traffic burst within $< W$ seconds temporarily pushes peak memory up to $O(n)$ (`16.2 MB` in Stress Test 2).
4. **Single-Node In-Memory Scope:** Benchmarks reflect single-threaded in-memory C++ execution; distributed production deployments also incur network serialization and disk/RocksDB state-store latency.

---

## 10. Conclusion and Recommendation

### Summary of Findings
* **Duplicate Key Precision:** Defining the key strictly as `(event_id, payload)` via field-wise hash combining prevents both false duplicate drops on payload updates and delimiter-collision bugs.
* **Best General Exact Deduplicator:** **Hash Set (`deduplicateHashSet`)** is the clear winner when exact global deduplication fits in RAM, achieving **`8.95M–10.81M events/sec`** (`2.21x` faster than Sort-and-Scan at $N=100{,}000$) with single-pass arrival-order preservation.
* **Best Long-Running Streaming Deduplicator:** **Bounded Time-Window (`deduplicateBoundedWindow`)** is recommended for continuous high-volume services with bounded retry SLAs (e.g., $W = 60\text{s}$), maintaining **`5.18M events/sec`** at $N=100{,}000$ while capping memory at **`138.3 KB`** (65x lower than Hash Set).
* **When to Use Sort-and-Scan:** Reserve **Sort-and-Scan** for offline batch ETL pipelines that already sort logs or require strict worst-case $O(n \log n)$ immunity against adversarial hash collisions.

### Concrete Follow-Up Experiment
A valuable next experiment is to evaluate a **hybrid two-tier architecture**—an in-memory Bounded Time-Window ($W = 60\text{s}$) backed by a Bloom filter or external RocksDB key-value index—to quantify how much of the $4{,}870$ late-retry false negatives at $N=100{,}000$ can be recovered under a fixed $2\text{ MB}$ RAM cap.

---

## 11. Future Improvements

1. **Two-Tier Bloom Filter + Bounded Window:** Use a compact Counting Bloom Filter or disk-backed LSM index behind the hot $W$-second window to catch long-tail retries beyond $W$ with minimal RAM.
2. **Watermark Grace Period (Allowed Lateness):** Support separate `watermark_lag` from `window_size` so slightly delayed out-of-order events are still matched reliably.
3. **Sharded Parallel Deduplication:** Partition incoming streams by `hash(event_id) % num_workers` across multiple threads/nodes for multi-core linear throughput scaling.
4. **Custom Arena / Flat Hash Table (`absl::flat_hash_set`):** Replace node-based `std::unordered_set` with open-addressing flat hash tables to eliminate per-node pointer overhead and improve CPU cache locality.
