#!/usr/bin/env python3
"""
Creates the 4-slide Case_Study_Presentation.pptx for DSA-II Case Study No. 106
using actual experimental data from benchmarks/results.csv and benchmarks/performance_graph.png.
"""
import csv
from pptx import Presentation
from pptx.dml.color import RGBColor
from pptx.enum.shapes import MSO_SHAPE
from pptx.enum.text import PP_ALIGN
from pptx.util import Inches, Pt

RESULTS_CSV = "DSA_II_Case_Study_106/benchmarks/results.csv"
GRAPH_PATH = "DSA_II_Case_Study_106/benchmarks/performance_graph.png"
OUT_PPTX = "DSA_II_Case_Study_106/presentation/Case_Study_Presentation.pptx"

# Color palette (clean academic navy + teal + slate)
NAVY = RGBColor(0x14, 0x28, 0x4B)
BLUE = RGBColor(0x1F, 0x6F, 0xEB)
GREEN = RGBColor(0x1B, 0x7A, 0x46)
RED = RGBColor(0xB8, 0x2B, 0x2B)
LIGHT_BG = RGBColor(0xF4, 0xF7, 0xFB)
CARD_BG = RGBColor(0xFF, 0xFF, 0xFF)
BORDER = RGBColor(0xD0, 0xD7, 0xDE)
DARK_TEXT = RGBColor(0x1F, 0x23, 0x28)
MUTED_TEXT = RGBColor(0x57, 0x60, 0x6A)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)


