# DSA-II Case Study No. 106: Event Log Deduplication at Scale

**Language:** C++17 (`g++`)  
**Core Data Structures:** Hash Set (`std::unordered_set`), Sorting (`std::sort`), Sliding Window (`std::unordered_set` + Min-Heap `std::priority_queue`)  

---

## 1. Project Overview

Distributed services frequently emit duplicate log records when network retries occur, while legitimate state transitions share the same `event_id` with a different `payload`. This project implements and compares three deduplication strategies using the **composite key `(event_id, payload)`** and the **First-Occurrence Rule in arrival order**:

1. **Approach A — Hash Set Deduplication (Primary):** Single-pass $O(n)$ average-time exact deduplication using `std::unordered_set<EventKey, EventKeyHash>`.
2. **Approach B — Sort-and-Scan Deduplication (Alternative Batch):** Deterministic $O(n \log n)$ worst-case batch deduplication that sorts by `(event_id, payload, arrival_index)`, filters adjacent duplicates, and restores arrival order.
3. **Approach C — Bounded Time-Window Deduplication (Streaming):** Memory-bounded sliding window over `[watermark - W, watermark]` using a hash set + timestamp min-heap to keep auxiliary memory $O(K_W)$ even on long streams.

In addition, the repository includes:
* An **$O(n^2)$ Brute-Force Reference Oracle** (`deduplicateBruteForce`) for independent correctness verification.
* A **Faulty ID-Only Key Demonstration** (`deduplicateIdOnly`) illustrating false duplicate drops when payload updates share an `event_id`.

---

## 2. Folder Structure

```text
DSA_II_Case_Study_106/
├── src/
│   ├── main.cpp                  # CLI runner, file parser, demo mode, and test suite runner
│   ├── deduplication.cpp         # Pure implementations of all 3 approaches + oracle + ID-only demo
│   └── deduplication.h           # EventRecord, EventKey, EventKeyHash, and function declarations
├── docs/
│   ├── Algorithm_Design.md       # Formal spec, pseudocode, 4 invariants, and complexity analysis
│   └── Analytical_Report.md      # Complete 5–7 page analytical report with empirical results
├── tests/
│   ├── test_cases.txt            # 11 structured test cases (normal, boundary, out-of-order, etc.)
│   └── expected_outputs.txt      # Expected outputs for Hash Set / Sort-and-Scan and Bounded Window
├── benchmarks/
│   ├── benchmark.cpp             # Controlled benchmark suite (N = 1k..100k, 5 trials + stress tests)
│   ├── raw_measurements.csv      # Per-trial raw latency, memory, throughput, and operation counts
│   ├── results.csv               # Aggregated statistics (mean, median, min, max, stddev)
│   ├── generate_graph.py         # Matplotlib script generating performance_graph.png
│   └── performance_graph.png     # 3-panel latency, memory, and throughput chart
├── presentation/
│   ├── create_presentation.py    # python-pptx script generating the 4-slide deck
│   └── Case_Study_Presentation.pptx
└── README.md
```

---

## 3. How to Compile and Run (`g++`)

Run all commands from the parent workspace directory (`GreenMotion_AutoSetup`), or adjust paths accordingly if running inside `DSA_II_Case_Study_106/`.

### Compile the Main Program
```bash
g++ -std=c++17 -O2 -Wall -Wextra \
  DSA_II_Case_Study_106/src/main.cpp \
  DSA_II_Case_Study_106/src/deduplication.cpp \
  -o DSA_II_Case_Study_106/dedup
```

### Run the Built-In Sample Demo
```bash
./DSA_II_Case_Study_106/dedup
```
This runs a 7-event hand-worked stream demonstrating retries, changed payloads, out-of-order arrival, duplicates beyond `W=60s`, Brute-Force oracle verification, and ID-only false drops.

### Run on a Custom Event File
Input lines follow `timestamp|event_id|payload` (lines starting with `#` are ignored):
```bash
./DSA_II_Case_Study_106/dedup path/to/events.txt 60
```
*(Optional second argument sets window size `W`; defaults to `60`.)*

---

## 4. How to Execute Test Cases

Run the automated test suite (`11` file-driven test cases + `1` 20,000-event stress test, all cross-checked against `expected_outputs.txt` and the independent Brute-Force oracle):
```bash
./DSA_II_Case_Study_106/dedup --test \
  DSA_II_Case_Study_106/tests/test_cases.txt \
  DSA_II_Case_Study_106/tests/expected_outputs.txt
```

---

## 5. How to Run Benchmarks & Regenerate Charts/Slides

### Compile and Execute Benchmarks
```bash
g++ -std=c++17 -O2 -Wall -Wextra \
  DSA_II_Case_Study_106/benchmarks/benchmark.cpp \
  DSA_II_Case_Study_106/src/deduplication.cpp \
  -o DSA_II_Case_Study_106/benchmarks/benchmark

./DSA_II_Case_Study_106/benchmarks/benchmark
```
This overwrites `DSA_II_Case_Study_106/benchmarks/raw_measurements.csv` and `DSA_II_Case_Study_106/benchmarks/results.csv` with fresh measured timings across $N \in \{1{,}000,\; 5{,}000,\; 10{,}000,\; 50{,}000,\; 100{,}000\}$ (5 trials each) plus scenario stress tests.

### Regenerate Performance Graph and Presentation
```bash
python3 DSA_II_Case_Study_106/benchmarks/generate_graph.py
python3 DSA_II_Case_Study_106/presentation/create_presentation.py
```

---

## 6. Key Measured Results ($N = 100{,}000$, Apple M4, `-O2`)

| Approach | Mean Time (ms) | Throughput (ev/s) | Aux Memory (KB) | Peak Structure Size | Correctness |
| :--- | ---: | ---: | ---: | ---: | :---: |
| **Hash Set (Primary)** | 11.183 | 8,948,175 | 8,999.7 | 70,106 | PASS |
| **Sort-and-Scan (Batch)** | 24.762 | 4,041,344 | 17,157.2 | 100,000 | PASS |
| **Bounded Window ($W=60\text{s}$)** | 19.396 | 5,176,125 | 138.3 | 769 | PASS |
