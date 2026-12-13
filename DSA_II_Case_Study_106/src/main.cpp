#include "deduplication.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Trim whitespace from both ends of a string
std::string trim(const std::string& s) {
    std::size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "";
    }
    std::size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

// Parse one line of format: timestamp|event_id|payload
bool parseEventLine(const std::string& line, EventRecord& out) {
    std::size_t first_sep = line.find('|');
    if (first_sep == std::string::npos) {
        return false;
    }
    std::size_t second_sep = line.find('|', first_sep + 1);
    if (second_sep == std::string::npos) {
        return false;
    }

    std::string ts_str = trim(line.substr(0, first_sep));
    std::string id_str = trim(line.substr(first_sep + 1, second_sep - first_sep - 1));
    std::string payload_str = trim(line.substr(second_sep + 1));

    if (ts_str.empty() || id_str.empty()) {
        return false;
    }

    try {
        std::size_t idx = 0;
        long long ts = std::stoll(ts_str, &idx);
        if (idx != ts_str.size()) {
            return false;
        }
        out.timestamp = ts;
        out.event_id = id_str;
        out.payload = payload_str;
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<EventRecord> loadEventsFromFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "Error: Could not open input file: " << path << "\n";
        std::exit(1);
    }

    std::vector<EventRecord> records;
    std::string line;
    std::size_t line_no = 0;
    while (std::getline(in, line)) {
        line_no++;
        std::string cleaned = trim(line);
        if (cleaned.empty() || cleaned[0] == '#') {
            continue;
        }
        EventRecord rec;
        if (parseEventLine(cleaned, rec)) {
            records.push_back(rec);
        } else {
            std::cerr << "Warning: Skipping malformed line " << line_no
                      << ": " << cleaned << "\n";
        }
    }
    return records;
}

void printResultSummary(const std::string& name, const DeduplicationResult& res) {
    std::size_t same_id_diff_payload = countSameIdDifferentPayloads(res.unique_records);
    std::cout << "------------------------------------------------------------\n";
    std::cout << "Algorithm: " << name << "\n";
    std::cout << "  Input records             : " << res.input_count << "\n";
    std::cout << "  Unique records kept       : " << res.unique_count << "\n";
    std::cout << "  Duplicates removed        : " << res.duplicate_count << "\n";
    std::cout << "  Same-ID diff-payload kept : " << same_id_diff_payload << "\n";
    std::cout << "  Out-of-order events       : " << res.out_of_order_count << "\n";
    std::cout << "  Window evictions          : " << res.evicted_count << "\n";
    std::cout << "  Late beyond window        : " << res.late_beyond_window_count << "\n";
    std::cout << "  Key operations count      : " << res.operations_count << "\n";
    std::cout << "  Peak structure size       : " << res.peak_structure_size << "\n";
    std::cout << "  Est. aux memory (bytes)   : " << res.estimated_memory_bytes << "\n";
}

void printRecords(const std::vector<EventRecord>& records, std::size_t limit = 20) {
    if (records.empty()) {
        std::cout << "  (empty)\n";
        return;
    }
    std::size_t count = std::min(records.size(), limit);
    for (std::size_t i = 0; i < count; ++i) {
        std::cout << "  [" << i << "] " << records[i].timestamp << "|"
                  << records[i].event_id << "|" << records[i].payload << "\n";
    }
    if (records.size() > limit) {
        std::cout << "  ... (" << (records.size() - limit) << " more records)\n";
    }
}

void runComparison(const std::vector<EventRecord>& records, long long window_size) {
    std::cout << "============================================================\n";
    std::cout << "DSA-II Case Study 106: Event Log Deduplication at Scale\n";
    std::cout << "Composite Key: (event_id, payload) | Rule: First Occurrence\n";
    std::cout << "Bounded Window Size: " << window_size << " time units\n";

    DeduplicationResult hash_res = deduplicateHashSet(records);
    DeduplicationResult sort_res = deduplicateSortAndScan(records);
    DeduplicationResult win_res = deduplicateBoundedWindow(records, window_size);
    DeduplicationResult id_only_res = deduplicateIdOnly(records);

    printResultSummary("Approach A: Hash Set (Primary)", hash_res);
    printResultSummary("Approach B: Sort-and-Scan (Alternative)", sort_res);
    printResultSummary("Approach C: Bounded Time-Window", win_res);
    printResultSummary("Faulty Key Demo: ID-Only (Unsuitable Key)", id_only_res);

    std::cout << "------------------------------------------------------------\n";
    bool hash_matches_sort = (hash_res.unique_records == sort_res.unique_records);
    std::cout << "Hash Set == Sort-and-Scan? : " << (hash_matches_sort ? "YES" : "NO") << "\n";

    if (records.size() <= 10000) {
        DeduplicationResult oracle_res = deduplicateBruteForce(records);
        bool oracle_ok = (hash_res.unique_records == oracle_res.unique_records) &&
                         (sort_res.unique_records == oracle_res.unique_records);
        std::cout << "Matches Brute-Force Oracle?: " << (oracle_ok ? "YES" : "NO") << "\n";
    }

    if (id_only_res.unique_count < hash_res.unique_count) {
        std::cout << "False duplicate drops by ID-only key: "
                  << (hash_res.unique_count - id_only_res.unique_count) << " record(s)!\n";
    }

    std::cout << "\nDeduplicated Output (Hash Set / Sort-and-Scan):\n";
    printRecords(hash_res.unique_records);

    std::cout << "\nDeduplicated Output (Bounded Time-Window W=" << window_size << "):\n";
    printRecords(win_res.unique_records);
    std::cout << "============================================================\n";
}

