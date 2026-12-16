# Design — Separação de formas na vetorização + qualidade de contornos finos

Data: 2026-12-16
Status: aprovado em conversa (approach + decisões abaixo); revisão de builder pendente.

## Intent e por quê

O usuário vetorizou uma folha com 15 ícones USB separados e recebeu **um único
objeto** ("Contorno") cobrindo a folha inteira: nada se move separadamente, a
seleção engloba todos os ícones e os espaços em branco entre eles, e os
contornos finos (linha do meio da folha) saem deformados. Ele quer que a
vetorização reconheça as formas separadas — cada ícone movível e editável
individualmente — sem tratar a imagem como uma composição única, e qualidade
de fit comparável a ferramentas parecidas (potrace, Inkscape Trace,
Illustrator Image Trace).

## O que existe hoje (grounding)

- Mono/centerline: `fit_loops(loops, options, nodes, removed, min_area)`
  (`trace/src/trace.cpp:1067`, chamado em `:1270`) junta **todos** os loops
  fitted num único `PathData combined`, emitido como **um** SceneObject
  ("Contorno"/"Traco", `trace.cpp:1284`). O pipeline já calcula cada loop
  individualmente antes de juntar — a separação é decisão de **montagem**.
- Color: `fit_loops` em `:1641`; a montagem agrupa por cor em pastas
  ("Preenchimento N"), cada pasta com um caminho composto por cor.
- `TraceOptions.discard_background` / `ignore_white_bg` só existem para o modo
  Color (`trace.hpp:47`, `trace.cpp:1371`). No mono o branco não é objeto: é a
  prancheta, cujas dimensões são as da imagem (`set_dimensions`, `:1277`).
- Tolerâncias do fit vêm de `TraceOptions` (preset): `rdp_epsilon`,
  `bezier_max_error` aplicados **igualmente** a todos os loops
  (`fit_loop_with_search`, budget em `:489`). Contornos finos (traço de 2–3 px)
  são simplificados além do recuperável antes do fit → deformação.
- GUI: `TracePanel` (`gui/src/trace_panel.cpp`) monta options em
  `current_options()` (`:552`) e aplica via sinal `trace_applied`
  (substitui o documento inteiro).
- MCP expõe `trace_image` com options do preset Logo (`mcp/src/mcp_server.cpp:785`);
  CLI tem flags `--mode/--preset/--colors/--auto-colors/--report` etc.
- Testes existentes que pinam a montagem atual: anel com furo espera **1 objeto
  com 2 subpaths** (`test_geom_trace.cpp` "Monochrome trace with hole…",
  `move_count == 2`); disco limpo espera 1 path; color espera 3 pastas de cor.

## Goals

1. Cada componente conexa do traço (cada ícone de uma folha) vira **um objeto
   do documento**, movível/editável separadamente; furos continuam furos do
   próprio objeto (evenodd), nunca viram objetos soltos.
2. Modo Color mantém as pastas por cor; dentro de cada pasta, um objeto por
   componente conexa.
3. Nomes em ordem de leitura (topo→base, esq→dir): "Forma N" / "Traco N".
4. Toggle no painel Vectorize: "Separar formas em objetos" — **ligado por
   padrão**; desligado, comportamento atual (um caminho por cor).
5. Toggle "Ajustar página ao conteúdo": **desligado por padrão**; ligado, a
   página é recortada para a bbox do conteúdo com margem.
6. Tolerância adaptativa por componente: componentes finos (traço < ~4 px)
   recebem `rdp_epsilon`/`bezier_max_error` apertados; grossos mantêm os do
   preset. Objetivo: contornos de 2–4 px saem fiéis sem quebrar logos grossos.
   **Escopo decidido pelo usuário (builder-check r1): Monochrome apenas nesta
   mudança.** Color mantém as tolerâncias do preset — o invariante de borda
   compartilhada (`align_complementary_loops`) exige orçamento uniforme entre
   camadas ou um agrupamento por borda compartilhada, que fica como tarefa
   futura própria. Color ganha separação, não tolerância adaptativa.
   **Ruling (execução, Task 2): implementada e removida.** Evidência CLI na
   imagem USB do usuário: tolerâncias apertadas (rdp 0.25 / budget 0.4) dão
   IoU 0.855→0.870 e Hausdorff méd 0.543→0.497, mas Hausdorff MÁXIMO invariante
   (3.83 px) e 2x nós (500→979): o desvio residual é fringe de AA/JPEG, não
   tolerância. A mudança custa 2x nós por ~1.5pp de IoU → descarte. O teste
   "Thin outline contours trace within budget" fica na suíte como pino de
   regressão de fidelidade em formas finas; `estimated_stroke_thickness` fica
   reservada à tarefa futura de tolerância por borda no Color.
