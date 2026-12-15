# Vectorization Accuracy (seam, tangents, primitives) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Eliminate the closed-contour seam hole and tangent noise in `fit_bezier`, and wire the existing-but-dead primitive detection into the trace — with zero measured regression against a freshly regenerated baseline.

**Architecture:** All fitting changes land in `geom/src/bezier_fit.cpp` (cyclic corner detection, seam rotation, measured short-run merge, buffered self-intersection guard, widened secant tangents) behind the unchanged `fit_bezier` signature. Primitive emission is a per-ring substitution inside `fit_loop_with_search` (`trace/src/trace.cpp`) gated by the existing measured-deviation budget; CLI flags merely expose existing `TraceOptions` fields.

**Tech Stack:** C++20, CMake/Ninja (`build/release`), custom test framework (`tests/unit/test_framework.hpp`, `TEST_CASE`), Python baseline harness (`tests/data/audit_baseline.py`).

**Spec:** `docs/superpowers/specs/2026-12-15-vectorization-accuracy-design.md`

## Global Constraints

- Deterministic output: same input → same SVG bytes (baseline asserts `deterministic=True`).
- Shared layer boundaries must stay bitwise identical after fitting (spec §4) — guarded by the existing test `"Shared boundary of two layers is fitted identically (no seam hole)"` in `tests/unit/test_render_cli.cpp`.
- Every new approximation passes the existing budget gate `path_deviation(path, ring, budget) <= budget` (`trace/src/trace.cpp`); failure falls back to today's Bézier search.
- No public signature changes in `geom.hpp` / `trace.hpp`; `BezierFitOptions` and `TraceOptions` fields unchanged (CLI only exposes them).
- Pixel-art output byte-identical; hard gate: no baseline case loses > 0.002 IoU (legacy or `_50`).
- Commits by explicit path only — the pre-existing dirty tree (`.scratch/`, `.session-export/`, unrelated artifacts) is never swept in.

## Review Focus

1. **Genuine corner exactly at the seam** (the `cursor_surrogate` shape): a merge-happy implementation repeats fase-11 round 1 (IoU 0,9886 → 0,4747). Pinned by Task 1's seam-corner test.
2. **Hole contours** (inner rings, e.g. disc-as-hole in the red square layer): canonical primitive winding + evenodd must not flip fill. Pinned by Task 6's shared-boundary primitive test.
3. **Open contours** (`fit_bezier(..., closed=false)` from centerline, `trace/src/trace.cpp:1417`): cyclic logic must not leak into the open path. Pinned by Task 2 step 4 (existing centerline/sketch tests) and Task 5.
4. **Tiny loops** (< 12 points, near `min_speckle_area`): primitive detector must not fire; ellipse path needs ≥ 12 samples already (`primitive_fit.cpp:77`) — pinned by Task 6 gate test.
5. **Large contours** (`photo_surrogate`, 664 nodes): the self-intersection guard must early-exit and not blow up trace time. Pinned by Task 8's baseline wall-time check.

---

### Task 0: Land the WIP and regenerate the gate baseline

**Files:**
- Commit as-is: `trace/src/trace.cpp`, `tests/unit/test_render_cli.cpp`, `tests/data/audit_baseline.py`, `geom/include/ichnos/geom/geom.hpp`
- Regenerate + commit: `docs/audit/baseline/*` (csv/json/logs/png/svg)

**Interfaces:**
- Consumes: current dirty tree on `main` (spec §8 decision: commit code as-is, then regenerate).
- Produces: committed code state + `docs/audit/baseline/baseline.csv` that is THE reference for every later gate.

- [ ] **Step 1: Verify current state is green and deterministic**

Run: `ctest --test-dir build/release --output-on-failure`
Expected: 5/5 passed.

- [ ] **Step 2: Commit the code files (only these paths)**

```bash
git add -- trace/src/trace.cpp tests/unit/test_render_cli.cpp tests/data/audit_baseline.py geom/include/ichnos/geom/geom.hpp
git commit -m "trace: align complementary layer seams, 50% baseline metrics" -- trace/src/trace.cpp tests/unit/test_render_cli.cpp tests/data/audit_baseline.py geom/include/ichnos/geom/geom.hpp
```

