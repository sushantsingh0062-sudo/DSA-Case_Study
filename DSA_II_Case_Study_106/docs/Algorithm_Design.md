# Algorithm Design Document: Event Log Deduplication at Scale

**Course:** Data Structures and Algorithm II (B.Tech CSE)  
**Case Study No.:** 106  
**Topic:** Hashing, Sorting, and Sliding Windows  

---

## 1. Problem Definition

A distributed microservice writes event records to a central log stream whenever requests are processed. Due to network timeouts and client/worker retries, identical event records are frequently emitted multiple times. At the same time, legitimate business state transitions (e.g., `CREATED` $\rightarrow$ `AUTHORIZED` $\rightarrow$ `CAPTURED`) reuse the same `event_id` with an updated `payload`.

**Objective:** Design, analyze, and compare algorithms that filter exact duplicate event records while:
1. Preserving records that share an `event_id` but carry a different `payload`.
2. Respecting a clear, deterministic occurrence tie-breaking rule.
3. Handling out-of-order arrivals, empty inputs, and memory limits at scale.

---

## 2. Duplicate Key Definition and Tie-Breaking Rule

### 2.1 Precise Composite Duplicate Key
We define the duplicate key as the ordered pair:
$$\text{Key}(e) = (e.\text{event\_id},\; e.\text{payload})$$

* **Why not `event_id` alone?** An `event_id`-only key treats `(EVT-101, status=INIT)` and `(EVT-101, status=PAID)` as duplicates, causing a **false duplicate decision** that silently drops valid state updates.
* **Why exclude `timestamp` from the key?** A retry emitted 5 seconds later carries a newer retry timestamp (`t=110` vs. `t=100`) for the exact same `(event_id, payload)`. Including `timestamp` in the key would fail to catch retries.
* **Why avoid naive string concatenation (`id + "|" + payload`)?** Delimiter concatenation causes false collisions if `event_id` or `payload` contains the delimiter (e.g., `("A|B", "C")` vs. `("A", "B|C")`). Our C++ implementation uses a structured `EventKey` with separate field equality (`==`) and Boost-style hash combination.

### 2.2 Selected Occurrence Rule: First-Occurrence in Arrival Order
* **Rule:** Among all records sharing the same `Key(e) = (event_id, payload)`, retain the **first occurrence** encountered in the input stream and discard all subsequent exact duplicates.
* **Why First-Occurrence?** In real-time log ingestion, downstream consumers process the first arrived event immediately without buffering the entire stream until end-of-file.
* **Out-of-Order Assumption:** If two exact retries arrive out of timestamp order (e.g., `t=320` arrives before `t=315`), the arrival-order First-Occurrence Rule keeps `t=320` (the first seen in stream order). In **Sort-and-Scan**, storing each record's `arrival_index` ensures identical output to **Hash Set**.

---

## 3. Input and Output Format

### 3.1 Input Format
A sequence of $n \ge 0$ event records ($n = 0$ is valid empty input). Each line in text files follows pipe-delimited format:
```text
timestamp|event_id|payload
```
* `timestamp`: 64-bit signed integer (`long long`), e.g., Unix epoch seconds.
* `event_id`: Non-empty string identifying the logical entity/event.
* `payload`: String representing the event body or state fields.

### 3.2 Output Format
* `unique_records`: Ordered list of surviving `EventRecord` items preserving first-occurrence arrival order.
* Diagnostic & performance metrics: `input_count`, `unique_count`, `duplicate_count`, `operations_count`, `peak_structure_size`, `estimated_memory_bytes`, `evicted_count`, `out_of_order_count`.

---

## 4. Constraints and Assumptions

1. **Stream Size ($n$):** $0 \le n \le 10^6+$ records; benchmarked up to $n = 100{,}000$ in memory.
2. **Bounded Window Size ($W$):** Non-negative integer time span $W \ge 0$ defining the active window $[\text{watermark} - W,\; \text{watermark}]$, where $\text{watermark} = \max_{j \le i} e_j.\text{timestamp}$.
3. **Late Arrival Handling (Bounded Window):** An out-of-order event whose timestamp is already older than $\text{watermark} - W$ cannot stay in the active window; it is emitted immediately if not currently active and counted under `late_beyond_window_count`.
4. **Uniform Hash Distribution Assumption:** Under `std::hash<std::string>` + hash combine, average lookup/insertion in `std::unordered_set` takes $O(1)$ expected time.

