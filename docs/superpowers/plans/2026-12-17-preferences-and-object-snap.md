# Preferences Dialog + Object Snap (Smart Guides) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans or implement task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add an Edit → Preferences… dialog (snap, theme, language, persisted via QSettings) and object-to-object snapping with guide lines while dragging objects in the canvas.

**Architecture:** Settings live in `QSettings("Ichnos", "Ichnos")` under `snap/`, `ui/` keys. A new `PreferencesDialog` (in `gui/src/preferences_dialog.cpp`) applies changes immediately and persists them; `MainWindow` owns it, loads settings at startup, and wires View-menu toggles to the same keys. `CanvasWidget` gains a pure, static, unit-testable `compute_object_snap` plus guide rendering in `paintEvent`.

**Tech Stack:** C++20, Qt6 Widgets, Qt Test (existing harness in `tests/unit/test_gui.cpp`), CMake.

**Spec:** `docs/superpowers/specs/2026-12-17-preferences-and-object-snap-design.md`

## Global Constraints

- Work in `/home/theking1x/Projetos IA/Ichnnos` on `main`. Build: `cmake --build build/debug -j$(nproc)`; tests: `./build/debug/tests/ichnos_unit_tests` and `QT_QPA_PLATFORM=offscreen ./build/debug/tests/ichnos_gui_tests`.
- Do not change the CLI/MCP behavior or the on-disk SVG format.
- No new dependencies; Qt Widgets + QSettings only.
- Commit after every task. Keep `.scratch/` and `.session-export/` out of commits.

## Review Focus

1. **Snap while an edge aligns with multiple targets** — must pick the smallest correction; test pins it.
2. **Guide cleanup** — guides must disappear when the drag ends/cancels (Esc/undo paths included), or stale lines mislead the next gesture.
3. **Hidden/locked objects as snap targets** — a hidden object must not attract snaps.
4. **Language switch mid-session** — must visibly do nothing until restart (documented in the dialog), not half-apply.
5. **Old QSettings from previous builds** — missing/corrupt keys must fall back to defaults silently.

---

### Task 1: Settings store + CanvasWidget setters (grid size, object snap, tolerance)

**Files:**
- Modify: `gui/include/ichnos/gui/canvas_widget.hpp`
- Modify: `gui/src/canvas_widget.cpp`
- Test: `tests/unit/test_gui.cpp`

**Interfaces:**
- Produces: `CanvasWidget::set_grid_step(double)` + `grid_step()`, `set_snap_objects(bool)` + `snap_objects()`, `set_snap_tolerance_px(int)` + `snap_tolerance_px()`, all used by Tasks 2–4.

- [ ] Step 1: Add failing test in `tests/unit/test_gui.cpp`: create `CanvasWidget`, assert defaults (`grid_step() == 16.0`, `snap_objects() == true`, `snap_tolerance_px() == 6`), then setters round-trip (16→8.0, snap off, tolerance 12).
- [ ] Step 2: Run `ichnos_gui_tests` — expect FAIL (methods missing).
- [ ] Step 3: Implement. `grid_step_` already exists (default 16.0); add `snap_objects_{true}` and `snap_tolerance_px_{6}` members with the six inline accessors. `set_grid_step` clamps to `[1.0, 256.0]`. No other behavior changes.
- [ ] Step 4: Run tests — PASS.
- [ ] Step 5: Commit `gui: add canvas snap setters (grid step, object snap, tolerance)`.

### Task 2: Pure object-snap solver + unit tests

**Files:**
- Modify: `gui/include/ichnos/gui/canvas_widget.hpp` (free function declaration)
- Modify: `gui/src/canvas_widget.cpp`
- Test: `tests/unit/test_gui.cpp`

**Interfaces:**
- Produces:
```cpp
struct ObjectSnapResult {
    double dx{0.0}, dy{0.0};            // corrected delta to apply
    std::optional<double> guide_x;      // doc x of vertical guide, if snapped
    std::optional<double> guide_y;      // doc y of horizontal guide, if snapped
};
struct SnapRect { double x, y, w, h; };  // doc coords
[[nodiscard]] ObjectSnapResult compute_object_snap(double dx, double dy,
                                                   SnapRect moving,
                                                   const std::vector<SnapRect>& targets,
                                                   double tolerance_doc);
```
`moving` is the **untranslated** original bounds (`move_orig_bounds_`); the function adds `dx/dy` internally. Tolerance in document units.

