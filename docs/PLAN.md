# PLAN.md — Plano tecnico de evolucao do Ichnos (Etapa C)

> Derivado de `docs/audit/AUDIT.md` (Etapa A) e `docs/audit/BENCHMARK.md` (Etapa B).
> Regra de ouro: **cada fase tem criterio de aceitacao medido**, executando
> `bench/compare/compare.py` e `tests/data/audit_baseline.py` antes/depois. Se a metrica
> nao melhorar, a mudanca e revertida ou justificada em um ADR.

---

## 1. Metas (numeros, nao adjetivos)

| Categoria | Metrica | Hoje (v1.0.0) | Meta D1 | Referencia a bater |
|---|---|---|---|---|
| cursor_ai (mono) | IoU / Hausdorff max. | 0,9639 / 7,6 px | **>= 0,995 / <= 0,5 px** | Potrace 0,9927 / 1,41 px |
| cursor_ai (mono) | comandos de caminho | 30 | <= 20 | Potrace 8 |
| cursor_ai | tempo total | 32 ms | < 1 s (manter) | — |
| cursor_ai (cor) | cores na saida | 2 (inclui fundo branco) | 1, **sem fundo** | — |
| mascot_cartoon (cor) | IoU | 0,4139 | **>= 0,99** | VTracer 0,9937 |
| logo_color | IoU | 0,9882 | >= 0,99 | VTracer 0,9946 |
| icon_64 | IoU | 0,9434 | >= 0,97 | VTracer 0,9740 |
| pixel_sprite/spritesheet | SSIM | 1,0000 | **manter 1,0000** | melhor da classe |
| determinismo | bytes identicos | sim | **manter** | — |
| fluxo GUI | cliques ate SVG editavel | 2 | 2 (manter), 1 no "solte e vetorize" | — |
| preview ao arrastar slider | latencia | — | < 300 ms | documento |

Metas de eficiencia (D2): logo 1024 px < 1 s (ja ocorre: 22-90 ms), edicao fluida com 10 mil nos
(>= 60 fps de interacao), SVG de 5 MB abrindo em < 2 s, zero congelamento perceptivel.

---

## 2. Fases (ordem de execucao)

Cada fase = um ou mais commits pequenos, com build limpo (`-Werror`), testes verdes
(Release + ASan/UBSan + TSan) e tabela antes/depois no commit.

### Fase 0 — Correcoes de baixo risco, alto valor (~1 dia)

| Item | Arquivos | Criterio de aceitacao |
|---|---|---|
| CLI: flags independentes de ordem (`--preset` vira base, nao substitui) | `cli/src/main.cpp` | `--mode color --preset logo` produz cor; teste de regressao novo |
| CLI: `--version` a partir do CMake (`1.0.0`) | `cli/src/main.cpp`, `CMakeLists.txt` | `ichnos-cli --version` = versao do projeto |
| i18n: compilar `.ts` -> `.qm` e instalar | `gui/CMakeLists.txt`, `resources/i18n` | GUI em pt-BR no sistema pt-BR |
| `bench` e `fuzz` registrados no CTest | `bench/CMakeLists.txt`, `tests/fuzz` | `ctest` executa ambos |
| Autosave para documentos sem caminho (diretorio de rascunhos) | `gui/src/main_window.cpp` | documento novo e autosalvo |
| `.gitignore` dos bytecodes Python (feito) | repo | — |

### Fase 1 — Fundacoes de qualidade e medicao (~3 dias)

1. **Relatorio de qualidade como valor de primeira classe** (`trace::QualityReport`):
   nos, caminhos, cores, bytes, erro max./med., IoU, SSIM canonico, tempo por estagio.
   - novo: `trace/include/ichnos/trace/quality.hpp`, `trace/src/quality.cpp` (sem Qt);
   - `TraceStats` passa a carregar o relatorio; `render::compute_ssim` delegada para a
     implementacao canonica (Gaussiana 11x11) — elimina os "dois SSIM".
   - CLI: `--report` (texto + JSON); GUI: ficha de metricas completa; MCP:
     `trace_image`/`render_preview` devolvem o relatorio.
   - **Aceitacao:** benchmarks repetiveis via `bench/compare`; teste de unidade para cada metrica.
2. **Determinismo verificavel em teste** (ida e volta + bytes iguais em 3 execucoes).

### Fase 2 - Motor de vetorizacao: cor (~1 semana) - **prioridade maxima**

