# Plano — Separação de formas na vetorização + tolerância para contornos finos

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Cada componente conexa do traço vira um objeto movível separadamente (Mono/Color), com tolerância adaptativa para traços finos no Mono e recorte opcional da página ao conteúdo.

**Architecture:** O pipeline já produz loops individuais (`marching_squares`) antes de juntá-los num caminho composto. A separação é decisão de **montagem**: agrupar loops por contenção (floresta de inclusão: cada loop não contido = componente raiz; furos attaches ao loop externo mais interno), fitting por componente e emissão de um objeto por componente. Tolerância fina por componente só no Mono; page-fit via viewBox (sem reescrever geometria).

**Tech Stack:** C++20, Qt 6 (GUI), CMake presets (`debug`), Catch-like framework interno (`tests/unit/test_framework.hpp`).

**Spec:** `docs/superpowers/specs/2026-12-16-vectorization-separation-design.md`

## Global Constraints

- Build: `cmake --build --preset debug`; testes: `ctest --preset debug`. Warnings são erro (`-Werror`), C++20.
- Determinismo: SVG byte-idêntico entre runs (teste existente em `test_geom_trace.cpp`).
- Testes pinados existentes devem continuar passando: anel com furo = 1 objeto / 2 subpaths; disco limpo = 4 cubics; color = 3 pastas "Preenchimento"; centerline "+" = 1 path; seam de borda compartilhada (`test_render_cli.cpp`).
- Nomes pt-BR: componentes múltiplos → `"Forma N"` (fill) / `"Traco N"` (stroke); componente único mantém o nome legacy (`"Contorno"`, `"Traco"`, `"camada N"`).
- Componente fino: `t < 4.0 px` → `rdp_epsilon = min(rdp, 0.25)`, `bezier_max_error = min(bez, 0.4)`. Tolerância adaptativa **somente Monochrome** (decisão do usuário; invariante de seam no Color).
- Page-fit: recorte por viewBox, margem **16 px**; métricas de qualidade (CLI `--report/--metrics`, MCP, batch) ignoradas quando o fit mudou as dimensões.
- Separação default **ligada**; checkbox desabilitado em Centerline e PixelArt (padrão `update_mode_controls()`).
- `preserve_strokes` (path `"Traco"` de centerlines) e Centerline/PixelArt: emissão inalterada.

## Review Focus

1. **Loop de furo virar objeto próprio** — esperado: furo permanece subpath (evenodd) do objeto-mãe; pino: anel com furo = 1 objeto / 2 subpaths (teste existente + asserção de subpaths no Task 1).
2. **Dois ícones tocando/sobrepostos** — esperado: 2 objetos independentes (floresta de contenção, não conectividade); pino: par de blobs tocando → 2 objetos (Task 1).
3. **Ordem de leitura** — esperado: linhas de cima para baixo, dentro da linha esq→dir; pino: blobs em layout trocado → `"Forma 1"` no da esquerda/superior (Task 1).
4. **Orçamento `max_nodes` entre componentes** — esperado: soma de nós respeita `options.max_nodes` como hoje (pare de emitir); pino: folha 2 ícones com `max_nodes` pequeno → nós totais ≤ orçamento (Task 3).
5. **Habilitação dos toggles por modo** — esperado: desabilitados em PixelArt/Centerline, habilitados em Mono/Color; pino: teste GUI (Task 5).

---

### Task 1: Agrupamento de componentes + separação no Monochrome

**Files:**
- Create: `trace/include/ichnos/trace/components.hpp`
- Create: `trace/src/components.cpp`
- Modify: `trace/include/ichnos/trace/trace.hpp` (add `bool separate_shapes{true};` to `TraceOptions`)
- Modify: `trace/CMakeLists.txt` (registrar `src/components.cpp`)
- Modify: `trace/src/trace.cpp` (montagem mono, ~`:1268-1303`)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Produces (consumido pelas Tasks 2, 3, 4):
  ```cpp
  namespace ichnos::trace {
  struct LoopComponent {
      std::vector<std::vector<core::Point>> loops;  // externo primeiro, furos depois
      core::Rect bounds{};                          // bbox dos loops do componente
  };
  [[nodiscard]] std::vector<LoopComponent> split_loops_into_components(
      const std::vector<std::vector<core::Point>>& loops);
  [[nodiscard]] double estimated_stroke_thickness(const LoopComponent& comp);
  [[nodiscard]] std::vector<LoopComponent> sort_reading_order(std::vector<LoopComponent> comps);
  }
  ```
  Regras: point-in-polygon (ray cast) sobre vértice representativo de cada loop; loop atribuído ao externo que o contém mais internamente; raízes (não contidas) = componentes, na ordem de entrada. `sort_reading_order`: banda de altura `0.6 × mediana das alturas`, chave `(floor(center_y / banda), center_x)`. `estimated_stroke_thickness`: com furo `(A_ext − ΣA_furos) / P_ext`; sem furo retorna `+inf` (Task 2 consome).