---

## 5. Data Structures Used

| Approach | Primary Data Structures | Purpose |
| :--- | :--- | :--- |
| **A. Hash Set (Primary)** | `std::unordered_set<EventKey, EventKeyHash>` + `std::vector<EventRecord>` | $O(1)$ expected membership testing over all seen composite keys `(event_id, payload)`. |
| **B. Sort-and-Scan (Alternative)** | `std::vector<IndexedRecord>` (`{record, arrival_index}`) + `std::sort` | Groups identical keys adjacently via $O(n \log n)$ comparison sorting, then restores arrival order. |
| **C. Bounded Time-Window** | `std::unordered_set<EventKey, EventKeyHash>` + `std::priority_queue` (min-heap on `timestamp`) | Tracks active keys in $[w - W, w]$ and evicts oldest timestamps first even under out-of-order arrivals. |
| **Baseline Oracle** | `std::vector<EventRecord>` + nested linear scan | Independent $O(n^2)$ reference oracle to verify correctness on small/medium tests. |

---

## 6. Pseudocode for All Approaches

### 6.1 Approach A: Hash Set Deduplication (Primary)
```text
Algorithm DeduplicateHashSet(records[0..n-1]):
    seen_keys <- empty HashSet of (event_id, payload)
    output    <- empty List of EventRecord

    for i <- 0 to n - 1:
        key <- (records[i].event_id, records[i].payload)
        if key not in seen_keys:
            seen_keys.insert(key)
            output.append(records[i])

    return output
```

### 6.2 Approach B: Sort-and-Scan Deduplication (Alternative)
```text
Algorithm DeduplicateSortAndScan(records[0..n-1]):
    if n == 0: return empty List

    items <- empty Array of (record, arrival_index)
    for i <- 0 to n - 1:
        items.append((records[i], i))

    // Sort by (event_id, payload, arrival_index)
    Sort(items, comparator = (a, b) -> lexicographical(a.event_id, a.payload, a.arrival_index))

    surviving <- [ items[0] ]
    for i <- 1 to n - 1:
        if items[i].event_id != items[i-1].event_id
           OR items[i].payload != items[i-1].payload:
            surviving.append(items[i])

    // Reconstruct original arrival order
    Sort(surviving, comparator = (a, b) -> a.arrival_index < b.arrival_index)
    return [ item.record for item in surviving ]
```

### 6.3 Approach C: Bounded Time-Window Deduplication
```text
Algorithm DeduplicateBoundedWindow(records[0..n-1], W):
    if n == 0: return empty List

    active_keys <- empty HashSet of (event_id, payload)
    expiry_heap <- empty MinHeap of (timestamp, key) ordered by timestamp
    output      <- empty List
    watermark   <- records[0].timestamp

    for i <- 0 to n - 1:
        rec <- records[i]
        watermark <- max(watermark, rec.timestamp)

        // Evict keys outside [watermark - W, watermark]
        while expiry_heap is not empty AND (watermark - expiry_heap.top().timestamp > W):
            expired <- expiry_heap.pop()
            active_keys.erase(expired.key)

        key <- (rec.event_id, rec.payload)
        if key not in active_keys:
            output.append(rec)
            if watermark - rec.timestamp <= W:
                active_keys.insert(key)
                expiry_heap.push((rec.timestamp, key))

    return output
```

---

## 7. Correctness Explanation and Invariants

### 7.1 Correctness Reasoning
* **Hash Set & Sort-and-Scan:** Both compute the exact same mathematical relation: the sequence of records $e_i$ such that there exists no $j < i$ with $\text{Key}(e_j) = \text{Key}(e_i)$. Hash Set achieves this online via membership checks; Sort-and-Scan achieves it offline by placing identical keys together in ascending `arrival_index` order, keeping the minimum `arrival_index` per group, and sorting survivors back by `arrival_index`.
* **Bounded Time-Window:** Enforces exact first-occurrence deduplication across any contiguous window of width $W$ relative to the stream watermark, trading exact global recall beyond $W$ for strictly bounded $O(K_W)$ memory (where $K_W$ is the peak number of unique active keys within any $W$-unit window).

