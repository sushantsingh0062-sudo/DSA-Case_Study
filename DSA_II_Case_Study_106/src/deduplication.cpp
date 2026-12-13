#include "deduplication.h"

#include <algorithm>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace {

// Helper to estimate bytes used by a std::string deterministically across copies
std::size_t estimateStringBytes(const std::string& s) {
    return sizeof(std::string) + s.size();
}

std::size_t estimateKeyBytes(const EventKey& key) {
    return estimateStringBytes(key.event_id) + estimateStringBytes(key.payload);
}

// Helper for Sort-and-Scan to preserve original arrival index
struct IndexedRecord {
    EventRecord record;
    std::size_t arrival_index;
};

// Helper for Bounded Time-Window min-heap eviction
struct WindowHeapEntry {
    long long timestamp;
    EventKey key;
};

struct WindowHeapCompare {
    bool operator()(const WindowHeapEntry& a, const WindowHeapEntry& b) const {
        // Min-heap: smallest timestamp at the top
        return a.timestamp > b.timestamp;
    }
};

} // namespace

DeduplicationResult deduplicateHashSet(const std::vector<EventRecord>& records) {
    DeduplicationResult result;
    result.input_count = records.size();

    if (records.empty()) {
        return result;
    }

    // Stores unique composite keys (event_id, payload) seen so far.
    std::unordered_set<EventKey, EventKeyHash> seen_keys;

    std::size_t stored_key_bytes = 0;
    long long max_ts_seen = records[0].timestamp;

    for (std::size_t i = 0; i < records.size(); ++i) {
        const EventRecord& rec = records[i];

        if (i > 0 && rec.timestamp < max_ts_seen) {
            result.out_of_order_count++;
        }
        if (rec.timestamp > max_ts_seen) {
            max_ts_seen = rec.timestamp;
        }

        EventKey key{rec.event_id, rec.payload};
        result.operations_count++; // 1 hash lookup/insertion on seen_keys

        // Insert into hash set; returns {iterator, inserted_bool}
        auto inserted = seen_keys.insert(key);
        if (inserted.second) {
            // First occurrence of this (event_id, payload) pair
            result.unique_records.push_back(rec);
            stored_key_bytes += estimateKeyBytes(key) + 24; // ~24B unordered_set node overhead
        } else {
            // Exact duplicate (same event_id and same payload) -> drop
            result.duplicate_count++;
        }

        if (seen_keys.size() > result.peak_structure_size) {
            result.peak_structure_size = seen_keys.size();
        }
    }

    result.unique_count = result.unique_records.size();
    result.estimated_memory_bytes =
        stored_key_bytes + seen_keys.bucket_count() * sizeof(void*);
    return result;
}

