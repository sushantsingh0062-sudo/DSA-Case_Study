#include "../src/deduplication.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

/**
 * Generates a reproducible synthetic distributed service event log of size `n`.
 * Mix:
 *   - ~60% fresh unique events
 *   - ~25% exact retry duplicates within 1..30s (inside W=60s)
 *   - ~10% same event_id with changed payload (state update, NOT a duplicate)
 *   - ~5%  exact duplicates delayed by 90..150s (beyond W=60s)
 *   - Slight out-of-order timestamp jitter (-3s..+3s) on ~15% of records
 */
std::vector<EventRecord> generateWorkload(std::size_t n, std::uint64_t seed) {
  std::mt19937_64 rng(seed);
  std::uniform_int_distribution<int> pct(0, 99);
  std::uniform_int_distribution<int> jitter(-3, 3);
  std::uniform_int_distribution<int> short_delay(1, 30);

  std::vector<EventRecord> records;
  records.reserve(n);

  std::vector<EventRecord> history;
  history.reserve(n);

  long long base_ts = 1000000;
  std::size_t next_id = 1;

  for (std::size_t i = 0; i < n; ++i) {
    // Advance time ~1 second every 20 events (realistic sustained stream rate)
    long long current_ts = base_ts + static_cast<long long>(i / 20);
    int roll = pct(rng);

    if (history.empty() || roll < 60) {
      // Fresh unique event
      long long ts = current_ts + (pct(rng) < 15 ? jitter(rng) : 0);
      EventRecord rec{ts, "EVT-" + std::to_string(next_id++),
                      "svc=orders;status=CREATED;ver=1;amt=" +
                          std::to_string((i * 37) % 1000)};
      records.push_back(rec);
      history.push_back(rec);
    } else if (roll < 85) {
      // Exact retry duplicate of a recent event (within short window)
      std::size_t lookback = std::min<std::size_t>(history.size(), 400);
      std::uniform_int_distribution<std::size_t> pick(history.size() - lookback,
                                                      history.size() - 1);
      EventRecord dup = history[pick(rng)];
      dup.timestamp = std::max(dup.timestamp + short_delay(rng), current_ts);
      records.push_back(dup);
    } else if (roll < 95 || (current_ts - base_ts < 90)) {
      // Same event_id, DIFFERENT payload (must be kept, not falsely
      // deduplicated)
      std::size_t lookback = std::min<std::size_t>(history.size(), 1000);
      std::uniform_int_distribution<std::size_t> pick(history.size() - lookback,
                                                      history.size() - 1);
      EventRecord upd = history[pick(rng)];
      upd.timestamp = current_ts;
      upd.payload =
          "svc=orders;status=UPDATED;ver=" + std::to_string((i % 9) + 2) +
          ";amt=" + std::to_string((i * 53) % 1000);
      records.push_back(upd);
      history.push_back(upd);
    } else {
      // Exact duplicate arriving beyond the 60s window (at current stream time)
      // Pick an older event from at least ~1800 events (~90s) earlier
      std::size_t max_idx = (history.size() > 1800) ? history.size() - 1800 : 0;
      std::uniform_int_distribution<std::size_t> pick(0, max_idx);
      EventRecord old_dup = history[pick(rng)];
      old_dup.timestamp = current_ts;
      records.push_back(old_dup);
    }
  }
  return records;
}

std::vector<EventRecord> generateAllUniqueWorkload(std::size_t n) {
  std::vector<EventRecord> records;
  records.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    records.push_back(EventRecord{1000000 + static_cast<long long>(i / 20),
                                  "UNIQ-" + std::to_string(i),
                                  "svc=telemetry;seq=" + std::to_string(i)});
  }
  return records;
}

std::vector<EventRecord> generateBurstSingleWindowWorkload(std::size_t n) {
  std::vector<EventRecord> records;
  records.reserve(n);
  for (std::size_t i = 0; i < n; ++i) {
    // All events fall inside [1000000, 1000030], inside W=60s
    records.push_back(EventRecord{1000000 + static_cast<long long>(i % 30),
                                  "BURST-" + std::to_string(i),
                                  "svc=burst;seq=" + std::to_string(i)});
  }
  return records;
}

struct TrialRecord {
  std::size_t input_size;
  std::string approach;
  int trial;
  double time_ms;
  double throughput_eps;
  std::size_t memory_bytes;
  double memory_kb;
  std::size_t peak_structure_size;
  std::size_t operations_count;
  std::size_t unique_count;
  std::size_t duplicate_count;
  std::string correctness;
};