7. CLI e MCP expõem as duas opções novas (flags/params opcionais, defaults
   iguais aos do core).

## Non-goals

- Recortar/limpar SVG importado (separação é decisão do trace, não do editor).
- Reconhecimento semântico ("isto é um ícone USB"), auto-layout em grade,
  renomeação por conteúdo.
- Detectar spritesheet por gutters (já existe `trace_spritesheet`).
- Mudar presets existentes ou a qualidade de logos únicos (um componente só
  continua produzindo um objeto, com as tolerâncias do preset).

## Anti-goals

- Separação inegociável (sem escape hatch): usuários de logo único precisam
  do caminho único.
- Re-fit global com tolerâncias apertadas: custaria nós demais em logos grossos.
- Quebrar os testes de montagem atuais (anel com furo, disco, 3 pastas de cor).

## Constraints

- Determinismo: SVG byte-idêntico entre runs (teste existente).
- Performance: agrupamento por contenção é O(L²) em loops por camada; folhas
  típicas têm < 200 loops — aceitável sem índice espacial.
- API aditiva: novos campos em `TraceOptions` com defaults que preservam o
  comportamento de quem não os seta (separação default ON muda a saída mono —
  ver "Decisões" sobre os testes).
- Qt 6 / C++20, warnings como erro (`-Werror`), estilo do repo.

## Approaches

**A. Agrupar loops em componentes conexas na montagem (escolhido).**
Depois de `marching_squares`/coverage, agrupa loops por contenção geométrica
(loop A dentro de B → furo de B; florestas de inclusão = componentes). Cada
componente é fitted (com tolerância própria) e emitido como um objeto.
Trade-off: mexe na montagem dos três modos; qualidade fina exige groupar
**antes** do fit para escolher tolerância — possível porque os loops crus já
existem nesse ponto.

**B. Pós-processar o documento pós-trace (split do caminho composto).**
Separar subpaths por conectividade no editor/importador. Trade-off: serve para
SVG importado, mas perde a associação furo↔forma do trace original e vira
operação de editor, não de trace; contradiz "o trace já deve entregar formas".

**C. Segmentar a imagem em componentes e chamar o trace por componente.**
Melhor controle de tolerância e paralelismo, mas refactor pesado do pipeline
(cobertura, background, speckles por recorte) e risco de artefatos de costura
entre tiles. Descartado como desproporcional.

Escolhido **A**, com tolerância escolhida por componente **antes** do fit
(groupar loops crus → estimar espessura → clonar `TraceOptions` por
componente → `fit_loop_with_search` por componente → montar objeto por
componente).

## Decisões do usuário (em conversa)

- Separação por componente conexas, default **ligado**, com toggle.
- Página segue a imagem por padrão; "Ajustar página ao conteúdo" como toggle
  opcional (default desligado).
- Modo Color: pastas por cor mantidas; objetos por componente dentro delas.
- Nomes em ordem de leitura.

## Calls do builder (pode ajustar sem me perguntar)

- Heurística de espessura: para componente com furo (contorno oco), largura do
  traço `t = (A_ext − ΣA_furos) / P_ext` (área do anel / perímetro externo);
  `t < 4.0 px` → componente fino → `rdp_epsilon = min(rdp, 0.25)`,
  `bezier_max_error = min(bez, 0.4)`. Componente **sem** furo (forma cheia)
  nunca aperta: mantém as tolerâncias do preset. (A forma `2A/P` foi corrigida
  nesta revisão: para contornos ocos o loop externo cerca a área cheia do
  ícone e superestimaria a espessura.) Refinar com teste sintético se o corte
  em 4 px não bastar para traços de 2–3 px.