DeduplicationResult deduplicateSortAndScan(const std::vector<EventRecord>& records) {
    DeduplicationResult result;
    result.input_count = records.size();

    if (records.empty()) {
        return result;
    }

    // Step 1: Copy records with their original arrival index
    std::vector<IndexedRecord> items;
    items.reserve(records.size());

    long long max_ts_seen = records[0].timestamp;
    std::size_t total_record_bytes = 0;

    for (std::size_t i = 0; i < records.size(); ++i) {
        if (i > 0 && records[i].timestamp < max_ts_seen) {
            result.out_of_order_count++;
        }
        if (records[i].timestamp > max_ts_seen) {
            max_ts_seen = records[i].timestamp;
        }
        items.push_back(IndexedRecord{records[i], i});
        total_record_bytes += sizeof(IndexedRecord) +
                              records[i].event_id.size() +
                              records[i].payload.size();
    }

    result.peak_structure_size = items.size();

    // Step 2: Sort by (event_id, payload, arrival_index)
    // Grouping identical keys together and placing the earliest arrival first
    std::sort(items.begin(), items.end(),
              [&result](const IndexedRecord& a, const IndexedRecord& b) {
                  result.operations_count++; // Count comparison operation
                  if (a.record.event_id != b.record.event_id) {
                      return a.record.event_id < b.record.event_id;
                  }
                  if (a.record.payload != b.record.payload) {
                      return a.record.payload < b.record.payload;
                  }
                  return a.arrival_index < b.arrival_index;
              });

    // Step 3: Linear scan to keep only the first occurrence in each key group
    std::vector<IndexedRecord> surviving;
    surviving.reserve(items.size());

    surviving.push_back(items[0]);
    result.operations_count++;

    for (std::size_t i = 1; i < items.size(); ++i) {
        result.operations_count++; // Adjacent comparison
        const EventRecord& prev = items[i - 1].record;
        const EventRecord& curr = items[i].record;

        if (curr.event_id == prev.event_id && curr.payload == prev.payload) {
            // Exact duplicate -> skip
            result.duplicate_count++;
        } else {
            // New unique (event_id, payload) pair
            if (curr.event_id == prev.event_id && curr.payload != prev.payload) {
                result.same_id_diff_payload_count++;
            }
            surviving.push_back(items[i]);
        }
    }

    // Step 4: Reconstruct original arrival order using arrival_index
    std::sort(surviving.begin(), surviving.end(),
              [&result](const IndexedRecord& a, const IndexedRecord& b) {
                  result.operations_count++;
                  return a.arrival_index < b.arrival_index;
              });

    result.unique_records.reserve(surviving.size());
    for (const auto& item : surviving) {
        result.unique_records.push_back(item.record);
    }

    result.unique_count = result.unique_records.size();
    result.estimated_memory_bytes =
        total_record_bytes + surviving.capacity() * sizeof(IndexedRecord);
    return result;
}

DeduplicationResult deduplicateBoundedWindow(const std::vector<EventRecord>& records,
                                             long long window_size) {
    DeduplicationResult result;
    result.input_count = records.size();

    if (records.empty()) {
        return result;
    }
    if (window_size < 0) {
        window_size = 0;
    }

    // Active keys currently inside [watermark - window_size, watermark]
    std::unordered_set<EventKey, EventKeyHash> active_keys;
    // Min-heap ordered by timestamp so oldest keys are evicted first
    std::priority_queue<WindowHeapEntry, std::vector<WindowHeapEntry>, WindowHeapCompare>
        expiry_heap;

    std::size_t current_key_bytes = 0;
    std::size_t peak_key_bytes = 0;
    std::size_t peak_bucket_bytes = 0;

    long long watermark = records[0].timestamp;

    for (std::size_t i = 0; i < records.size(); ++i) {
        const EventRecord& rec = records[i];

        if (i > 0 && rec.timestamp < watermark) {
            result.out_of_order_count++;
        }
        if (rec.timestamp > watermark) {
            watermark = rec.timestamp;
        }

        // Evict all keys older than (watermark - window_size)
        while (!expiry_heap.empty() &&
               (watermark - expiry_heap.top().timestamp > window_size)) {
            WindowHeapEntry expired = expiry_heap.top();
            expiry_heap.pop();
            result.operations_count++; // Heap pop + hash erase

            auto it = active_keys.find(expired.key);
            if (it != active_keys.end()) {
                current_key_bytes -= (estimateKeyBytes(expired.key) + 24);
                active_keys.erase(it);
                result.evicted_count++;
            }
        }

        EventKey key{rec.event_id, rec.payload};
        result.operations_count++; // Active window hash lookup

        if (active_keys.find(key) != active_keys.end()) {
            // Exact duplicate seen within the active time window -> drop
            result.duplicate_count++;
        } else {
            // Not currently in active window -> emit record
            result.unique_records.push_back(rec);

            // Only retain in active window if not already expired relative to watermark
            if (watermark - rec.timestamp <= window_size) {
                active_keys.insert(key);
                expiry_heap.push(WindowHeapEntry{rec.timestamp, key});
                current_key_bytes += (estimateKeyBytes(key) + 24);
                result.operations_count++; // Insert + heap push
            } else {
                // Late out-of-order record whose timestamp is already beyond window
                result.late_beyond_window_count++;
            }
        }

        if (active_keys.size() > result.peak_structure_size) {
            result.peak_structure_size = active_keys.size();
        }
        if (current_key_bytes > peak_key_bytes) {
            peak_key_bytes = current_key_bytes;
        }
        std::size_t bucket_bytes = active_keys.bucket_count() * sizeof(void*) +
                                   expiry_heap.size() * sizeof(WindowHeapEntry);
        if (bucket_bytes > peak_bucket_bytes) {
            peak_bucket_bytes = bucket_bytes;
        }
    }

    result.unique_count = result.unique_records.size();
    result.estimated_memory_bytes = peak_key_bytes + peak_bucket_bytes;
    return result;
}