template <typename Fn>
TrialRecord runSingleTrial(std::size_t n, const std::string &approach,
                           int trial, Fn &&fn,
                           const std::vector<EventRecord> &reference_exact,
                           bool check_exact_match) {
  auto t0 = Clock::now();
  DeduplicationResult res = fn();
  auto t1 = Clock::now();

  double time_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  double throughput_eps =
      (time_ms > 0.0) ? (static_cast<double>(n) / (time_ms / 1000.0)) : 0.0;

  bool count_ok = (res.unique_count + res.duplicate_count == res.input_count);
  bool exact_ok = !check_exact_match || (res.unique_records == reference_exact);
  std::string status = (count_ok && exact_ok) ? "PASS" : "FAIL";

  return TrialRecord{n,
                     approach,
                     trial,
                     time_ms,
                     throughput_eps,
                     res.estimated_memory_bytes,
                     static_cast<double>(res.estimated_memory_bytes) / 1024.0,
                     res.peak_structure_size,
                     res.operations_count,
                     res.unique_count,
                     res.duplicate_count,
                     status};
}

double computeMedian(std::vector<double> vals) {
  std::sort(vals.begin(), vals.end());
  std::size_t m = vals.size();
  if (m % 2 == 1) {
    return vals[m / 2];
  }
  return 0.5 * (vals[m / 2 - 1] + vals[m / 2]);
}

double computeStdDev(const std::vector<double> &vals, double mean) {
  if (vals.size() <= 1) {
    return 0.0;
  }
  double sq_sum = 0.0;
  for (double v : vals) {
    double d = v - mean;
    sq_sum += d * d;
  }
  return std::sqrt(sq_sum / static_cast<double>(vals.size() - 1));
}

} // namespace