- Margem do page-fit: constante 16 px (ou token do repo se houver).
- Localização dos nomes: pt-BR ("Forma N"/"Traco N"), coerente com
  "Contorno"/"Preenchimento" existentes.
- Ordenação de leitura: por centro do bbox (linha ≜ ± altura mediana, depois x).
- Wiring MCP/CLI: params opcionais `separate_shapes`/`fit_page_to_content`
  (CLI `--separate-shapes/--no-separate-shapes`, `--fit-page`), defaults do core.

## Decisões do builder-check (round 1)

Perguntas do revisor que não dependem do usuário; respondidas aqui como calls
registrados (o usuário vê a lista na entrega):

1. **Escopo da separação: Monochrome + Color.** O checkbox fica **desabilitado**
   em Centerline e PixelArt (padrão `update_mode_controls()` já existente):
   PixelArt emite um objeto por bloco (separação é no-op) e Centerline junta
   polilinhas **abertas** encadeadas, onde contenção/furos não se aplicam e
   split por conectividade fragmentaria um desenho único em fragmentos (o teste
   "Centerline skeletonization on thin cross stroke" pina `path_count == 1`).
   Separação de traços múltiplos em Centerline fica adiada (non-goal).
2. **Page-fit = recorte por viewBox**, sem reescrever geometria:
   `width/height = bbox + 2·margem`, `viewBox.min = bbox.min − margem`.
   Renderer (`render.cpp:314-320`), canvas (`canvas_widget.cpp:434-438`) e
   writer/parser SVG (`svg_writer.cpp:284-286`) já honram origem de viewBox
   não-nula; translation de geometria produziria SVG exportado diferente sem
   benefício.
3. **Métricas de qualidade sob page-fit: ignoradas** quando o fit mudou as
   dimensões do documento (MCP `trace_image`, CLI `--report/--metrics`, batch
   trace) — coerente com o preview GUI que já pula IoU/SSIM em mismatch
   (`trace_panel.cpp:831`). Comparar contra a source recortada na mesma bbox é
   mais preciso mas fora do escopo desta mudança.
4. **Nomes:** componente único mantém o nome legacy ("Contorno"/"Traco", sem
   numeração) — preserva a saída de logo único e todos os testes pinados;
   numeração "Forma N"/"Traco N" só quando N > 1. No Color, a numeração
   **reinicia por pasta** de cor ("Forma 1..k" dentro de cada "Preenchimento").
5. **Tolerância adaptativa: Monochrome apenas** (resposta do usuário à
   pergunta de escopo do round 1). Justificativa registrada: invariante de
   seams no Color; traços finos em Color ficam para tarefa futura com
   agrupamento por borda compartilhada.

## O que fica para o builder

- Estrutura exata do grouping (point-in-polygon + bbox nesting; floresta).
- Onde clonar options por componente sem vazar estado entre camadas/cobertura.
- Ajustes nos testes que pinam montagem (anel com furo continua 1 objeto/2
  subpaths porque é **um** componente; folhas multi-ícone ganham N objetos —
  atualizar/expandir testes conforme).
- Detalhes de UI dos dois checkboxes (posicionamento na form existente).

## Estratégia de testes (red/green por tarefa)

1. Trace unit: folha sintética com 2 ícones → 2 objetos, furos como subpaths,
   nomes/ordem de leitura. (Falha hoje: 1 objeto.)
2. Trace unit: folha de contornos finos (traço 3 px) → desvio máximo ≤ 2.0 px
   (métrica do teste "Traced thin ring…") e N objetos.
3. Trace unit: page-fit → dims = bbox conteúdo + margem; sem toggle → dims da
   imagem.
4. GUI: toggles existem e ligam/desligam; apply de folha → objetos separados;
   mover um objeto por mouse event não move o outro.
5. Regression: suíte completa (5/5 ctest) + SVG determinístico.