DeduplicationResult deduplicateBruteForce(const std::vector<EventRecord>& records) {
    DeduplicationResult result;
    result.input_count = records.size();

    if (records.empty()) {
        return result;
    }

    long long max_ts_seen = records[0].timestamp;

    for (std::size_t i = 0; i < records.size(); ++i) {
        const EventRecord& rec = records[i];
        if (i > 0 && rec.timestamp < max_ts_seen) {
            result.out_of_order_count++;
        }
        if (rec.timestamp > max_ts_seen) {
            max_ts_seen = rec.timestamp;
        }

        bool is_duplicate = false;
        bool same_id_diff_payload = false;

        // Linear scan over all previously accepted unique records: O(n^2) total
        for (std::size_t j = 0; j < result.unique_records.size(); ++j) {
            result.operations_count++;
            if (result.unique_records[j].event_id == rec.event_id) {
                if (result.unique_records[j].payload == rec.payload) {
                    is_duplicate = true;
                    break;
                } else {
                    same_id_diff_payload = true;
                }
            }
        }

        if (is_duplicate) {
            result.duplicate_count++;
        } else {
            if (same_id_diff_payload) {
                result.same_id_diff_payload_count++;
            }
            result.unique_records.push_back(rec);
        }
    }

    result.unique_count = result.unique_records.size();
    result.peak_structure_size = result.unique_records.size();
    result.estimated_memory_bytes = result.unique_records.size() * sizeof(EventRecord);
    return result;
}

DeduplicationResult deduplicateIdOnly(const std::vector<EventRecord>& records) {
    DeduplicationResult result;
    result.input_count = records.size();

    std::unordered_set<std::string> seen_ids;
    for (const auto& rec : records) {
        result.operations_count++;
        if (seen_ids.insert(rec.event_id).second) {
            result.unique_records.push_back(rec);
        } else {
            // WARNING: Drops any event with the same ID, even if payload changed!
            result.duplicate_count++;
        }
        if (seen_ids.size() > result.peak_structure_size) {
            result.peak_structure_size = seen_ids.size();
        }
    }

    result.unique_count = result.unique_records.size();
    result.estimated_memory_bytes =
        seen_ids.size() * (sizeof(std::string) + 24) +
        seen_ids.bucket_count() * sizeof(void*);
    return result;
}

std::size_t countSameIdDifferentPayloads(const std::vector<EventRecord>& unique_records) {
    std::unordered_map<std::string, std::string> first_payload_by_id;
    std::unordered_set<EventKey, EventKeyHash> seen_keys;
    std::size_t count = 0;
    for (const auto& rec : unique_records) {
        EventKey key{rec.event_id, rec.payload};
        if (!seen_keys.insert(key).second) {
            continue; // Same ID and same payload (e.g., re-emitted beyond window)
        }
        auto it = first_payload_by_id.find(rec.event_id);
        if (it == first_payload_by_id.end()) {
            first_payload_by_id.emplace(rec.event_id, rec.payload);
        } else if (it->second != rec.payload) {
            count++;
        }
    }
    return count;
}