// Structures for structured test suite runner
struct TestCase {
    std::string name;
    long long window_size = 60;
    std::vector<EventRecord> inputs;
};

struct ExpectedOutput {
    std::vector<EventRecord> exact_expected;
    std::vector<EventRecord> window_expected;
};

std::vector<TestCase> parseTestCases(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "Error: Cannot open test cases file: " << path << "\n";
        std::exit(1);
    }

    std::vector<TestCase> cases;
    std::string line;
    TestCase current;
    bool in_case = false;

    while (std::getline(in, line)) {
        std::string cleaned = trim(line);
        if (cleaned.empty() || cleaned[0] == '#') {
            continue;
        }
        if (cleaned.rfind("=== TEST:", 0) == 0) {
            if (in_case) {
                cases.push_back(current);
            }
            current = TestCase{};
            in_case = true;

            std::size_t pipe_pos = cleaned.find('|');
            std::size_t end_pos = cleaned.rfind("===");
            if (pipe_pos != std::string::npos) {
                current.name = trim(cleaned.substr(9, pipe_pos - 9));
                std::size_t win_pos = cleaned.find("WINDOW:", pipe_pos);
                if (win_pos != std::string::npos) {
                    std::string win_str = trim(cleaned.substr(win_pos + 7, end_pos - (win_pos + 7)));
                    current.window_size = std::stoll(win_str);
                }
            } else {
                current.name = trim(cleaned.substr(9, end_pos - 9));
            }
        } else if (in_case) {
            if (cleaned == "(EMPTY)") {
                continue;
            }
            EventRecord rec;
            if (parseEventLine(cleaned, rec)) {
                current.inputs.push_back(rec);
            } else {
                std::cerr << "Invalid test input line in " << current.name
                          << ": " << cleaned << "\n";
                std::exit(1);
            }
        }
    }
    if (in_case) {
        cases.push_back(current);
    }
    return cases;
}

std::map<std::string, ExpectedOutput> parseExpectedOutputs(const std::string& path) {
    std::ifstream in(path);
    if (!in) {
        std::cerr << "Error: Cannot open expected outputs file: " << path << "\n";
        std::exit(1);
    }

    std::map<std::string, ExpectedOutput> expected;
    std::string line;
    std::string current_name;
    std::string section;

    while (std::getline(in, line)) {
        std::string cleaned = trim(line);
        if (cleaned.empty()) {
            continue;
        }
        if (cleaned.rfind("=== TEST:", 0) == 0) {
            std::size_t end_pos = cleaned.rfind("===");
            current_name = trim(cleaned.substr(9, end_pos - 9));
            expected[current_name] = ExpectedOutput{};
            section.clear();
        } else if (cleaned == "# HASH_SET_AND_SORT_SCAN") {
            section = "EXACT";
        } else if (cleaned == "# BOUNDED_WINDOW") {
            section = "WINDOW";
        } else if (cleaned[0] == '#') {
            continue;
        } else if (!current_name.empty()) {
            if (cleaned == "(EMPTY)") {
                continue;
            }
            EventRecord rec;
            if (!parseEventLine(cleaned, rec)) {
                std::cerr << "Invalid expected output line in " << current_name
                          << ": " << cleaned << "\n";
                std::exit(1);
            }
            if (section == "EXACT") {
                expected[current_name].exact_expected.push_back(rec);
            } else if (section == "WINDOW") {
                expected[current_name].window_expected.push_back(rec);
            }
        }
    }
    return expected;
}