- Consumes: `core::Point/Rect`, `geom::signed_polygon_area` (`geom/geom.hpp`), `fit_loop_with_search(loop, options, min_area, nodes_out, dropped_out)` (`trace/src/trace.cpp:485`).

- [ ] **Step 1: Escrever o teste que falha**

```cpp
TEST_CASE("Monochrome sheet separates connected components into objects") {
    // Dois blobs 30x30 em (20,20) e (90,20) sobre 160x80 branco.
    // Trace mono (preset Logo). REQUIRE: root tem 2 filhos;
    // nomes "Forma 1" (esquerdo) e "Forma 2"; fill = foreground_color;
    // fill_rule == EvenOdd em ambos.
}
TEST_CASE("Touching blobs stay separate objects") {
    // Dois blobs 30x30 tocando exatamente na borda (x=50..80 e x=80..110).
    // REQUIRE: 2 objetos (contenção, não conectividade).
}
TEST_CASE("Hole loop never becomes its own object") {
    // Anel externo 60x40 com furo 30x15 (preset Logo, mono).
    // REQUIRE: 1 objeto; subpaths (MoveTo count) == 2.
}
```

- [ ] **Step 2: Rodar para verificar falha**

Run: `cmake --build --preset debug --target ichnos_unit_tests && ctest --preset debug -R ichnos_unit_tests`
Expected: FAIL (hoje emite 1 objeto "Contorno" para a folha).

- [ ] **Step 3: Implementar `components.hpp/.cpp`**

Assinaturas acima; corpo: ray cast + floresta de contenção + bbox unido + ordenação por banda. Sem dependência nova. Adicionar `bool separate_shapes{true};` a `TraceOptions` (`trace.hpp`, junto de `discard_background`).

- [ ] **Step 4: Reescrever a montagem mono em `trace.cpp`**

Substituir a chamada única `fit_loops(loops, ...)` (~`:1270`) por: `comps = sort_reading_order(split_loops_into_components(loops))`; se `!options.separate_shapes` ou `emitted_stroke`: caminho legado intacto (um objeto). Senão, por componente em ordem: `fit_loop_with_search` por loop do componente acumulando `nodes/removed`, respeitando `options.max_nodes` (parar de emitir ao exceder, como hoje no Color); montar `PathData` por componente; emitir um SceneObject por componente com `fill_rule = EvenOdd`. Nome: `comps.size() == 1` → legado (`"Contorno"`); senão `"Forma " + std::to_string(i + 1)`. Stats (`path_count`, `node_count`) continuam somando todos os componentes.

- [ ] **Step 5: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS (incluindo os pinados: anel/furo = 1 objeto/2 subpaths, disco, determinismo).

- [ ] **Step 6: Commit**

```bash
git add trace/include/ichnos/trace/components.hpp trace/src/components.cpp trace/CMakeLists.txt trace/src/trace.cpp tests/unit/test_geom_trace.cpp
git commit -m "trace: separate monochrome contours into per-component objects"
```

---

### Task 2: Tolerância adaptativa para componentes finos (Mono)

**Files:**
- Modify: `trace/src/trace.cpp` (montagem mono do Task 1)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: `estimated_stroke_thickness(comp)` (Task 1); `TraceOptions::rdp_epsilon`, `bezier_max_error`.

- [ ] **Step 1: Escrever o teste que falha**

```cpp
TEST_CASE("Thin outline contours trace within budget") {
    // 200x120 branco; anel circular traço 3 px (raio ext 40, int 37).
    // Trace mono Logo; render; amostrar cada cubic a 32 passos e medir
    // distância ao pixel de borda do source (métrica do teste
    // "Traced thin ring keeps every curve within budget of the contour").
    // REQUIRE: worst <= 2.0; REQUIRE: node_count < 200.
}
```
Se o traço de 3 px não reproduzir a falha (worst ≤ 2.0 mesmo antes do fix), afinar para 2 px até ficar red.

- [ ] **Step 2: Rodar para verificar falha**

Run: `ctest --preset debug -R ichnos_unit_tests`
Expected: FAIL com `worst > 2.0` (rdp 0.75 come o traço de 3 px).

- [ ] **Step 3: Implementar o clone de tolerância**

Na montagem mono, antes de fitting por componente: `auto opts_c = options; if (estimated_stroke_thickness(comp) < 4.0) { opts_c.rdp_epsilon = std::min(opts_c.rdp_epsilon, 0.25); opts_c.bezier_max_error = std::min(opts_c.bezier_max_error, 0.4); }` e usar `opts_c` no `fit_loop_with_search` do componente. Nada mais muda.