int main() {
  const std::vector<std::size_t> sizes = {1000, 5000, 10000, 50000, 100000};
  const int num_trials = 5;
  const long long window_size = 60;

  std::ofstream raw_out("benchmarks/raw_measurements.csv");
  std::ofstream res_out("benchmarks/results.csv");
  if (!raw_out || !res_out) {
    std::cerr << "Error: Could not open output CSV files. "
              << "Run from workspace root (GreenMotion_AutoSetup).\n";
    return 1;
  }

  raw_out << "input_size,approach,trial,time_ms,throughput_eps,memory_bytes,"
          << "memory_kb,peak_structure_size,operations_count,unique_count,"
          << "duplicate_count,correctness\n";

  res_out << "input_size,approach,trials,mean_time_ms,median_time_ms,"
          << "min_time_ms,max_time_ms,stddev_time_ms,mean_throughput_eps,"
          << "memory_kb,peak_structure_size,operations_count,unique_count,"
          << "correctness\n";

  std::cout << std::fixed << std::setprecision(3);
  std::cout
      << "Running DSA-II Case Study 106 Benchmarks (5 trials per config)...\n";

  for (std::size_t n : sizes) {
    std::vector<EventRecord> dataset = generateWorkload(n, 1062026ULL + n);

    // Compute exact reference once; cross-check with BruteForce for n <= 10000
    DeduplicationResult ref_hash = deduplicateHashSet(dataset);
    if (n <= 10000) {
      DeduplicationResult oracle = deduplicateBruteForce(dataset);
      if (ref_hash.unique_records != oracle.unique_records) {
        std::cerr
            << "CRITICAL: Reference mismatch against Brute-Force Oracle at n="
            << n << "\n";
        return 1;
      }
    }

    // Warm-up calls to avoid cold cache / allocator skew on trial 1
    volatile std::size_t warmup_sink = 0;
    warmup_sink += deduplicateHashSet(dataset).unique_count;
    warmup_sink += deduplicateSortAndScan(dataset).unique_count;
    warmup_sink += deduplicateBoundedWindow(dataset, window_size).unique_count;
    (void)warmup_sink;

    std::vector<std::string> approaches = {"HashSet", "SortAndScan",
                                           "BoundedWindow"};
    if (n <= 10000) {
      approaches.push_back("BruteForce_Baseline");
    }

    for (const std::string &approach : approaches) {
      std::vector<double> times;
      std::vector<double> throughputs;
      std::size_t last_mem_bytes = 0;
      double last_mem_kb = 0.0;
      std::size_t last_peak = 0;
      std::size_t last_ops = 0;
      std::size_t last_unique = 0;
      bool all_pass = true;

      for (int t = 1; t <= num_trials; ++t) {
        TrialRecord tr;
        if (approach == "HashSet") {
          tr = runSingleTrial(
              n, approach, t, [&]() { return deduplicateHashSet(dataset); },
              ref_hash.unique_records, true);
        } else if (approach == "SortAndScan") {
          tr = runSingleTrial(
              n, approach, t, [&]() { return deduplicateSortAndScan(dataset); },
              ref_hash.unique_records, true);
        } else if (approach == "BoundedWindow") {
          tr = runSingleTrial(
              n, approach, t,
              [&]() { return deduplicateBoundedWindow(dataset, window_size); },
              ref_hash.unique_records, false);
        } else {
          tr = runSingleTrial(
              n, approach, t, [&]() { return deduplicateBruteForce(dataset); },
              ref_hash.unique_records, true);
        }

        if (tr.correctness != "PASS") {
          all_pass = false;
        }
        times.push_back(tr.time_ms);
        throughputs.push_back(tr.throughput_eps);
        last_mem_bytes = tr.memory_bytes;
        last_mem_kb = tr.memory_kb;
        last_peak = tr.peak_structure_size;
        last_ops = tr.operations_count;
        last_unique = tr.unique_count;

        raw_out << tr.input_size << "," << tr.approach << "," << tr.trial << ","
                << std::fixed << std::setprecision(4) << tr.time_ms << ","
                << std::setprecision(2) << tr.throughput_eps << ","
                << tr.memory_bytes << "," << std::setprecision(2)
                << tr.memory_kb << "," << tr.peak_structure_size << ","
                << tr.operations_count << "," << tr.unique_count << ","
                << tr.duplicate_count << "," << tr.correctness << "\n";
      }

      double sum_t = std::accumulate(times.begin(), times.end(), 0.0);
      double mean_t = sum_t / num_trials;
      double median_t = computeMedian(times);
      double min_t = *std::min_element(times.begin(), times.end());
      double max_t = *std::max_element(times.begin(), times.end());
      double std_t = computeStdDev(times, mean_t);
      double mean_tp =
          std::accumulate(throughputs.begin(), throughputs.end(), 0.0) /
          num_trials;
      std::string status = all_pass ? "PASS" : "FAIL";
      (void)last_mem_bytes;

      res_out << n << "," << approach << "," << num_trials << "," << std::fixed
              << std::setprecision(4) << mean_t << "," << median_t << ","
              << min_t << "," << max_t << "," << std_t << ","
              << std::setprecision(2) << mean_tp << "," << last_mem_kb << ","
              << last_peak << "," << last_ops << "," << last_unique << ","
              << status << "\n";

      std::cout << "N=" << std::setw(6) << n << " | " << std::setw(19)
                << std::left << approach << std::right
                << " | mean=" << std::setw(8) << std::setprecision(3) << mean_t
                << " ms"
                << " | med=" << std::setw(8) << median_t << " ms"
                << " | tp=" << std::setw(10) << std::setprecision(0) << mean_tp
                << " ev/s"
                << " | mem=" << std::setw(8) << std::setprecision(1)
                << last_mem_kb << " KB"
                << " | peak=" << std::setw(6) << last_peak
                << " | ops=" << std::setw(9) << last_ops << " | " << status
                << "\n";
    }
  }

  // Additional Scenario-Specific Analysis (adversarial and stress workloads)
  std::cout << "\n--- Scenario-Specific Stress Tests (N=100,000, W=60s) ---\n";
  auto all_unique = generateAllUniqueWorkload(100000);
  auto t0 = Clock::now();
  auto u_hash = deduplicateHashSet(all_unique);
  auto t1 = Clock::now();
  auto u_win = deduplicateBoundedWindow(all_unique, window_size);
  auto t2 = Clock::now();
  std::cout << "1. 100% Unique Stream (100k events over 5000s):\n"
            << "   HashSet:       time="
            << std::chrono::duration<double, std::milli>(t1 - t0).count()
            << " ms, peak=" << u_hash.peak_structure_size
            << ", mem=" << (u_hash.estimated_memory_bytes / 1024.0) << " KB\n"
            << "   BoundedWindow: time="
            << std::chrono::duration<double, std::milli>(t2 - t1).count()
            << " ms, peak=" << u_win.peak_structure_size
            << ", mem=" << (u_win.estimated_memory_bytes / 1024.0) << " KB\n";

  auto burst = generateBurstSingleWindowWorkload(100000);
  t0 = Clock::now();
  auto b_hash = deduplicateHashSet(burst);
  t1 = Clock::now();
  auto b_win = deduplicateBoundedWindow(burst, window_size);
  t2 = Clock::now();
  std::cout
      << "2. Adversarial Burst (all 100k unique events within 30s < W=60s):\n"
      << "   HashSet:       time="
      << std::chrono::duration<double, std::milli>(t1 - t0).count()
      << " ms, peak=" << b_hash.peak_structure_size
      << ", mem=" << (b_hash.estimated_memory_bytes / 1024.0) << " KB\n"
      << "   BoundedWindow: time="
      << std::chrono::duration<double, std::milli>(t2 - t1).count()
      << " ms, peak=" << b_win.peak_structure_size
      << ", mem=" << (b_win.estimated_memory_bytes / 1024.0) << " KB\n";

  auto tiny = generateWorkload(100, 42);
  t0 = Clock::now();
  auto s_bf = deduplicateBruteForce(tiny);
  t1 = Clock::now();
  auto s_hs = deduplicateHashSet(tiny);
  t2 = Clock::now();
  std::cout << "3. Small Input Favoring Baseline (N=100):\n"
            << "   BruteForce: time="
            << std::chrono::duration<double, std::milli>(t1 - t0).count()
            << " ms, mem=" << (s_bf.estimated_memory_bytes / 1024.0)
            << " KB, ops=" << s_bf.operations_count << "\n"
            << "   HashSet:    time="
            << std::chrono::duration<double, std::milli>(t2 - t1).count()
            << " ms, mem=" << (s_hs.estimated_memory_bytes / 1024.0)
            << " KB, ops=" << s_hs.operations_count << "\n";

  return 0;
}