- [ ] Step 1: Write failing tests in `test_gui.cpp`:
  - moving box near target's left edge aligns `dx` so lefts coincide, `guide_x == target.x`.
  - center-to-center alignment wins when it is the smallest correction.
  - correction beyond `tolerance_doc` → `dx` unchanged, `guide_x` empty.
  - vertical/horizontal independent (both axes can snap in one call).
  - empty targets → identity delta, no guides.
- [ ] Step 2: Run — expect FAIL.
- [ ] Step 3: Implement `compute_object_snap`: candidate lines for moving box `{L, cx, R}` / `{T, cy, B}` (with dx/dy applied) against every target's `{L, cx, R}` / `{T, cy, B}`; per axis keep the pair with min |correction| ≤ tolerance; tie → keep the one whose moving line is leftmost/topmost (stable, deterministic). Return corrected delta + the target line position as the guide.
- [ ] Step 4: Run — PASS.
- [ ] Step 5: Commit `gui: add pure object-snap solver with guides output`.

### Task 3: Wire object snap into drag + draw guides

**Files:**
- Modify: `gui/src/canvas_widget.cpp`

**Interfaces:**
- Consumes: `compute_object_snap`, `snap_objects_`, `snap_tolerance_px_` (Task 1–2).
- Produces: `snap_guides_` (doc-coord optional lines) painted in `paintEvent`; consumed by the user-visible feature; cleared on mouse release/tool change.