### 7.2 Four Formal Correctness Invariants

1. **Invariant 1 (Conservation of Count):**  
   For every execution across all algorithms on input of size $n$:
   $$\text{unique\_count} + \text{duplicate\_count} = n$$
   Every input record is partitioned cleanly into either retained output or discarded duplicates; no record is lost or duplicated during processing.

2. **Invariant 2 (Key Uniqueness & Payload Preservation — Hash Set / Sort-and-Scan):**  
   At every step $i$, all elements currently in `output` have pairwise distinct composite keys:
   $$\forall a, b \in \text{output},\; a \neq b \implies (a.\text{event\_id}, a.\text{payload}) \neq (b.\text{event\_id}, b.\text{payload})$$
   Conversely, any two records sharing `event_id` with different `payload` have distinct composite keys and are both preserved.

3. **Invariant 3 (First-Occurrence Arrival Order):**  
   For every surviving record $r_k$ in `output` originating at input index $\text{idx}(r_k)$:
   * $\text{idx}(r_0) < \text{idx}(r_1) < \dots < \text{idx}(r_{u-1})$ (strictly increasing arrival order), and
   * $\text{idx}(r_k) = \min \{ i \in [0, n-1] \mid \text{Key}(e_i) = \text{Key}(r_k) \}$.

4. **Invariant 4 (Bounded Window Active Set Consistency):**  
   In Approach C, immediately after processing each event $i$ (and performing evictions), every entry $(t, k) \in \text{expiry\_heap}$ satisfies:
   $$\text{watermark}_i - W \le t \le \text{watermark}_i \quad \text{and} \quad |\text{active\_keys}| = |\text{expiry\_heap}| \le K_W$$
   ensuring no expired key remains in memory and heap/set sizes stay synchronized.

---

## 8. Complexity Analysis (Best, Average, Worst Case)

Let $n$ = total input records, $u \le n$ = total distinct composite keys, and $K_W \le u$ = maximum distinct active keys within any window of width $W$. Assume bounded average key length $L$.

| Approach | Best-Case Time | Average-Case Time | Worst-Case Time | Space Complexity |
| :--- | :--- | :--- | :--- | :--- |
| **A. Hash Set (Primary)** | $\Omega(n)$ (all duplicates of 1 key or uniform hashing) | $\Theta(n)$ | $O(n^2)$ (adversarial hash collisions into 1 bucket) | $O(u)$ |
| **B. Sort-and-Scan** | $\Omega(n \log n)$ (comparison sort lower bound; `std::sort` introsort) | $\Theta(n \log n)$ | $O(n \log n)$ (guaranteed by introsort) | $O(n)$ (stores all $n$ indexed records before scan) |
| **C. Bounded Window** | $\Omega(n)$ (steady stream, $O(1)$ amortized heap ops when $K_W$ is small) | $\Theta(n \log K_W)$ | $O(n \log K_W + n^2)$ (adversarial hash collisions + burst inside $W$) | $O(K_W)$ (bounded by window size, independent of $n$ for steady streams) |
| **Baseline Brute-Force** | $\Omega(n)$ (all $n$ records identical -> `unique_records` size stays 1) | $\Theta(n \cdot u)$ | $O(n^2)$ (all $n$ records unique) | $O(u)$ |

### Key Analytical Takeaways
* **Why does Hash Set beat Sort-and-Scan in time?** Hash Set avoids the $\Omega(n \log n)$ sorting bottleneck and avoids buffering all $n$ records simultaneously ($O(u)$ vs. $O(n)$ space).
* **When is Sort-and-Scan preferable?** When strict worst-case $O(n \log n)$ determinism is required against adversarial hash-flooding inputs, or in offline disk/batch pipelines where data must be sorted anyway.
* **When is Bounded Time-Window preferable?** For unbounded or high-volume streams where duplicates only occur within a finite retry SLA $W$ (e.g., 60 seconds), reducing memory from unbounded $O(u)$ to constant $O(K_W)$ for steady arrival rates.