- [ ] **Step 4: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS (teste fino green; disco/logo grosos inalterados).

- [ ] **Step 5: Commit**

```bash
git add trace/src/trace.cpp tests/unit/test_geom_trace.cpp
git commit -m "trace: tighten fit tolerance for thin monochrome components"
```

---

### Task 3: Separação no Color (objetos por componente dentro da pasta de cor)

**Files:**
- Modify: `trace/src/trace.cpp` (montagem color, ~`:1622-1660`)
- Test: `tests/unit/test_geom_trace.cpp`

**Interfaces:**
- Consumes: `split_loops_into_components`, `sort_reading_order` (Task 1); `fit_loops(loops, options, nodes, removed, min_area)` (uniforme — **sem** tolerância adaptativa aqui).

- [ ] **Step 1: Escrever o teste que falha**

```cpp
TEST_CASE("Color mode separates components inside color folders") {
    // 120x120: blob vermelho 30x30 em (10,10) e (70,10); blob azul 30x30 em (10,70).
    // Trace color (max_colors 4, auto off). REQUIRE: root com 2 pastas
    // "Preenchimento <hex>"; pasta vermelha com 2 filhos ("Forma 1", "Forma 2");
    // pasta azul com 1 filho nome legado. REQUIRE: nodes totais <= max_nodes
    // quando max_nodes pequeno (Review Focus 4): rodar com max_nodes=40 e
    // CHECK stats.node_count <= 40.
}
```

- [ ] **Step 2: Rodar para verificar falha**

Run: `ctest --preset debug -R ichnos_unit_tests`
Expected: FAIL (1 caminho por cor hoje).

- [ ] **Step 3: Implementar**

Após `align_complementary_loops`, por camada: `comps = sort_reading_order(split(loops))`; se `!options.separate_shapes`: legado (1 caminho). Senão por componente: `fit_loops(comp.loops, options, ...)`; emitir um path_obj dentro da pasta `"Preenchimento HEX"`; nome: camada com 1 componente → legado `"camada N"`; senão `"Forma N"` reiniciando por pasta. `total_nodes`/`max_nodes` continuam cumulativos entre componentes e camadas.

- [ ] **Step 4: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS (seam test e "3 pastas" inalterados).

- [ ] **Step 5: Commit**

```bash
git add trace/src/trace.cpp tests/unit/test_geom_trace.cpp
git commit -m "trace: separate color layers into per-component objects"
```

---

### Task 4: Page-fit por viewBox + métricas ignoradas sob crop

**Files:**
- Modify: `trace/src/trace.cpp` (pós-montagem em `trace_image`, antes do return)
- Modify: `cli/src/main.cpp` (bloco `cfg.metrics || cfg.report`, ~`:429-443`)
- Modify: `mcp/src/mcp_server.cpp` (bloco quality em `tool_trace_image`, ~`:822-833`)
- Modify: `gui/src/batch_trace.cpp` (~`:73-80`)
- Test: `tests/unit/test_geom_trace.cpp`, `tests/unit/test_render_cli.cpp`

**Interfaces:**
- Consumes: `Document::set_dimensions(w, h, ViewBox{min_x, min_y, width, height})` (`core/document.hpp:48`), `Document::object_bounds(id)` (`:96`); `TraceOptions::fit_page_to_content`.

- [ ] **Step 1: Escrever os testes que falham**

```cpp
TEST_CASE("fit_page_to_content crops the viewBox to content with 16px margin") {
    // Folha 2 blobs (Task 1) com opts.fit_page_to_content = true, mono.
    // REQUIRE: doc.width() == bbox_largura + 32; doc.height() == bbox_altura + 32;
    // view_box() == {min_x - 16, min_y - 16, width + 32, height + 32}.
    // E dois write_svg byte-idênticos (determinismo sob crop).
}
```
```cpp
// test_render_cli.cpp: CLI com --fit-page --report em folha 2 blobs:
// CHECK: saída do report NÃO contém "IoU"; sem --fit-page: contém.
```

- [ ] **Step 2: Rodar para verificar falha**

Run: `ctest --preset debug -R ichnos_unit_tests`
Expected: FAIL (campo não existe).

- [ ] **Step 3: Implementar o crop**

Em `trace_image`, após montagem: se `options.fit_page_to_content` e o documento tem filhos na root: `bbox = união de object_bounds(child)`; `set_dimensions(bbox.width + 32, bbox.height + 32, ViewBox{bbox.x - 16, bbox.y - 16, bbox.width + 32, bbox.height + 32})`. Geometria intocada.

