# bench/compare — reproducible vectorization benchmark

Compares **Ichnos** against **Potrace**, **VTracer** and **Inkscape** on the Stage-A
test bank (`tests/data`) using the same metrics as the audit baseline.

## Requirements

* Ichnos release build: `cmake --preset release && cmake --build build/release`
* Python packages (installed into `build/audit-python`): `numpy scipy pillow cairosvg vtracer`
* Potrace (`potrace`, `mkbitmap`) and Inkscape 1.4 (headless).*

*No root required — extract distro packages into a prefix, e.g.:*

```
apt-get download potrace libpotrace0 inkscape lib2geom1.4.0 libboost-filesystem1.90.0 libgc1
for d in *.deb; do dpkg -x $d /tmp/bench-tools/root/; done
```

## Run

```
LD_LIBRARY_PATH=/tmp/bench-tools/root/usr/lib/x86_64-linux-gnu \
BENCH_TOOLS_DIR=/tmp/bench-tools/root/usr/bin \
PYTHONPATH=build/audit-python python3 bench/compare/compare.py
PYTHONPATH=build/audit-python python3 bench/compare/make_comparisons.py
```

## Outputs

* `docs/audit/benchmark/results.csv` — one row per (case, tool): nodes/paths/colors, bytes,
  IoU, SSIM (Gaussian 11×11), symmetric Hausdorff, wall time, error message.
* `docs/audit/benchmark/results.json` — same data plus tool versions/git revision.
* `docs/audit/benchmark/svg/<case>--<tool>.svg|png` — raw outputs (raster normalized).
* `docs/audit/benchmark/compare-<case>.png` — side-by-side sheets with metrics in the labels.

## Fixed tool parameters

| Tool | Invocation |
|---|---|
| Ichnos | `ichnos-cli trace --preset logo --mode {mono\|color\|sprite}` (+ `--auto-colors` in color mode) |
| Potrace | PIL binarization at threshold 128, then `potrace --svg --alphamax 1.0 --turdsize 10` |
| VTracer | `vtracer.convert_file(input, output)` with library defaults |
| Inkscape | `--actions=select-all;object-trace:{scans},0,1,1,4,1.0,1;export-filename:…;export-do` |

A report in Portuguese lives at `docs/audit/BENCHMARK.md`.