| Etapa | O que entra | Criterio medido |
|---|---|---|
| 2.1 | Imagem em **Lab**, histograma + agrupamento; **fusao por dE** (limiar configuravel, padrao sensato); pixels de AA nao geram cor propria; contagem real de cores | mascot: paleta = 6 cores reais; icon_64: >= 0,97 IoU |
| 2.2 | **Deteccao de fundo** pela borda (mediana robusta, tolera ruido/degrade); **descartado por padrao**; opcao manter fundo (+ flag CLI) | cursor cor: 1 caminho, **sem** grupo de fundo branco |
| 2.3 | **Mapas de cobertura continua por cor + marching squares com interpolacao linear no nivel 0,5** (nunca a fronteira de pixels binarizados) | cursor mono Hausdorff max. <= 0,5 px; IoU >= 0,995 |
| 2.4 | **Estrategia de camadas sem engrossar**: recorte (cutout) como padrao; comparacao empilhado x recortado por tipo de imagem (ADR 0006) | espessura do traco dentro de 3 % em todas as varreduras |
| 2.5 | Despeckle por area **relativa** ao tamanho da imagem (padrao sensato, configuravel) | zero componentes abaixo da area minima; nada de detalhe comido |
| 2.6 | Saida limpa: nomes uteis (Contorno, Preenchimento, cor em Hex), fill-rule evenodd em caminhos compostos, viewBox igual as dimensoes (com opcao de recorte ao conteudo), coordenadas arredondadas configuraveis, sem atributos redundantes | cursor mono: **1 caminho composto**, <= 60 nos, preto, sem fundo |

### Fase 3 - Motor de vetorizacao: curvas e otimizacao (~1 semana)

| Etapa | O que entra | Criterio medido |
|---|---|---|
| 3.1 | **Deteccao de cantos** (angulo/curvatura) + retas por minimos quadrados total com **intersecao exata** | segmentos retos desviam <= 0,3 px de reta perfeita |
| 3.2 | **Bezier (Schneider) com continuidade G1** nas juncoes suaves; cantos arredondados pequenos = arcos/Beziers limpos | cursor: cantos sem blob, sem espinhos |
| 3.3 | **Primitivas + simplificacao**: circulo/elipse/retangulo/retangulo arredondado quando o erro < tolerancia; colineares unidos | sprite/icone: nos <= referencia |
| 3.4 | **Busca automatica de tolerancia**: menor numero de nos dentro de um orcamento de erro (metrica contra o original) | cursor <= 60 nos com IoU >= 0,995; logo_color <= VTracer em nos com IoU >= 0,99 |
| 3.5 | Modo P&B usa 2.3, 2.5, 3.1-3.4 | cursor mono = criterios do documento (todos) |

### Fase 4 - Modos especiais (~1 semana)

* **Pixel Art/Sprites** (manter): deteccao de grade real, fusao em retangulos, crispEdges,
  spritesheet -> 1 SVG por quadro, **sem suavizacao**. Aceitacao: SSIM 1,0000 mantido.
* **Preservar tracos** (centerline): largura quase constante (variacao < 5 %) -> linha central +
  stroke-width com linejoin/linecap corretos. Aceitacao: cursor mono pode sair como
  1 traco; pencil_sketch IoU >= 0,6 (hoje 0,356).
* **Centerline** revisado para tracos finos.

### Fase 5 - Eficiencia (~1 semana)

* **Cache de estagios** (mudar um slider recalcula so os estagios seguintes) - ADR 0007.
* **Preview em resolucao reduzida** durante o arraste; render final ao soltar; **debounce**.
* **Paralelismo**: por cor/camada e por blocos em pool de threads; cancelamento cooperativo;
  cancelar o job anterior quando o usuario mexer de novo.
* **Memoria**: shared_ptr/span em vez de copias de ImageBuffer; processar imagens grandes
  em blocos; pico medido e registrado.
* **Editor**: cache de renderizacao, LOD por zoom, atualizacao so de regioes modificadas.
* **Aceitacao**: preview < 300 ms; logo 1024 < 1 s; 10 mil nos a >= 60 fps de interacao;
  SVG 5 MB < 2 s; **nenhuma** metrica de tempo regride vs. Fase 0 (gate no CI).

### Fase 6 - Funcionalidades de fluxo (~1 semana)