- [ ] Step 1: Add a free function `[[nodiscard]] std::vector<SnapRect> collect_snap_targets(const core::Document& doc, core::ObjectId exclude);` (declared next to `compute_object_snap` in `canvas_widget.hpp`): walks `doc.root_id()` children (recursively into groups), skips `exclude` and any object with `visible == false`, returns each remaining object's `doc.object_bounds(id)` as `SnapRect`. Groups contribute their bounds; members are not added separately.
- [ ] Step 1b: Add a unit test in `test_gui.cpp`: build a `core::Document` with three rects (one `visible=false`, one selected/excluded, one normal) → `collect_snap_targets` returns only the normal one; a group of two rects returns one rect (the group's bounds), not two.
- [ ] Step 1c: In the `moving_object_` branch of `mouseMoveEvent` (near `snap_move_delta`): `const auto targets = collect_snap_targets(*doc_, selected_id_);`
- [ ] Step 2: If `snap_objects_`: compute `compute_object_snap(dx, dy, orig, targets, snap_tolerance_px_ / zoom_)`. If it produced a guide on an axis, use its `dx/dy` for that axis; otherwise fall back to `snap_move_delta` for that axis (grid snap). Store `snap_guides_`. If object snap disabled entirely, keep current behavior.
- [ ] Step 3: In `paintEvent`, after the selection overlay, if `snap_guides_.x/y` is set, draw a dashed accent line (`tokens_.accent_primary`, 1.0 px, `Qt::DashLine`) spanning the whole widget at the doc→screen coordinate; store/clear so a fully snapped frame with zero guides draws nothing.
- [ ] Step 4: Clear `snap_guides_` in `mouseReleaseEvent` (all return paths) and in `set_tool`.
- [ ] Step 5: Build; run app offscreen harness (`gui_harness` pattern) or manual check: drag an object near another — expect magenta/accent dashed guide and magnetic alignment; verify guide vanishes on release. Run `ichnos_gui_tests` — PASS. Commit `gui: snap dragged objects to other objects with smart guides`.

### Task 4: PreferencesDialog + Edit → Preferences… + QSettings persistence

**Files:**
- Create: `gui/include/ichnos/gui/preferences_dialog.hpp`
- Create: `gui/src/preferences_dialog.cpp`
- Modify: `gui/src/main_window.cpp` (menu, action, startup load, apply/persist)
- Modify: `gui/include/ichnos/gui/main_window.hpp` (if new members need declaring)
- Modify: `gui/CMakeLists.txt` (add source)

**Interfaces:**
- Consumes: canvas setters (Task 1).
- Produces: `PreferencesDialog(QWidget*, QSettings&)` with signals/applied callbacks or direct `QSettings` writes + `std::function` callbacks for apply-theme/apply-snap given by `MainWindow`. Keep it simple: the dialog reads/writes `QSettings` keys directly and emits `changed()`; `MainWindow` connects `changed()` → re-reads settings and applies (theme via `apply_theme`, snap/grid via canvas setters, view-menu action sync).

Settings keys (all in `QSettings("Ichnos", "Ichnos")`):
`snap/gridEnabled` bool (default false), `snap/gridSize` double (16.0), `snap/objectsEnabled` bool (**true**), `snap/objectTolerancePx` int (6), `ui/theme` string (`"dark"`|`"light"`), `ui/language` string (`"system"`|`"en"`|`"pt_BR"`).

- [ ] Step 1: Create `PreferencesDialog`: `QDialog`, groups "Snap" (checkbox grid + QDoubleSpinBox grid size 1–256 step 1, checkbox objects + QSpinBox tolerance 1–24 px), "Appearance" (combo theme), "Language" (combo: System default / English / Português (BR)) + muted label "Language changes take effect after restart." Buttons: single "Close" (accept). Every control's changed-signal writes its key to QSettings and emits `changed()`. Load initial values from the same keys with the defaults above (missing → defaults).
- [ ] Step 2: `main_window.cpp`: on startup (in constructor after canvas exists): `QSettings s;` read keys → `canvas_->set_snap_to_grid(...)`, `set_grid_step`, `set_snap_objects`, `set_snap_tolerance_px`; theme: if `ui/theme` exists apply via `apply_theme` and update checkable theme action; sync the View→"Snap to Grid" action check state.
- [ ] Step 3: Edit menu: add separator + "Preferences…" (`Ctrl+,`), opening the dialog (non-modal not required; modal exec fine, following `ManageModelsDialog` pattern). Connect `changed()` → re-read settings and apply same routine as startup.
- [ ] Step 4: View menu: add checkable "Snap to &Objects" (`Ctrl+Shift+G`) next to "Snap to &Grid"; toggles `snap_objects_` + persists `snap/objectsEnabled`; keep it synced when changed from the dialog. Both checkable actions reflect settings at startup.
- [ ] Step 5: main.cpp: if `ui/language` != `system`, use it in place of `QLocale::system().name()` for the translator load.
- [ ] Step 6: Add the new source to `gui/CMakeLists.txt`; build; run app offscreen and screenshot-verify dialog renders (reuse `gui_harness` approach or manual run). Commit `gui: add Edit → Preferences with persisted snap/theme/language settings`.

### Task 5: i18n strings

**Files:**
- Modify: `resources/i18n/ichnos_en.ts`, `resources/i18n/ichnos_pt_BR.ts`

- [ ] Step 1: Add translation entries for all new `tr()` strings (Preferences labels, checkboxes, buttons, tooltip/hint texts) with pt-BR translations (e.g. "Snap to objects" → "Ajustar a objetos", "Preferences…" → "Preferências…", "Language changes take effect after restart." → "A mudança de idioma entra em vigor após reiniciar.").
- [ ] Step 2: Rebuild — the existing lrelease step recompiles `.qm`; verify `.qm` files are regenerated without errors. Commit `i18n: add Preferences and object-snap strings (en/pt_BR)`.

### Task 6: Changelog + final verification

**Files:**
- Modify: `CHANGELOG.md`

- [ ] Step 1: Add entries under the existing fix section (or new "Added" block): Preferences dialog (snap/grid/theme/language, persisted), object snapping with smart guides, View → Snap to Objects.
- [ ] Step 2: Full clean-ish verification: `cmake --build build/debug -j$(nproc)`; `ichnos_unit_tests` and `ichnos_gui_tests` both green; manual smoke: launch app, Edit → Preferences… change theme/snap, drag an object near another → guides appear, alignment lands, guides vanish on release; restart app → settings persisted.
- [ ] Step 3: Commit `docs: changelog for preferences and object snap` (fold into Task 4/6 commit if preferred).

**Notes for the implementer:**
- Do not snap during resize/rotate/pen — move-only, per spec.
- Guides span the whole canvas widget (screen space), not just the artboard.
- `snap_threshold_doc()` stays grid-specific (it includes the `grid_step * 0.45` cap); object snap uses only `snap_tolerance_px_ / zoom_`.
- `QSettings` org/app are already "Ichnos"/"Ichnos" (set in `main.cpp`); tests must point `QSettings::setPath`/use a temp org name to avoid clobbering real user settings.