def load_results():
    rows = {}
    with open(RESULTS_CSV, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            rows[(int(row["input_size"]), row["approach"])] = row
    return rows


def add_header(slide, title_text, subtitle_text, slide_num):
    # Top navy banner
    banner = slide.shapes.add_shape(
        MSO_SHAPE.RECTANGLE, Inches(0), Inches(0), Inches(13.333), Inches(1.1)
    )
    banner.fill.solid()
    banner.fill.fore_color.rgb = NAVY
    banner.line.fill.background()

    tb = slide.shapes.add_textbox(Inches(0.55), Inches(0.14), Inches(10.8), Inches(0.55))
    tf = tb.text_frame
    tf.word_wrap = True
    p = tf.paragraphs[0]
    r = p.add_run()
    r.text = title_text
    r.font.size = Pt(24)
    r.font.bold = True
    r.font.color.rgb = WHITE

    tb2 = slide.shapes.add_textbox(Inches(0.55), Inches(0.65), Inches(10.8), Inches(0.35))
    tf2 = tb2.text_frame
    p2 = tf2.paragraphs[0]
    r2 = p2.add_run()
    r2.text = subtitle_text
    r2.font.size = Pt(12.5)
    r2.font.color.rgb = RGBColor(0xC9, 0xD8, 0xF0)

    # Slide badge
    badge = slide.shapes.add_textbox(Inches(11.6), Inches(0.3), Inches(1.3), Inches(0.45))
    btf = badge.text_frame
    bp = btf.paragraphs[0]
    bp.alignment = PP_ALIGN.RIGHT
    br = bp.add_run()
    br.text = f"Slide {slide_num} / 4"
    br.font.size = Pt(12)
    br.font.bold = True
    br.font.color.rgb = RGBColor(0x9E, 0xC1, 0xFF)


def add_card(slide, left, top, width, height, title, bullets, accent=BLUE):
    card = slide.shapes.add_shape(
        MSO_SHAPE.ROUNDED_RECTANGLE, Inches(left), Inches(top), Inches(width), Inches(height)
    )
    card.adjustments[0] = 0.03
    card.fill.solid()
    card.fill.fore_color.rgb = CARD_BG
    card.line.color.rgb = BORDER
    card.line.width = Pt(1.2)

    # Left accent bar
    bar = slide.shapes.add_shape(
        MSO_SHAPE.RECTANGLE, Inches(left), Inches(top + 0.12), Inches(0.08), Inches(height - 0.24)
    )
    bar.fill.solid()
    bar.fill.fore_color.rgb = accent
    bar.line.fill.background()

    tb = slide.shapes.add_textbox(
        Inches(left + 0.22), Inches(top + 0.14), Inches(width - 0.35), Inches(height - 0.25)
    )
    tf = tb.text_frame
    tf.word_wrap = True

    p0 = tf.paragraphs[0]
    r0 = p0.add_run()
    r0.text = title
    r0.font.size = Pt(15)
    r0.font.bold = True
    r0.font.color.rgb = accent
    p0.space_after = Pt(6)

    for b in bullets:
        p = tf.add_paragraph()
        p.space_after = Pt(5)
        r = p.add_run()
        r.text = f"• {b}"
        r.font.size = Pt(12.2)
        r.font.color.rgb = DARK_TEXT


def set_bg(slide):
    bg = slide.shapes.add_shape(
        MSO_SHAPE.RECTANGLE, Inches(0), Inches(0), Inches(13.333), Inches(7.5)
    )
    bg.fill.solid()
    bg.fill.fore_color.rgb = LIGHT_BG
    bg.line.fill.background()


def style_table_cell(cell, text, bold=False, bg_color=None, fg_color=DARK_TEXT, size=11, align=PP_ALIGN.LEFT):
    if bg_color is not None:
        cell.fill.solid()
        cell.fill.fore_color.rgb = bg_color
    tf = cell.text_frame
    tf.word_wrap = True
    p = tf.paragraphs[0]
    p.alignment = align
    r = p.add_run()
    r.text = text
    r.font.size = Pt(size)
    r.font.bold = bold
    r.font.color.rgb = fg_color


def main():
    results = load_results()
    prs = Presentation()
    prs.slide_width = Inches(13.333)
    prs.slide_height = Inches(7.5)
    blank_layout = prs.slide_layouts[6]

    # ------------------------------------------------------------------
    # SLIDE 1: Problem Statement and Objectives
    # ------------------------------------------------------------------
    s1 = prs.slides.add_slide(blank_layout)
    set_bg(s1)
    add_header(
        s1,
        "Event Log Deduplication at Scale",
        "DSA-II Case Study No. 106  |  Hashing, Sorting, and Sliding Windows  |  B.Tech CSE",
        1,
    )

    add_card(
        s1, 0.5, 1.38, 6.0, 2.75,
        "Problem Statement",
        [
            "Distributed microservices emit repeated event logs during network timeouts and client retries.",
            "Analysts must drop exact duplicate retries while keeping distinct events that share an event_id but differ in payload.",
            "Must handle out-of-order arrivals, empty inputs, and strict memory constraints at scale.",
        ],
        accent=NAVY,
    )

    add_card(
        s1, 6.8, 1.38, 6.0, 2.75,
        "Duplicate Key & Tie-Breaking Rule",
        [
            "Composite Key: (event_id, payload) using field-wise Boost-style hash combine (avoids delimiter collisions).",
            "Why not ID-only? Drops valid state updates (e.g., INIT -> PAID), causing false duplicate decisions.",
            "Tie-Breaking: First-Occurrence Rule in arrival order; retries with newer timestamps are discarded.",
        ],
        accent=RED,
    )

    add_card(
        s1, 0.5, 4.35, 12.3, 2.7,
        "Project Objectives & Engineering Scope",
        [
            "Implement 3 algorithms in modular C++17: (A) Hash Set (Primary), (B) Sort-and-Scan (Alternative), (C) Bounded Time-Window (Sliding Window + Min-Heap).",
            "Verify correctness independently via 12 test cases (normal, boundary, out-of-order, beyond-window, stress) + O(n^2) Brute-Force reference oracle.",
            "Benchmark across N = 1,000 to 100,000 events (5 trials each) measuring latency, throughput, auxiliary memory, and operation counts.",
        ],
        accent=BLUE,
    )

    # ------------------------------------------------------------------
    # SLIDE 2: Algorithms and Data Structures
    # ------------------------------------------------------------------
    s2 = prs.slides.add_slide(blank_layout)
    set_bg(s2)
    add_header(
        s2,
        "Algorithms, Data Structures & Complexity",
        "Three algorithmic paradigms balancing speed, worst-case determinism, and bounded memory",
        2,
    )

    add_card(
        s2, 0.5, 1.35, 3.95, 3.25,
        "A. Hash Set (Primary)",
        [
            "Structure: std::unordered_set<EventKey, EventKeyHash>.",
            "Online single-pass scan; inserts unseen (id, payload) pairs immediately.",
            "Avg Time: Theta(n)  |  Worst: O(n^2).",
            "Space: O(u), u = unique composite keys.",
            "Best when exact global deduplication fits in RAM.",
        ],
        accent=BLUE,
    )

    add_card(
        s2, 4.68, 1.35, 3.95, 3.25,
        "B. Sort-and-Scan (Batch)",
        [
            "Structure: std::vector<IndexedRecord> + std::sort.",
            "Sorts by (id, payload, arrival_index), deduplicates adjacent keys, then re-sorts survivors by arrival_index.",
            "Time: Theta(n log n) guaranteed worst-case.",
            "Space: O(n) — buffers full batch before output.",
        ],
        accent=RED,
    )

    add_card(
        s2, 8.86, 1.35, 3.95, 3.25,
        "C. Bounded Time-Window",
        [
            "Structure: unordered_set + timestamp Min-Heap (priority_queue).",
            "Tracks stream watermark; evicts keys older than (watermark - W) even if out-of-order.",
            "Time: O(n log K_W)  |  Space: O(K_W).",
            "Caps memory to active window; re-emits duplicates beyond W.",
        ],
        accent=GREEN,
    )

    # Correctness Invariants box at bottom
    add_card(
        s2, 0.5, 4.82, 12.3, 2.25,
        "Four Verified Correctness Invariants",
        [
            "1. Count Conservation: unique_count + duplicate_count == input_count across all approaches.",
            "2. Key Uniqueness & Payload Safety: No two surviving records in Hash Set / Sort-and-Scan share (event_id, payload); same-ID updated payloads are preserved.",
            "3. First-Occurrence Order: Surviving arrival indices are strictly increasing and minimal per key.",
            "4. Window Consistency: All active keys in Approach C satisfy watermark - W <= ts <= watermark and |active_keys| == |expiry_heap| <= K_W.",
        ],
        accent=NAVY,
    )

    # ------------------------------------------------------------------
    # SLIDE 3: Results, Comparison and Graph
    # ------------------------------------------------------------------
    s3 = prs.slides.add_slide(blank_layout)
    set_bg(s3)
    add_header(
        s3,
        "Experimental Results & Performance Comparison",
        "Apple M4 (10-core) | 16 GB RAM | g++ -std=c++17 -O2 | 5 Measured Trials per Configuration | 12/12 Tests PASS",
        3,
    )

    # Embed performance_graph.png
    s3.shapes.add_picture(GRAPH_PATH, Inches(0.45), Inches(1.28), width=Inches(12.4))

    # Compact summary table below graph using exact CSV values for N=10,000 & N=100,000
    r_hs_100k = results[(100000, "HashSet")]
    r_ss_100k = results[(100000, "SortAndScan")]
    r_bw_100k = results[(100000, "BoundedWindow")]
    r_bf_10k = results[(10000, "BruteForce_Baseline")]

    table_shape = s3.shapes.add_table(5, 7, Inches(0.5), Inches(5.15), Inches(12.3), Inches(2.05))
    tbl = table_shape.table
    headers = [
        "Approach (Scale)", "Mean Time (ms)", "Throughput (ev/s)",
        "Aux Memory (KB)", "Peak Items", "Key Ops", "Status"
    ]
    col_widths = [2.65, 1.55, 1.85, 1.65, 1.45, 1.65, 1.5]
    for idx, w in enumerate(col_widths):
        tbl.columns[idx].width = Inches(w)

    for c, h in enumerate(headers):
        style_table_cell(tbl.cell(0, c), h, bold=True, bg_color=NAVY, fg_color=WHITE, size=11,
                         align=PP_ALIGN.CENTER if c > 0 else PP_ALIGN.LEFT)

    table_rows = [
        [
            "Hash Set (N=100,000)",
            f"{float(r_hs_100k['mean_time_ms']):.2f}",
            f"{float(r_hs_100k['mean_throughput_eps']):,.0f}",
            f"{float(r_hs_100k['memory_kb']):,.1f}",
            f"{int(r_hs_100k['peak_structure_size']):,}",
            f"{int(r_hs_100k['operations_count']):,}",
            r_hs_100k["correctness"],
        ],
        [
            "Sort-and-Scan (N=100,000)",
            f"{float(r_ss_100k['mean_time_ms']):.2f}",
            f"{float(r_ss_100k['mean_throughput_eps']):,.0f}",
            f"{float(r_ss_100k['memory_kb']):,.1f}",
            f"{int(r_ss_100k['peak_structure_size']):,}",
            f"{int(r_ss_100k['operations_count']):,}",
            r_ss_100k["correctness"],
        ],
        [
            "Bounded Window (N=100,000, W=60s)",
            f"{float(r_bw_100k['mean_time_ms']):.2f}",
            f"{float(r_bw_100k['mean_throughput_eps']):,.0f}",
            f"{float(r_bw_100k['memory_kb']):,.1f}",
            f"{int(r_bw_100k['peak_structure_size']):,}",
            f"{int(r_bw_100k['operations_count']):,}",
            r_bw_100k["correctness"],
        ],
        [
            "Brute-Force Baseline (N=10,000)",
            f"{float(r_bf_10k['mean_time_ms']):.2f}",
            f"{float(r_bf_10k['mean_throughput_eps']):,.0f}",
            f"{float(r_bf_10k['memory_kb']):,.1f}",
            f"{int(r_bf_10k['peak_structure_size']):,}",
            f"{int(r_bf_10k['operations_count']):,}",
            r_bf_10k["correctness"],
        ],
    ]

    for r_idx, row_vals in enumerate(table_rows, start=1):
        bg = CARD_BG if r_idx % 2 == 1 else RGBColor(0xEB, 0xF0, 0xF5)
        for c_idx, val in enumerate(row_vals):
            fg = GREEN if (c_idx == 6 and val == "PASS") else DARK_TEXT
            style_table_cell(
                tbl.cell(r_idx, c_idx), val,
                bold=(c_idx == 0 or c_idx == 6),
                bg_color=bg, fg_color=fg, size=10.5,
                align=PP_ALIGN.RIGHT if c_idx in (1, 2, 3, 4, 5) else (PP_ALIGN.CENTER if c_idx == 6 else PP_ALIGN.LEFT),
            )

    # ------------------------------------------------------------------
    # SLIDE 4: Conclusion and Recommendation
    # ------------------------------------------------------------------
    s4 = prs.slides.add_slide(blank_layout)
    set_bg(s4)
    add_header(
        s4,
        "Conclusion, Trade-Offs & Recommendations",
        "Evidence-based selection guide for distributed event deduplication",
        4,
    )

    hs_time = float(r_hs_100k["mean_time_ms"])
    ss_time = float(r_ss_100k["mean_time_ms"])
    hs_meps = float(r_hs_100k["mean_throughput_eps"]) / 1e6
    speedup_vs_ss = ss_time / hs_time

    add_card(
        s4, 0.5, 1.38, 6.0, 3.0,
        "Key Conclusions from Measured Evidence",
        [
            f"Hash Set is the fastest exact solution: {hs_time:.2f} ms at 100k events ({hs_meps:.2f}M ev/s), {speedup_vs_ss:.2f}x faster than Sort-and-Scan ({ss_time:.2f} ms).",
            "Bounded Time-Window cuts memory by 65x vs. Hash Set (138.3 KB vs. 9,000 KB) and 124x vs. Sort-and-Scan at 100k events, holding ~717–769 keys flat.",
            "Composite key (event_id, payload) eliminates silent state-update loss seen with ID-only keys.",
        ],
        accent=BLUE,
    )

    add_card(
        s4, 6.8, 1.38, 6.0, 3.0,
        "Scenario-Based Recommendation",
        [
            "Finite Dataset / Exact Recall Needed -> Use Hash Set (Approach A).",
            "24/7 High-Volume Stream with Retry SLA W -> Use Bounded Time-Window (Approach C).",
            "Offline Sorted ETL / Hash-Flood Immunity -> Use Sort-and-Scan (Approach B).",
            "Follow-Up Experiment: Pair Bounded Window (W=60s) with a Bloom Filter / RocksDB tier to recover long-tail retries under a 2 MB RAM cap.",
        ],
        accent=GREEN,
    )

    add_card(
        s4, 0.5, 4.6, 12.3, 2.45,
        "Project Deliverables & Reproducibility Links (DSA_II_Case_Study_106/)",
        [
            "Source Code: src/deduplication.h, src/deduplication.cpp, src/main.cpp  (compile: g++ -std=c++17 -O2 src/main.cpp src/deduplication.cpp -o dedup)",
            "Design & Report: docs/Algorithm_Design.md, docs/Analytical_Report.md (5–7 pages with full complexity & trade-off analysis)",
            "Testing: tests/test_cases.txt & tests/expected_outputs.txt  (run: ./dedup --test tests/test_cases.txt tests/expected_outputs.txt)",
            "Benchmarks: benchmarks/benchmark.cpp, benchmarks/raw_measurements.csv, benchmarks/results.csv, benchmarks/performance_graph.png",
        ],
        accent=NAVY,
    )

    prs.save(OUT_PPTX)
    print(f"Saved presentation to {OUT_PPTX} ({len(prs.slides)} slides)")


if __name__ == "__main__":
    main()