Um passo (soltar -> resultado bom, com analise automatica do tipo); lote na GUI e CLI com
relatorio consolidado; paleta editavel (fundir/remover/trocar/travar); modo diferenca;
otimizacao automatica (menos nos dentro do orcamento); colar imagem da area de transferencia ->
SVG e copiar SVG; predefinicoes do usuario; historico de projetos recentes; desfazer/refazer
tambem para vetorizacao; MCP com relatorio de qualidade.

### Fase 7 - Design (~2 semanas)

Implementar docs/design/DESIGN.md: tokens, componentes proprios, icones, temas claro/escuro,
os tres fluxos (Inicio, Workspace de Vetorizacao, Editor), estados completos, animacoes
(<= 150 ms, respeitando reduzir movimento), atalhos configuraveis, paleta de comandos
(Ctrl+K), i18n pt-BR/en, **abrir sempre com ajustar a janela** e correcao de
enquadramento/escala. Revisao final comparando capturas com o prototipo.

### Fase 8 - Testes, documentacao e entrega (~1 semana)

CTest + doctest/Catch2: parser/writer (ida e volta), geometria, comandos/desfazer, **regressao
de vetorizacao com IoU/SSIM/Hausdorff**, determinismo, fuzzing dos parsers; **falhar o CI se
qualidade ou numero de nos piorar alem do limite**; teste de GUI offscreen nos fluxos principais;
README renovado (comparativo antes/depois e contra Potrace/VTracer/Inkscape, GIFs do fluxo,
instalacao AppImage/.deb, uso de GUI/CLI/MCP); CHANGELOG, ADRs e THIRD_PARTY_LICENSES.md
atualizados.

---

## 3. Riscos e mitigacoes

| Risco | Impacto | Mitigacao |
|---|---|---|
| Marching squares mudar topologia (furos invertidos) | qualidade regride | testes de invariantes (area sinalizada, paridade de subcaminhos) + gate de IoU |
| Paralelismo quebrar determinismo | viola restricao do projeto | regras de ordem deterministicas + teste de bytes em 3 execucoes (ADR 0012) |
| Fusao por dE comer cores legitimas | perda de cor | limite configuravel + comparacao com paleta ground-truth dos sinteticos |
| Cache de estagios com bug de invalidacao | resultado velado | chave de cache = hash dos parametros do estagio + teste |
| Redesign atrasar o motor | escopo | FASES 2-3 primeiro; design e Fase 7 e pode esperar |
| Perf regredir ao adicionar qualidade | meta de velocidade | gate de tempo no CI com alerta de regressao |

---

## 4. ADRs (decisoes de arquitetura)

docs/decisions/ - novos registros:

| ADR | Decisao |
|---|---|
| 0003 | Quantizacao de cores em Lab com fusao perceptual (dE), substituindo median-cut RGB |
| 0004 | Contornos sub-pixel por marching squares com interpolacao no nivel 0,5 sobre mapas de cobertura continua |
| 0005 | Poligono otimo + ajuste de Bezier com orcamento de erro (licao do Potrace) |
| 0006 | Camadas por recorte (cutout) por padrao, com comparacao medida empilhado x recortado |
| 0007 | Cache de estagios do pipeline + preview em baixa resolucao + debounce |
| 0008 | Relatorio de qualidade canonico (IoU/SSIM/Hausdorff/tempo) compartilhado por GUI, CLI e MCP |
| 0009 | Flags da CLI independentes de ordem; preset como base |
| 0010 | Sistema de design proprio (tokens, QSS, componentes, icones, temas) em vez do estilo padrao do Qt |
| 0011 | CI com gates de qualidade (IoU/nos) e de desempenho |
| 0012 | Politica de determinismo: mesma entrada + parametros = mesmo SVG byte a byte, inclusive com threads |

---

## 5. Como medir cada fase (comandos)

```bash
# baseline/estado atual (Etapa A)
PYTHONPATH=build/audit-python python3 tests/data/audit_baseline.py
# benchmark contra as referencias (Etapa B)
LD_LIBRARY_PATH=... BENCH_TOOLS_DIR=... PYTHONPATH=build/audit-python python3 bench/compare/compare.py
# testes e sanitizadores
ctest --test-dir build/release --output-on-failure
ctest --test-dir build/asan-ubsan --output-on-failure
ctest --test-dir build/tsan --output-on-failure
```

Os resultados de cada fase sao copiados para docs/audit/phases/<fase>/ com o diff das
metricas no commit.