int runTestSuite(const std::string& tests_path, const std::string& expected_path) {
    std::vector<TestCase> cases = parseTestCases(tests_path);
    std::map<std::string, ExpectedOutput> expected_map = parseExpectedOutputs(expected_path);

    if (cases.empty()) {
        std::cerr << "Error: No test cases found in " << tests_path << "\n";
        return 1;
    }

    std::size_t passed = 0;
    std::size_t failed = 0;

    std::cout << "Running " << cases.size() << " test cases...\n";
    for (const auto& tc : cases) {
        auto exp_it = expected_map.find(tc.name);
        if (exp_it == expected_map.end()) {
            std::cerr << "[FAIL] " << tc.name << ": Missing expected output entry.\n";
            failed++;
            continue;
        }

        const ExpectedOutput& exp = exp_it->second;
        DeduplicationResult hash_res = deduplicateHashSet(tc.inputs);
        DeduplicationResult sort_res = deduplicateSortAndScan(tc.inputs);
        DeduplicationResult win_res = deduplicateBoundedWindow(tc.inputs, tc.window_size);
        DeduplicationResult oracle_res = deduplicateBruteForce(tc.inputs);

        bool ok_hash = (hash_res.unique_records == exp.exact_expected);
        bool ok_sort = (sort_res.unique_records == exp.exact_expected);
        bool ok_win = (win_res.unique_records == exp.window_expected);
        bool ok_oracle = (oracle_res.unique_records == hash_res.unique_records) &&
                         (oracle_res.unique_records == sort_res.unique_records);

        // Additional invariant checks
        bool invariant_counts =
            (hash_res.unique_count + hash_res.duplicate_count == hash_res.input_count) &&
            (sort_res.unique_count + sort_res.duplicate_count == sort_res.input_count) &&
            (win_res.unique_count + win_res.duplicate_count == win_res.input_count);

        if (ok_hash && ok_sort && ok_win && ok_oracle && invariant_counts) {
            std::cout << "[PASS] " << tc.name
                      << " (in=" << tc.inputs.size()
                      << ", exact_unique=" << hash_res.unique_count
                      << ", window_unique=" << win_res.unique_count
                      << ", oracle_verified=YES)\n";
            passed++;
        } else {
            std::cout << "[FAIL] " << tc.name
                      << " (hash=" << ok_hash
                      << ", sort=" << ok_sort
                      << ", win=" << ok_win
                      << ", oracle=" << ok_oracle
                      << ", counts=" << invariant_counts << ")\n";
            failed++;
        }
    }

    // Large synthetic stress test + boundary invariant test (e.g., 20,000 events)
    std::vector<EventRecord> large_input;
    large_input.reserve(20000);
    for (int i = 0; i < 20000; ++i) {
        int id_num = i % 5000; // 4x repetition -> 5,000 unique keys
        long long ts = 1000 + (i / 5000) * 100 + (id_num % 50);
        large_input.push_back(EventRecord{
            ts,
            "EVT-" + std::to_string(id_num),
            "payload=" + std::to_string(id_num % 100)
        });
    }
    DeduplicationResult large_hash = deduplicateHashSet(large_input);
    DeduplicationResult large_sort = deduplicateSortAndScan(large_input);
    DeduplicationResult large_win = deduplicateBoundedWindow(large_input, 60);

    bool large_ok = (large_hash.unique_records == large_sort.unique_records) &&
                    (large_hash.unique_count == 5000) &&
                    (large_hash.duplicate_count == 15000) &&
                    (large_win.unique_count + large_win.duplicate_count == 20000) &&
                    (large_win.peak_structure_size <= large_hash.peak_structure_size);

    if (large_ok) {
        std::cout << "[PASS] TC_LARGE_20000 (in=20000, exact_unique="
                  << large_hash.unique_count << ", window_unique="
                  << large_win.unique_count << ", peak_window="
                  << large_win.peak_structure_size << ")\n";
        passed++;
    } else {
        std::cout << "[FAIL] TC_LARGE_20000\n";
        failed++;
    }

    std::cout << "------------------------------------------------------------\n";
    std::cout << "Summary: " << passed << " passed, " << failed << " failed.\n";
    return (failed == 0) ? 0 : 1;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 4 && std::string(argv[1]) == "--test") {
        return runTestSuite(argv[2], argv[3]);
    }

    if (argc >= 2 && std::string(argv[1]) == "--help") {
        std::cout << "Usage:\n"
                  << "  " << argv[0] << "                          (Run built-in sample demo)\n"
                  << "  " << argv[0] << " <events_file> [window]   (Deduplicate file)\n"
                  << "  " << argv[0] << " --test <tests> <expect>  (Run full test suite)\n";
        return 0;
    }

    if (argc >= 2) {
        long long window_size = 60;
        if (argc >= 3) {
            window_size = std::stoll(argv[2]);
        }
        std::vector<EventRecord> records = loadEventsFromFile(argv[1]);
        runComparison(records, window_size);
        return 0;
    }

    // Default hand-worked demonstration covering retries, changed payload,
    // out-of-order arrivals, and duplicates beyond the 60s time window.
    std::vector<EventRecord> demo = {
        {100, "EVT-101", "status=INIT;amt=500"},
        {105, "EVT-102", "status=INIT;amt=250"},
        {110, "EVT-101", "status=INIT;amt=500"},     // Exact duplicate (retry)
        {112, "EVT-101", "status=PAID;amt=500"},     // Same ID, different payload (keep!)
        {108, "EVT-103", "status=INIT;amt=100"},     // Out-of-order arrival
        {120, "EVT-103", "status=INIT;amt=100"},     // Duplicate of out-of-order event
        {190, "EVT-102", "status=INIT;amt=250"}      // Duplicate beyond W=60s window
    };
    runComparison(demo, 60);
    return 0;
}
