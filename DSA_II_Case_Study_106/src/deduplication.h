#ifndef DEDUPLICATION_H
#define DEDUPLICATION_H

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

/**
 * Represents a single event record produced by a distributed service.
 * Format in text files: timestamp|event_id|payload
 */
struct EventRecord {
    long long timestamp;     // Event timestamp (e.g., epoch seconds)
    std::string event_id;    // Event identifier (may repeat on retries or updates)
    std::string payload;     // Event payload / body

    bool operator==(const EventRecord& other) const {
        return timestamp == other.timestamp &&
               event_id == other.event_id &&
               payload == other.payload;
    }
};

/**
 * Composite Duplicate Key: (event_id, payload)
 *
 * Why composite?
 * - A distributed retry repeats the SAME event_id AND the SAME payload
 *   (sometimes with a new retry timestamp). That is an EXACT duplicate.
 * - Two records with the SAME event_id but DIFFERENT payloads represent
 *   distinct state changes/updates and MUST NOT be treated as duplicates.
 */
struct EventKey {
    std::string event_id;
    std::string payload;

    bool operator==(const EventKey& other) const {
        return event_id == other.event_id && payload == other.payload;
    }
};

/**
 * Custom hash functor for EventKey.
 * Uses Boost-style hash combining on separate fields instead of string
 * concatenation with a delimiter (which could cause delimiter collisions).
 */
struct EventKeyHash {
    std::size_t operator()(const EventKey& key) const {
        std::size_t h1 = std::hash<std::string>{}(key.event_id);
        std::size_t h2 = std::hash<std::string>{}(key.payload);
        // Combine hashes using golden ratio constant to reduce collisions
        return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
    }
};

/**
 * Holds the deduplicated output and diagnostic/performance metrics.
 */
struct DeduplicationResult {
    std::vector<EventRecord> unique_records;
    std::size_t input_count = 0;
    std::size_t unique_count = 0;
    std::size_t duplicate_count = 0;
    std::size_t same_id_diff_payload_count = 0;
    std::size_t out_of_order_count = 0;
    std::size_t evicted_count = 0;
    std::size_t late_beyond_window_count = 0;
    std::size_t operations_count = 0;
    std::size_t peak_structure_size = 0;
    std::size_t estimated_memory_bytes = 0;
};

/**
 * Approach A (Primary Algorithm): Hash Set Deduplication
 * - Uses std::unordered_set<EventKey, EventKeyHash> for O(1) average lookup/insert.
 * - Preserves First-Occurrence Rule in arrival order.
 * - Tracks IDs with changed payloads without falsely dropping them.
 */
DeduplicationResult deduplicateHashSet(const std::vector<EventRecord>& records);

/**
 * Approach B (Alternative Batch Algorithm): Sort-and-Scan Deduplication
 * - Attaches original arrival index to each record.
 * - Sorts by (event_id, payload, arrival_index) so identical keys become adjacent.
 * - Scans linearly and keeps only the earliest arrival_index in each group.
 * - Reconstructs original arrival order by sorting surviving records by arrival_index.
 */
DeduplicationResult deduplicateSortAndScan(const std::vector<EventRecord>& records);

/**
 * Approach C (Memory-Bounded Streaming Algorithm): Bounded Time-Window Deduplication
 * - Maintains active keys within a sliding window of `window_size` time units
 *   relative to the maximum timestamp observed so far (watermark).
 * - Evicts expired keys whose timestamp < watermark - window_size using a min-heap
 *   + hash map so out-of-order timestamps inside the window are also handled safely.
 * - Bounds auxiliary memory to the number of distinct active keys in the window.
 */
DeduplicationResult deduplicateBoundedWindow(const std::vector<EventRecord>& records,
                                             long long window_size);

/**
 * Baseline / Reference Oracle: Brute-Force O(n^2) Linear Scan
 * - Used as an independent correctness reference on small/medium inputs.
 */
DeduplicationResult deduplicateBruteForce(const std::vector<EventRecord>& records);

/**
 * Faulty Key Demonstration: ID-Only Deduplication
 * - Intentionally uses ONLY `event_id` as the key (ignoring `payload`).
 * - Used to demonstrate false duplicate decisions when payloads differ.
 */
DeduplicationResult deduplicateIdOnly(const std::vector<EventRecord>& records);

/**
 * Diagnostic helper: counts how many records in a deduplicated stream share
 * an event_id with another record that has a different payload.
 */
std::size_t countSameIdDifferentPayloads(const std::vector<EventRecord>& unique_records);

#endif // DEDUPLICATION_H