Nos três consumidores de métrica: só avaliar qualidade quando as dimensões do documento coincidirem com as da imagem source (como o preview GUI já faz em `trace_panel.cpp:831`); caso contrário pular o bloco (sem `have_quality`/sem campos no JSON).

- [ ] **Step 4: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add trace/src/trace.cpp cli/src/main.cpp mcp/src/mcp_server.cpp gui/src/batch_trace.cpp tests/unit/test_geom_trace.cpp tests/unit/test_render_cli.cpp
git commit -m "trace: optional page crop via viewBox; skip metrics under crop"
```

---

### Task 5: Toggles no painel Vectorize

**Files:**
- Modify: `gui/include/ichnos/gui/trace_panel.hpp` (membros `QCheckBox* separate_shapes_cb_{nullptr}; QCheckBox* fit_page_cb_{nullptr};`)
- Modify: `gui/src/trace_panel.cpp` (ctor form rows, `update_mode_controls`, `current_options`)
- Test: `tests/unit/test_gui.cpp`

**Interfaces:**
- Consumes: `TraceOptions::separate_shapes`, `TraceOptions::fit_page_to_content` (Tasks 1/4); padrão `update_mode_controls()` (`trace_panel.cpp:490`).

- [ ] **Step 1: Escrever o teste que falha**

```cpp
TEST_CASE("Vectorize toggles: separate shapes and fit page") {
    // localizar checkboxes por accessibleName "Separate shapes into objects"
    // e "Fit page to content". REQUIRE: existem; primeiro checked, segundo não.
    // set_tool(PixelArt equivalent) via mode combo index 2 → REQUIRE: ambos disabled.
    // mono + folha 2 blobs + apply → documento com 2 objetos; mover um por
    // mouse events (padrão do teste snap) → o outro não se move.
}
```

- [ ] **Step 2: Rodar para verificar falha**

Run: `ctest --preset debug -R ichnos_gui_tests`
Expected: FAIL (checkboxes não existem).

- [ ] **Step 3: Implementar**

Duas linhas no form (após `ignore_white_cb_`): `separate_shapes_cb_` (checked) e `fit_page_cb_` (unchecked) com tooltips explicando; em `update_mode_controls`: `const bool fill_modes = is_color || mode == Monochrome; separate_shapes_cb_->setEnabled(fill_modes); fit_page_cb_->setEnabled(fill_modes);`; em `current_options`: `opts.separate_shapes = separate_shapes_cb_->isChecked(); opts.fit_page_to_content = fit_page_cb_->isChecked();`.

- [ ] **Step 4: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add gui/include/ichnos/gui/trace_panel.hpp gui/src/trace_panel.cpp tests/unit/test_gui.cpp
git commit -m "gui: vectorize toggles for shape separation and page crop"
```

---

### Task 6: Wiring CLI + MCP

**Files:**
- Modify: `cli/src/main.cpp` (`CliTraceConfig`, parse, `trace_options()`, usage)
- Modify: `mcp/src/mcp_server.cpp` (schema `trace_image` + `tool_trace_image`)
- Test: `tests/unit/test_render_cli.cpp`, `tests/unit/test_mcp.cpp`

**Interfaces:**
- Consumes: flags novas; schema JSON `{"separate_shapes": bool, "fit_page": bool}` opcionais.

- [ ] **Step 1: Escrever os testes que falham**

```cpp
// test_render_cli.cpp: folha 2 blobs → SVG de saída com 2 elementos <path>
// por default; com --no-separate-shapes → 1. Com --fit-page: atributo viewBox
// com min != 0.
// test_mcp.cpp: tool_trace_image com separate_shapes=false → documento 1 objeto.
```

- [ ] **Step 2: Rodar para verificar falha**

Run: `ctest --preset debug -R "ichnos_unit_tests|ichnos_mcp_tests"`
Expected: FAIL (flags desconhecidas / param ignorado).

- [ ] **Step 3: Implementar**

CLI: `std::optional<bool> separate_shapes; std::optional<bool> fit_page;` em `CliTraceConfig`; parse `--separate-shapes` / `--no-separate-shapes` / `--fit-page`; aplicar em `trace_options()`; linhas no usage. MCP: dois params booleanos no schema; em `tool_trace_image`: `if (args.contains("separate_shapes")) opts.separate_shapes = args.value("separate_shapes").toBool();` idem `fit_page`.

- [ ] **Step 4: Rodar testes**

Run: `ctest --preset debug`
Expected: PASS.

- [ ] **Step 5: Commit**

```bash
git add cli/src/main.cpp mcp/src/mcp_server.cpp tests/unit/test_render_cli.cpp tests/unit/test_mcp.cpp
git commit -m "cli/mcp: expose shape separation and page crop options"
```