- [ ] **Step 3: Regenerate the baseline from this commit and commit artifacts**

Run: `cmake --build build/release -j2 && python3 tests/data/audit_baseline.py`
Expected: exit 0; `docs/audit/baseline/baseline.csv` rewritten; spot-check `cursor_ai-mono` IoU ≈ 0.9798, pixel-art cases IoU 1.0.

```bash
git add -- docs/audit/baseline
git commit -m "docs(audit): regenerate baseline from seam-alignment state" -- docs/audit/baseline
```

- [ ] **Step 4: Confirm nothing else was swept in**

Run: `git status --short`
Expected: only `.scratch/` and `.session-export/` untracked remain.

---

### Task 1: Reproduction tests (red)

**Files:**
- Test: `tests/unit/test_geom_trace.cpp` (append), `tests/unit/test_render_cli.cpp` (append if needed)

**Interfaces:**
- Consumes: `geom::fit_bezier(points, closed, BezierFitOptions)` (`geom/include/ichnos/geom/geom.hpp:35`), `PathData::segments()` / `PathSegment{command, p1, p2, p3}` (`core/include/ichnos/core/path.hpp:54`).
- Produces: three failing tests that Tasks 2–5 turn green. Helper `path_self_intersects(const PathData&)` may be added **in the test file** (segment-vs-segment over sampled cubics, 16 samples each, ignoring adjacent-segment shared endpoints).

- [ ] **Step 1: Write the seam-corner test (must fail today)**

```cpp
TEST_CASE("Closed contour corner at index 0 is preserved") {
    // A shape with a genuine sharp corner AT the seam position (index 0),
    // the cursor_surrogate failure mode from fase-11 round 1.
    const std::vector<Point> poly{{30.0, 10.0}, {44.0, 22.0}, {42.0, 40.0},
                                  {24.0, 40.0}, {18.0, 26.0}, {20.0, 18.0}};
    BezierFitOptions opts; opts.max_error = 0.5; opts.corner_angle_deg = 55.0;
    auto path = fit_bezier(poly, true, opts);
    REQUIRE(path.has_value());
    // The corner point (30,10) must be a segment endpoint (LineTo/Cubito end),
    // not smoothed over by a cubic passing through it.
    bool corner_is_endpoint = false;
    for (const auto& seg : path->segments()) {
        if (seg.command != PathCommand::MoveTo &&
            ichnos::test::approx_equal(seg.p3.x, 30.0, 1e-6) &&
            ichnos::test::approx_equal(seg.p3.y, 10.0, 1e-6)) {
            corner_is_endpoint = true;
        }
    }
    if (path->segments().front().command == PathCommand::MoveTo) {
        const auto& mv = path->segments().front();
        corner_is_endpoint |= ichnos::test::approx_equal(mv.p1.x, 30.0, 1e-6) &&
                              ichnos::test::approx_equal(mv.p1.y, 10.0, 1e-6);
    }
    CHECK(corner_is_endpoint);
}
```

- [ ] **Step 2: Write the circle budgets test (scan budgets; at least one config must fail today — tune `max_error` values until red, per fase-10/11 notes)**

```cpp
TEST_CASE("Closed circle fit has no self-intersection across budgets") {
    std::vector<Point> circle;
    for (int i = 0; i < 64; ++i) {
        const double a = 2.0 * std::numbers::pi * i / 64.0;
        circle.push_back({32.0 + 12.0 * std::cos(a), 32.0 + 12.0 * std::sin(a)});
    }
    for (const double me : {0.1, 0.3, 0.6, 1.0, 1.2}) {
        BezierFitOptions opts; opts.max_error = me;
        auto path = fit_bezier(circle, true, opts);
        REQUIRE(path.has_value());
        CHECK(!path_self_intersects(*path));
    }
}
```

If all budgets already pass on current code, keep the test as a regression pin and note it; the red comes from Step 1 and Step 3 — do not weaken Step 1 to force red elsewhere.

- [ ] **Step 3: Write the trace-level disc test**

In `tests/unit/test_render_cli.cpp`, mirror the existing `"Render document, save/load PNG round-trip..."` image but mono: white 64×64, filled black disc radius 12 at (32,32) via per-pixel fill; `trace_image` with `TraceOptions::from_preset(TracePreset::Logo)`, mode Monochrome; render; `REQUIRE(evaluate_quality(src, rendered).iou >= 0.95)` and `max_error_px <= 1.5`, and explicitly check the disc center pixel is dark in the render (hole detector).

- [ ] **Step 4: Run, confirm red**

Run: `cmake --build build/release -j2 && ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: FAIL on Step 1 (corner at index 0 smoothed — `is_corner` never evaluates index 0 today, `bezier_fit.cpp:277`) and/or Step 3.

- [ ] **Step 5: Commit tests only**

```bash
git add -- tests/unit/test_geom_trace.cpp tests/unit/test_render_cli.cpp
git commit -m "test(geom): pin closed-contour seam defects (red)" -- tests/unit/test_geom_trace.cpp tests/unit/test_render_cli.cpp
```

---

### Task 2: Cyclic corners, seam rotation, wrap-around runs

**Files:**
- Modify: `geom/src/bezier_fit.cpp` (`fit_bezier`, lines 252–299)
- Test: `tests/unit/test_geom_trace.cpp` (Task 1 tests)

**Interfaces:**
- Consumes: nothing new. Internal helpers only (`is_corner` at :243 gains index-based cyclic access).
- Produces: unchanged public API; closed fits now start at the smoothest seam and evaluate corners cyclically.

- [ ] **Step 1: Make corner detection cyclic for `closed`**

Replace the split scan: compute `corner[i]` for **all** i with indices modulo n (`pts[(i-1+n)%n]`, `pts[(i+1)%n]`) when closed; keep the current open scan when not closed.

- [ ] **Step 2: Rotate to the smoothest seam (closed only)**

Choose rotation start = index right after a corner that begins the longest run of consecutive non-corner vertices; if there are no corners, the index of minimum turning angle over a ±2 window; ties → lowest index. Rotate `pts` (the local copy) by that offset before split generation. When no rotation applies the result must be byte-identical to today.

- [ ] **Step 3: Treat splits cyclically**

Build the split list from the rotated array so a run crossing the original index 0 is a single run (work on the rotated copy; the duplicated closing point logic at :264–266 stays). Emit runs in order; `close()` unchanged.

- [ ] **Step 4: Run tests**

Run: `cmake --build build/release -j2 && ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: Task 1 Step 1 green; open-contour tests (centerline, sketch) still green (Review Focus #3).

- [ ] **Step 5: Commit**

```bash
git add -- geom/src/bezier_fit.cpp
git commit -m "geom: cyclic corner detection and seam rotation for closed fits" -- geom/src/bezier_fit.cpp
```

---

### Task 3: Measured merge of short runs

**Files:**
- Modify: `geom/src/bezier_fit.cpp` (split list handling in `fit_bezier`)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: `generate_bezier` (:77), `compute_max_error` (:156), `MaxErrorResult` (:151).
- Produces: short runs (< 3 points) merged only when a single-candidate-cubic test (spec §5.1.4) passes against `opts.max_error`.

- [ ] **Step 1: Write the guard test**

Add a case: a genuine sharp corner forming a 2-point run on a mostly circular contour (corner deviation from chord > `max_error`) → corner remains a segment endpoint after fit. And its complement: a near-collinear 2-point run (deviation ≤ `max_error`) → merged (fewer segments than the unmerged fit would emit). Use explicit small polygons; assert endpoints, not byte equality.

- [ ] **Step 2: Run, confirm the complement case is red**

Run: `ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: FAIL on the merge complement (today no merge exists).

- [ ] **Step 3: Implement the measured merge**

For each run with < 3 points: build candidate cubics for prev+short and short+next via one `generate_bezier` pass (endpoint tangents as currently computed at :290–291), measure with `compute_max_error` over **all interior points of both runs including the absorbed corner**, pick the lower error; accept the merge iff error² ≤ `max_error²`, by dropping the shared split. Recompute splits after each accepted merge (loop until no merge accepted). No merge → today's behavior.

- [ ] **Step 4: Run tests + seam-corner guard**

Run: `ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: all green, Task 1 Step 1 still green (Review Focus #1).

- [ ] **Step 5: Commit**

```bash
git add -- geom/src/bezier_fit.cpp tests/unit/test_geom_trace.cpp
git commit -m "geom: merge short runs only when measured deviation fits budget" -- geom/src/bezier_fit.cpp tests/unit/test_geom_trace.cpp
```

---

### Task 4: Self-intersection guard with buffered emission

**Files:**
- Modify: `geom/src/bezier_fit.cpp` (`fit_cubic_range` :172, emission sites :180, :204, :217, :227, :234)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: `eval_cubic` (:39), `generate_bezier` α-fallback (:120–126).
- Produces: no emitted cubic crosses the closing chord or the previous run's last segment; fallback ladder per spec §5.1.5 (α-min → split run → emit original if unsplittable).

- [ ] **Step 1: Buffer per-run emission**

Change `fit_cubic_range` to emit into a temporary `PathData` local to the run (signature gains the temp buffer or returns its segments); `fit_bezier` appends the temp only after the guard passes. Recursion depth/split logic unchanged.

- [ ] **Step 2: Add the crossing check**

Sample each candidate cubic at 16 points; segment-intersection test against (a) the closing segment of the closed contour and (b) the last segment already committed. Early-exit on first hit.

- [ ] **Step 3: Fallback ladder**

On hit: (a) re-fit the run with α forced to `seg_len/3` both ends (the existing fallback values); (b) if still hit, split the run at its max-error point and fit both halves (one level, via existing recursion); (c) if the run has ≤ 3 points, emit the original buffer unchanged. Open contours: check (b) only, no closing segment.

- [ ] **Step 4: Run tests**

Run: `ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: all green; Task 1 circle test green at every budget (red or pinned).

- [ ] **Step 5: Commit**

```bash
git add -- geom/src/bezier_fit.cpp
git commit -m "geom: guard closed-fit cubics against crossing the closing chord" -- geom/src/bezier_fit.cpp
```

---

### Task 5: Widened secant tangents

**Files:**
- Modify: `geom/src/bezier_fit.cpp` (endpoint tangents :290–291; split tangent :238)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: run boundaries from Tasks 2–4; cyclic neighbor access from Task 2 when closed.
- Produces: endpoint tangent = direction to the point up to 3 steps inside the run (secant, spec §5.2); split tangents use ±2 neighbors when no corner intervenes.

- [ ] **Step 1: Write the deviation test**

Synthetic noisy circle: 64-gon r=30 with deterministic ±0.4 px radial jitter (fixed pseudo-random sequence, no RNG dependence on platform — use a simple LCG with fixed seed in the test). Fit with `max_error=0.5`; assert every cubic midpoint (t=0.5 formula already used in the existing circle test at `test_geom_trace.cpp:55`) is within 0.6 px of radius 30, and node count does not exceed the pre-change count measured today (record the number in the test comment).

- [ ] **Step 2: Run, confirm red (or record current numbers if already passing — then this task is a pin)**

Run: `ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`

- [ ] **Step 3: Implement widened secants**

Endpoint: `normalize(pts[min(first+3,last)] - pts[first])` (and mirrored at `last`), wrapping cyclically for closed contours when the run touches the seam, never crossing a corner split. Split tangent at :238: `pts[split-2]..pts[split+2]` when both exist within the contiguous smooth stretch, else current ±1.

- [ ] **Step 4: Run full unit suite**

Run: `ctest --test-dir build/release --output-on-failure`
Expected: 5/5 green (all suites, not just unit).

- [ ] **Step 5: Commit**

```bash
git add -- geom/src/bezier_fit.cpp tests/unit/test_geom_trace.cpp
git commit -m "geom: widen endpoint tangents to 3-point secants" -- geom/src/bezier_fit.cpp tests/unit/test_geom_trace.cpp
```

---

### Task 6: Wire primitives + axis snap into the trace

**Files:**
- Modify: `trace/src/trace.cpp` (`fit_loop_with_search` :455; new file-local helper `primitive_to_path`)
- Test: `tests/unit/test_render_cli.cpp`, `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: `geom::detect_primitive(ring, max_error) -> std::optional<std::variant<RectGeometry, EllipseGeometry>>` and `geom::snap_near_axis_corners(points, 3.0)` (`geom/include/ichnos/geom/primitive_fit.hpp:16-21`); `path_deviation` (trace.cpp, existing); `TraceOptions::detect_primitives` (`trace.hpp:66`, already exists).
- Produces: `fit_loop_with_search` may return a primitive `PathData` (4 lines for rect TL→TR→BR→BL; 4 cubics for ellipse starting at `(cx+rx, cy)`, canonical direction, κ = 0.5522847498307936) inside the layer's compound path; `nodes_out = path.node_count()`.

- [ ] **Step 1: Write failing tests**

(a) Trace-level: 64×64 white image, filled black disc r=18 at (32,32) (per-pixel fill, anti-aliased edge irrelevant — coverage does it); mono trace; assert the single resulting path has exactly 4 `CubicTo` segments (primitive fired) — count via `document` traversal in the style of existing tests. (b) Axis-aligned filled rect 10..50 → exactly 4 `LineTo`. (c) Shared-boundary: reuse the fase-10 square+disc image; assert the disc segments are identical between the two layers (canonical direction keeps this true even if primitive fires). (d) Tiny loop: 3×3 filled square → no primitive, still traces (Review Focus #4).

- [ ] **Step 2: Run, confirm red**

Run: `ctest --test-dir build/release -R ichnos_unit_tests --output-on-failure`
Expected: FAIL — primitives never consulted today (grep confirms).

- [ ] **Step 3: Implement**

In `fit_loop_with_search`, after the ring sanity checks and before the tolerance-search loop: if `options.detect_primitives`, call `detect_primitive(ring, budget)`; on hit build the canonical `PathData` via the new helper; accept iff `path_deviation(prim, ring, budget) <= budget`, then set `nodes_out` and return. Independently, apply `snap_near_axis_corners(simplified, 3.0)` to each candidate before `fit_bezier` (deviation is still measured against the original `ring`, so a bad snap loses the search fairly).

- [ ] **Step 4: Run tests**

Run: `ctest --test-dir build/release --output-on-failure`
Expected: 5/5 green, including the pre-existing shared-boundary bitwise test (Review Focus #2).

- [ ] **Step 5: Commit**

```bash
git add -- trace/src/trace.cpp tests/unit/test_render_cli.cpp tests/unit/test_geom_trace.cpp
git commit -m "trace: emit detected rect/ellipse primitives behind deviation budget" -- trace/src/trace.cpp tests/unit/test_render_cli.cpp tests/unit/test_geom_trace.cpp
```

---

### Task 7: CLI flags for existing options

**Files:**
- Modify: `cli/src/main.cpp` (help text ~:38, `std::optional` fields ~:103, parse branches ~:211+, apply step ~:139)
- Test: `tests/unit/test_render_cli.cpp` (existing CLI tests — extend if a harness exists; otherwise `ichnos-cli trace` smoke via ctest gui suite)

**Interfaces:**
- Consumes: `TraceOptions` fields `corner_angle_deg`, `merge_delta_e`, `min_color_fraction`, `pixel_scale`, `stroke_width`, `detect_primitives` (`trace.hpp:50-69`).
- Produces: `--corner-angle F`, `--merge-delta-e F`, `--min-color-fraction F`, `--pixel-scale N`, `--stroke-width F`, `--no-detect-primitives` (bool with default true; follow the existing `--ignore-white-bg`/`--keep-background` inverted-pair style at :267–274 if present, else a single opt-out flag).

- [ ] **Step 1: Add flags in the existing style**

Each: `std::optional<T>` field → parse branch with the same error strings pattern (`"Invalid --rdp value"` etc.) → apply-if-set before tracing. Add one help line each. No flag = today's defaults.

- [ ] **Step 2: Verify**

Run: `cmake --build build/release -j2 && build/release/cli/ichnos-cli trace tests/data/cursor_ai.jpg -o /tmp/opencode/out.svg --corner-angle 40 --no-detect-primitives && ctest --test-dir build/release --output-on-failure`
Expected: exit 0, SVG written, 5/5 green. Invalid value (e.g. `--corner-angle foo`) exits non-zero with the standard error.

- [ ] **Step 3: Commit**

```bash
git add -- cli/src/main.cpp
git commit -m "cli: expose corner-angle, palette and primitive options" -- cli/src/main.cpp
```

---

### Task 8: Full gate — baseline, sanitizers, visual diff

**Files:**
- Regenerate: `docs/audit/baseline/*`
- Modify: `docs/audit/phases/fase-12/README.md` (new; follow fase-11 format: attempts, per-case table, diagnosis)

**Interfaces:**
- Consumes: Task 0's committed baseline as reference (never overwrite it before comparing).
- Produces: pass/fail verdict per spec §5.6 hard gate; fase-12 record.

- [ ] **Step 1: Save the reference, run the new baseline to a scratch dir**

```bash
cp docs/audit/baseline/baseline.csv /tmp/opencode/baseline-ref.csv
python3 tests/data/audit_baseline.py --output /tmp/opencode/baseline-new
```

- [ ] **Step 2: Compare (hard gate)**

Write a small throwaway comparison (python/pandas-free stdlib `csv`) or eyeball via diff: for every case, new IoU ≥ ref IoU − 0.002 (both `iou` and `iou_50`); pixel-art SVGs byte-identical (`cmp` on the four sprite cases); `deterministic=True` everywhere; wall times within noise (Review Focus #5). Any violation → stop, diagnose, fix in the owning task's commit (amend-style follow-up commit), re-run.

- [ ] **Step 3: Targets reported, not gated**

Record `cursor_ai-mono` IoU and `hausdorff_max_px_50`, `logo_color`/`mascot` Hausdorff@50 deltas vs reference in fase-12 README. If Hausdorff@50 remains ≫ 5 px on logo/mascot, write the residual cause (layer/component loss in quantization) as the next-phase finding — do not tune fitting to chase it.

- [ ] **Step 4: Sanitizers**

Run: `cmake --build build/asan-ubsan -j2 && ctest --test-dir build/asan-ubsan -R ichnos_unit_tests --output-on-failure`
Expected: green, no sanitizer reports. (If `build/asan-ubsan` needs configuring, mirror the existing `build/release` cache options.)

- [ ] **Step 5: Visual spot-check**

Open side-by-side comparisons for the cases whose SVG changed (`docs/audit/baseline/*-comparison.png` regenerated by the script into the scratch dir; copy over if acceptable). Eyeball cursor + mascot + logo_color.

- [ ] **Step 6: Land the new baseline + fase-12 record**

```bash
python3 tests/data/audit_baseline.py
git add -- docs/audit/baseline docs/audit/phases/fase-12/README.md
git commit -m "docs(audit): fase 12 baseline for seam/tangent/primitive accuracy" -- docs/audit/baseline docs/audit/phases/fase-12/README.md
```

---

## Self-review notes (coverage)

- Spec §5.1.1–3 → Task 2; §5.1.4 → Task 3; §5.1.5 → Task 4; §5.2 → Task 5; §5.3 → Task 6; §5.4 → Task 7; §5.5 tests → Tasks 1, 3, 5, 6; §5.6 gates → Task 8; §8 precondition → Task 0. §7 risks mapped: rotation byte-churn → Task 8 comparison reads every changed case; merge mis-calibration → Task 1/3 seam-corner guards; primitive over-acceptance → deviation gate + Task 8; guard cost → Task 8 wall-time.
- Review Focus #1→Tasks 1,3; #2→Task 6; #3→Tasks 2,5; #4→Task 6; #5→Task 8. All pinned.
- No new public names are introduced except the internal `primitive_to_path` helper (Task 6) and test helper `path_self_intersects` (Task 1) — both file-local, no cross-task signature drift.
