# AUDIT.md - Auditoria do Ichnos v1.0.0 (Etapa A)

> **Escopo:** auditoria do estado atual do Ichnos **antes de qualquer mudanca de codigo**.
> Revisao auditada: `e9fa431` (tag v1.0.0), Linux/Xubuntu, GCC 15.2, Qt 6.10.2, CMake 4.2.3 + Ninja.
> Todas as medicoes abaixo foram executadas nesta revisao; scripts, logs e artefatos estao em
> `docs/audit/evidence/` e `docs/audit/baseline/`. Nada neste documento e opiniao sem numero.

---

## 1. Resumo executivo

O Ichnos v1.0.0 **compila limpo, passa nos sanitizadores e tem uma arquitetura de boa fe**
(camadas core/svg/geom/trace/render, `std::expected` nas bordas, thread de trabalho com
cancelamento cooperativo na vetorizacao, escrita atomica, parser SVG com defesas XXE).
Isso nao esta em duvida e deve ser preservado.

O programa esta, porem, **muito abaixo do nivel profissional exatamente nas tres frentes
previstas**, e a Etapa A conseguiu provar cada uma com medicao:

1. **Vetorizacao (critica).** O caso de teste principal (`cursor_ai.jpg`, 1408x768, a imagem
   real do usuario) termina em **IoU 0,964 / Hausdorff max. 7,6 px** - os criterios de
   aceitacao exigidos sao **IoU >= 0,995 e desvio <= 0,5 px**. A ponta da seta e **achatada e
   engordada** (+19 px numa linha de varredura), cantos viram *blobs*, e no modo cor o
   **fundo branco vira um objeto do tamanho do canvas**. Pior: a quantizacao de cores
   **funde cores chapadas distintas** - no `mascot_cartoon` o rosto laranja desaparece
   (IoU **0,414**): a vetorizacao padrao de uma ilustracao simples e inutilizavel.
2. **Eficiencia do fluxo.** A CLI tem um bug de **ordem de flags** (`--preset` apaga flags
   anteriores), `--version` entrega `0.1.0` num projeto `1.0.0`, metricas de qualidade nao
   existem em nenhuma camada (GUI, CLI e MCP), e a GUI nao tem colar/area de transferencia,
   lote, paleta editavel, modo diferenca, projetos recentes nem predefinicoes - e as
   traducoes pt-BR/en **nunca sao carregadas** (os `.qm` nao sao compilados).
3. **Interface.** A interface e o "Qt padrao" com tokens proprios, mas o fluxo principal
   (vetorizar) mora num painel lateral pequeno, sem tela dedicada, sem *split* grande, sem
   analise automatica do tipo de imagem e sem relatorio de qualidade.

**Conclusao da Etapa A:** os problemas tem causa raiz identificada e localizada
(arquivo:linha), sao mensuraveis e sao atacaveis por fases sem reescrever o projeto do zero.
A Etapa B (benchmark) e a Etapa C (plano + design) podem comecar.

---

## 2. Metodologia e ambiente

| Item | Valor |
|---|---|
| Revisao | `e9fa431` (`git rev-parse HEAD`) |
| SO / kernel | Xubuntu (ver `evidence/environment.txt`) |
| Compilador | GNU g++ 15.2.0 |
| Build | `cmake --preset release` (Ninja), `ICHNOS_WARNINGS_AS_ERRORS=ON` |
| Avisos obrigatorios | `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wold-style-cast` |
| Qt | 6.10.2 (QMake 3.1) |
| Sanitizadores | ASan+UBSan e TSan, ambos pelos presets do projeto |
| Metricas | IoU de foreground, SSIM (Gaussiana 11x11 sigma=1,5, Rec.709), Hausdorff simetrico (max e media) sobre fronteiras 8-conexas, numero de nos/caminhos/cores, bytes, tempo (GNU `time -v`) e pico de RSS |
| Scripts | `tests/data/audit_baseline.py` (baseline), `tests/gui_shots/capture.cpp` (telas), `evidence/quantize/palette_probe.cpp` (sonda da paleta), `evidence/render/alpha_composite_analysis.py` (composicao Alpha correta) |

**Nota de metodo:** o Ichnos renderiza PNG com **fundo transparente por padrao**
(`render_document(..., background = Color::transparent())`, `render/include/ichnos/render/render.hpp:30`).
Comparacoes ingenuas (converter para RGB sem compositar) produzem quadrados pretos fantasmas -
foi um erro que esta auditoria cometeu e corrigiu; todas as comparacoes visuais aqui
compositam sobre branco antes de medir.

---

## 3. A1 - Compilar, rodar e testar

### 3.1 Build do zero (limpo)

```
rm -rf build/release && cmake --preset release && cmake --build build/release -j$(nproc)
```

* **0 avisos, 0 erros** com `-Werror` e o conjunto completo de avisos (log:
  `evidence/logs/build-release-warnings.log`). **Este e um ponto forte do projeto.**
* Presets `debug`, `asan-ubsan`, `tsan`, `release` existem e funcionam (build reproduzivel
  por preset: requisito do documento satisfeito).

### 3.2 Testes

| Alvo | Casos | Assercoes | Release | ASan+UBSan | TSan |
|---|---|---|---|---|---|
| `ichnos_unit_tests` | 19 | ~206 | PASS | PASS | PASS |
| `ichnos_gui_tests` (offscreen) | 2 | 10 | PASS | PASS | PASS |
| `ichnos_mcp_tests` | 1 | 13 | PASS | PASS | PASS |
| **Total** | **22** | **~216** | **verde** | **verde** | **verde** |

Logs: `evidence/logs/test-release.log`, `test-asan-ubsan.log`, `test-tsan.log`.
Os testes de GUI e MCP rodam com `QT_QPA_PLATFORM=offscreen` (propriedade correta no CTest).

**Achados de teste (gaps, nao falhas):**
* 22 casos / ~216 assercoes para ~13 000 linhas de codigo de producao.
* **Nenhum teste de regressao de qualidade de vetorizacao** (IoU/Hausdorff/nos) - uma
  mudanca no *pipeline* pode piorar o resultado sem que nada falhe.
* **O fuzzer nao existe na pratica:** `tests/fuzz/fuzz_svg_parser.cpp` nao e referenciado
  por nenhum `CMakeLists.txt` - nunca e compilado nem executado.
* **Nao ha CI ativa:** `docs/ci.yml` e apenas um modelo; nao ha `.github/workflows`.
* `bench/bench_trace.cpp` e compilado, mas nao esta registrado no CTest.

### 3.3 CLI - fumaca e bugs

```
$ ichnos-cli --version      -> "ichnos-cli 0.1.0"     # CMake project VERSION = 1.0.0  (BUG)
$ ichnos-cli trace cursor_ai.jpg -o out.svg --mode color --preset logo --auto-colors --json
  -> nodes=28, colors=1      # MONOCROMO! pediu cor, recebeu P&B                  (BUG)
$ ichnos-cli trace cursor_ai.jpg -o out.svg --preset logo --mode color --auto-colors --json
  -> nodes=65, colors=2      # correto apenas quando --preset vem antes
```

* **Bug de ordem de flags:** `--preset` **substitui** `cfg.trace_opts` inteiro
  (`cli/src/main.cpp:129-149`), descartando `--mode`, `--colors`, `--threshold`, `--invert`,
  `--denoise`, `--rdp`, `--bezier-error`, `--max-nodes` e `--scale` definidos antes dele.
  Evidencia: `evidence/cli-preset-order/` e `evidence/logs/cli-smoke.txt`.
* **`--version` errado:** `kVersion = "0.1.0"` (`cli/src/main.cpp:19`) vs `project(VERSION 1.0.0)`.
* A CLI passa `nullptr` de cancelamento e `{}` de progresso para `trace_image`
  (`cli/src/main.cpp:271`): sem `--report`, sem metricas alem de SSIM (`:289-300`), e o
  texto de ajuda nao documenta `centerline` nem expoe `ignore_white_bg`.
* Batch (`batch`) funciona, e sequencial e sem relatorio consolidado de qualidade.

### 3.4 GUI offscreen e benchmark embutido

* GUI sobe em `QT_QPA_PLATFORM=offscreen` (usado pelos testes). Sem crashes.
* Benchmark do projeto (`ichnos_bench`): logo 1024 mono **22,2 ms**, logo 1024 cor
  **90,6 ms**, sprite 64 px **0,06 ms** - desempenho bruto do *pipeline* atual esta dentro
  das metas de tempo do documento (< 1 s). O problema **nao e velocidade, e qualidade**.
* Pico de memoria medido (GNU time): 37-50 MB para imagens de 1408x768 - aceitavel, mas o
  caminho de cor copia buffers grandes (ver secao 4.6).

---

## 4. A2 - Auditoria de codigo (por modulo)

Legenda: **BUG** comportamento errado · **PERF** ineficiencia · **ARQ** arquitetura ·
**SEG** seguranca/robustez · **PRA** violacao das boas praticas.

### 4.1 `core/` (2 052 linhas) - solido, com pontos de atencao

* **ARQ (+):** `Document` guarda objetos em `unordered_map<ObjectId, SceneObject>`
  (`core/include/ichnos/core/document.hpp:111`) - referencias estaveis, sem *dangling*. Bom.
* **BUG (potencial, nao reproduzido):** `PathData::from_svg_d` (`core/src/path.cpp:300-477`)
  trata corretamente comandos implicitos, relativos, `S/T` e arcos (validado por sonda
  propria: `evidence/cursor/`). Pontos fracos: sem limite de recursao e conversao de arco
  sem validacao de sanidade das coordenadas.
* **PERF:** `format_number` (`core/src/path.cpp:220-242`) cria um `std::ostringstream` **por
  numero**; `to_svg_d` (`:479-530`) e o writer chamam isso por coordenada - para SVGs com
  dezenas de milhares de nos sao dezenas de milhares de construcoes de *stream*.
* **PRA:** `unescape_xml` (`svg/src/svg_parser.cpp:55-90`) **nao suporta entidades numericas**
  (`&#65;`, `&#x41;`) - SVG com texto em atributos perde caracteres.

### 4.2 `svg/` (1 307 linhas) - defesas boas, uma nao conectada

* **SEG (+):** rejeita `<!DOCTYPE`/`<!ENTITY` (XXE), remove `script`/`foreignObject`,
  atributos `on*`, `href` externo; impoe limites de bytes, nos, profundidade e segmentos
  (`svg/src/svg_parser.cpp:322-327, 491-510`).
* **BUG (arquitetura de seguranca):** `resolve_safe_path` (`svg/src/file_io.cpp:17-56`) -
  a defesa contra *path traversal* - **so e usada em testes** (grep: apenas `test_svg.cpp`).
  CLI, GUI e MCP gravam em qualquer caminho recebido.
* Escrita atomica (`file_io.cpp:58-103`) e autosave/recovery (`:150-178`) existem e estao
  corretos; o writer so emite `fill-rule="evenodd"` quando a cor e EvenOdd
  (`svg_writer.cpp:112-114`).

### 4.3 `geom/` (628 linhas)

* **PERF:** `simplify_rdp` e recursivo sem limite de profundidade (`geom/src/rdp.cpp:25-44`);
  pior caso O(n^2) em entradas degeneradas.
* **PRA:** `relax_pixel_contour` (`trace/src/contour.cpp:224-252`) usa constantes magicas
  (0,22/0,56 de suavizacao; limiares 2,5 e 12,0) documentadas apenas por um comentario de
  intencao - e um filtro de "conserto" de um degrau que nao deveria existir (ver secao 5).
* O ajuste de Bezier (`geom/src/bezier_fit.cpp`) e o algoritmo de Schneider com
  reparametrizacao por Newton - bom; falta **detecao de cantos com intersecao exata de
  retas** e **continuidade G1** nas juncoes (exigido em D1).

### 4.4 `trace/` (2 222 linhas) - **o epicentro dos problemas**

Detalhado na secao 5 (causa raiz). Resumo arquitetural:

* **ARQ:** `trace_color` reconstroi a mascara inteira para cada cor
  (O(cores x pixels), `trace/src/trace.cpp:239-241`) - paralelizavel e cacheavel, hoje nao e.
* **ARQ:** `trace_spritesheet` **forca** `TraceMode::PixelArt` ignorando `options.mode`
  (`:599`) e chama `trace_image` **sem callback de progresso** (`:610`).
* **PERF:** `max_nodes` interrompe o laco no meio (`:130-132`, `:304-306`), descartando
  contornos em silencio - resultado depende da ordem de enumeracao.
* **PRA:** nomes de objetos `trace_monochrome`, `color_#rrggbb`, `layer_N`, `px_N`
  (`:151`, `:261`, `:316`, `:324`, `:415`) - o documento D1 probe explicitamente
  nomes `color_#40...`.

### 4.5 `render/` (439 linhas)

* **BUG (usabilidade):** fundo transparente por padrao (`render.hpp:30`); `ichnos-cli render`
  produz PNG transparente sem aviso - o usuario medio ve "preto" ou nada.
* **PRA:** `compute_ssim` (`render/src/render.cpp:333-401`) e um SSIM de **bloco 8x8 com passo
  4** - nao e o SSIM convencional (Gaussiana 11x11) usado na propria auditoria. O projeto
  passa a ter **dois "SSIM" diferentes** (`--metrics` vs. baseline). Precisa de uma definicao
  unica e documentada.
* **(+):** `fill-rule` e respeitado (verificado com par de caminhos aninhados:
  `evidence/render/evenodd-both-renderers.png` - Ichnos e cairosvg identicos).

### 4.6 `gui/` (3 636 linhas)

* **PERF:** cada trabalho de vetorizacao **copia o ImageBuffer inteiro**
  (`gui/src/trace_panel.cpp:425-426`) - 4,3 MB por arraste de *slider* numa imagem 1408x768;
  deveria ser `shared_ptr`. Sem *debounce* entre arrastes.
* **ARQ:** `cancel_worker()` faz `join()` na thread da GUI (`:402-409`) - correto, mas o
  cancelamento so e verificado em pontos grossos do *pipeline* (por linha/por contorno),
  entao a GUI pode esperar dezenas de ms sem feedback.
* **ARQ (violacao de camadas):** operacoes booleanas sao feitas com `QPainterPath` **dentro
  da GUI** (`gui/src/main_window.cpp:450-500`) e copia identica existe no MCP
  (`mcp/src/mcp_server.cpp:750-780`) - geometria booleana deveria estar no `core`/`geom`
  (duplicacao GUI<->MCP, exatamente o que o documento probe).
* **BUG:** traducoes pt-BR/en **nunca carregam**: `main.cpp:15-18` procura `.qm` que o build
  nao gera (so existem `.ts` em `resources/i18n`).
* **BUG:** autosave so roda quando `current_path_` esta definido
  (`gui/src/main_window.cpp:33-38`) - documento novo nao tem rede de seguranca.
* **GAP:** sem area de transferencia do sistema (copy/paste e `clipboard_obj_` interno,
  `:598-619`); sem lote na GUI; sem projetos recentes; sem predefinicoes de usuario; sem modo
  diferenca; sem paleta editavel; sem tela dedicada de vetorizacao (o fluxo principal vive no
  painel direito de ~340 px).
* **PRA:** `dropEvent` (`:708-719`) compara `".svg"`/`".SVG"` sem normalizar caixa; limite de
  cores do *slider* e 2-32 enquanto a CLI aceita 2-64.

### 4.7 `mcp/` (1 102 linhas)

* **GAP (D3):** `trace_image` devolve apenas `nodes/colors/paths`
  (`mcp/src/mcp_server.cpp:810-813`) - **sem relatorio de qualidade**; o agente nao tem como
  decidir retracar com outros parametros. `render_preview` idem.
* **ARQ:** trace no MCP e bloqueante e sem cancelamento; nao ha paridade com a GUI.
* **SEG:** escrita em caminho arbitrario do agente sem `resolve_safe_path`.

### 4.8 `ai/` (452 linhas)

* **(+):** modulo opcional, modelos com verificacao SHA-256, **zero chamadas de rede**
  (grep por `socket/http/QNetwork/curl/download`: nenhuma ocorrencia). Restricao do
  documento respeitada.

---

## 5. A3 - Auditoria da vetorizacao (prioridade maxima)

### 5.1 Banco de imagens e baseline

O banco esta em `tests/data/` (12 imagens + o cursor real do usuario, agora nomeado
`cursor_ai.jpg`; o substituto sintetico antigo ficou como `cursor_surrogate.jpg`, ambos
documentados em `tests/data/audit_manifest.json`). Resultados completos:
`docs/audit/baseline/baseline.csv` / `.json`, renders em `docs/audit/baseline/*.png`,
comparativos `*-comparison.png`, logs em `docs/audit/baseline/logs/`.

| caso | nos | caminhos | cores | bytes | IoU | SSIM | Hausdorff max/med (px) | tempo nucleo | RSS pico | det. |
|---|---|---|---|---|---|---|---|---|---|---|
| **cursor_ai-mono** | **28** | 1 | 1 | 1 137 | **0,964** | 0,988 | **7,6 / 0,62** | 11,4 ms | 37 MB | sim |
| cursor_ai-color | 65 | 2 | 2 | 2 445 | 0,934 | 0,985 | 10,6 / 1,23 | 109 ms | 50 MB | sim |
| cursor_surrogate-mono | 26 | 1 | 1 | 946 | 0,829 | 0,941 | 30,4 / 3,37 | 11,5 ms | 37 MB | sim |
| cursor_surrogate-color | 126 | 4 | 4 | 3 888 | 0,753 | 0,974 | 241,9 / 9,12 | 99,6 ms | 50 MB | sim |
| logo_color | 185 | 5 | 5 | 4 683 | 0,988 | 0,960 | 130,9 / 14,8 | 27,8 ms | 26 MB | sim |
| logo_ai_gradient_text | 544 | 4 | 4 | 10 786 | 0,983 | 0,971 | 10,0 / 0,70 | 35,6 ms | 27 MB | sim |
| **mascot_cartoon** | 262 | 5 | 5 | 7 661 | **0,414** | 0,916 | 200,8 / 30,2 | 40,4 ms | 28 MB | sim |
| icon_64 | 59 | 5 | 5 | 1 934 | 0,955 | 0,825 | 26,0 / 2,40 | 1,0 ms | 21 MB | sim |
| pixel_sprite_32 / x4 / x8 | 164 | 41 | 4 | ~4,5 K | 1,000 | 1,000 | 0 | 0,05-0,8 ms | 21 MB | sim |
| spritesheet | 656 | 164 | 7 | 17 219 | 1,000 | 1,000 | 0 | 0,27 ms | 21 MB | sim |
| pencil_sketch (centerline) | 4 926 | 1 | 1 | 64 363 | **0,356** | 0,868 | 101,2 / 6,06 | 19,1 ms | 33 MB | sim |
| photo_surrogate | 4 266 | 8 | 8 | 112 386 | 0,984 | 0,800 | 147,0 / 24,5 | 40,7 ms | 27 MB | sim |

Leituras imediatas:
* **Pixel art/sprites: perfeito** (IoU 1,0, 0 px de erro) - o modo dedicado funciona e e rapido.
* **Logos chapados simples: bons** (logo_color 0,988).
* **cursor real: reprova os criterios** do documento (0,964 vs >= 0,995; 7,6 px vs <= 0,5 px).
* **mascot e pencil_sketch: fracasso completo** (0,414 e 0,356) - causas raiz distintas,
  ambas provadas abaixo.
* **Determinismo: confirmado** (byte a byte em repeticao, todos os casos).

### 5.2 Causa raiz - defeitos conhecidos do cursor, um por um

Evidencia visual: `evidence/cursor/cursor-original-vs-ichnos.png`,
`evidence/cursor/cursor-zoom-tip-corners.png`.

1. **Bordas serrilhadas em retas - PARCIALMENTE reproduzido.** As retas longas saem limpas
   (ajuste de Bezier + `relax_pixel_contour`), mas o contorno e extraido da **fronteira de
   pixels de uma mascara binarizada** (`trace/src/contour.cpp:95-222`: caminhada de arestas
   nos vertices da grade), sem interpolacao sub-pixel no nivel 0,5. Consequencia: vies
   sistematico de meio pixel e Hausdorff medio de 0,62 px - o piso de qualidade do metodo.
2. **Manchas soltas - NAO reproduzido no cursor real** (0 componentes minusculas; o
   *despeckle* `min_speckle_area=6` e os filtros de area funcionam). **Mas** a quantizacao
   cria *clusters* fantasma de anti-aliasing que so nao viraram caminhos por serem menores
   que o corte de area: sonda da paleta mostra `#4b4b4b` (730 px), `#1e1e1e` (614 px) e
   `#939293` (1 299 px) no cursor (`evidence/quantize/palette-probe-output.txt`). Com
   orcamentos de cor maiores eles reaparecem como camadas.
3. **"4 cinzas + 1 branco" - REPRODUZIDO na paleta.** O cursor gera 5 entradas: 3 cinzas de
   anti-aliasing + preto + branco; o substituto sintetico gerou 4 caminhos/4 cores. Causa:
   *median-cut* em RGB com bins de 5 bits (`quantize.cpp:96`) e **sem espaco perceptual**;
   pixels de anti-aliasing viram clusters proprios; o *merge* final usa distancia RGB <= 24
   (`kMergeDistSq`, `:328`) que e **invertido perceptualmente**: nao funde `#010101` com
   `#1e1e1e` (identicos visualmente) mas fundiria tons claros distintos.
4. **Traco mais grosso - REPRODUZIDO onde importa.** No corpo do traco a espessura bate com
   o original (+/-1 px, ver `evidence/cursor/thickness-probe.txt`), mas **na ponta e nos
   cantos** o traco engorda e achata: na linha y=160 a largura vai de 75 px (original) para
   94 px (traco). A area total ficou +1,8 % (63 991 vs 62 843 px).
5. **Cantos arredondados viram blobs; pontas ganham espinhos - CONFIRMADO.** O zoom da ponta
   (`evidence/cursor/cursor-zoom-tip-corners.png`) mostra a ponta rombuda; o entalhe em "W"
   perde o vertice. E onde esta o Hausdorff maximo (7,6 px).
6. **Fundo branco criado como objeto - CONFIRMADO.** `cursor_ai-color.svg` comeca com
   `<g id="color_#ffffff"><path id="layer_0" d="M0 0 L1408 0 L1408 768 ...">` - um retangulo
   do tamanho do canvas. Causa: `ignore_white_bg` **padrao `false` no core**
   (`trace/include/ichnos/trace/trace.hpp:45`) e **sem flag na CLI** para liga-lo (a GUI
   tem a caixa, marcada por padrao - inconsistencia GUI x CLI).
7. **Erro de escala/enquadramento - NAO reproduzido como descrito.** O `viewBox` = dimensoes
   da imagem e o conteudo esta em escala 1:1 de pixels - esta correto. O problema real e o
   oposto: a seta ocupa ~1/3 do canvas (1408x768 para um glifo de ~460x480) e **nao ha corte
   automatico para o conteudo**; a GUI abre a 63 % de zoom. Ou seja: desperdicio de tela, nao
   escala errada.
8. **Nenhuma metrica de qualidade - CONFIRMADO.** GUI mostra apenas "Nodes/Colors/Size"
   (`gui/src/trace_panel.cpp:478`), CLI apenas SSIM de bloco, MCP nos/cores/caminhos. Nao
   existe IoU, Hausdorff ou relatorio `--report` em nenhuma camada.

### 5.3 Causa raiz - colapso de cores (o pior defeito)

`mascot_cartoon.png` e uma ilustracao chapada de **6 cores** (paleta verdadeira medida:
branco 234 108 px, laranja 47 839, creme 46 047, contorno 23 209, azul 17 522, laranja
escuro 9 980). A vetorizacao padrao produz **5 cores fundidas**, sendo a maior
`#fce6d0` com 350 855 px - **o fundo branco, o creme e os DOIS laranjas foram fundidos num
unico cluster** cujo centroide e a media deles. Resultado: o rosto do mascote sai da cor do
fundo (IoU 0,414, ver `baseline/mascot_cartoon-comparison.png`).

Sonda direta do quantizador (`evidence/quantize/palette_probe.cpp`, programa **nao
modificado**):

```
$ quant_probe mascot_cartoon.png 8 auto   -> 5 entradas; #fce6d0 = 350 855 px (fusao)
$ quant_probe mascot_cartoon.png 16 auto  -> 7 entradas; ainda funde creme+larjas (#f5b16e, 112 079 px)
$ quant_probe mascot_cartoon.png 64 auto  -> 23 entradas; separa, mas cria clusters-lixo de 27-38 px
```

Causas raiz exatas, em ordem:
1. **`kAutoStopVariance = 180` em unidades de variancia RGB bruta**
   (`trace/src/quantize.cpp:215`) - o laco para de dividir cedo demais para imagens com
   anti-aliasing: caixas de franja de AA tem variancia aparentemente "baixa" nessa metrica
   embora carreguem cores reais.
2. **Divisao por contagem mediana** (`:260-268`) em vez de maior salto de cor - isola o bin
   mais frequente em vez de separar cores vizinhas.
3. **Sem espaco perceptual (Lab) em nenhum ponto** - apesar de o documento D1 exigir.
4. **`kMergeDistSq = 24^2` em RGB** (`:328`) - limiar nao-perceptual (ver item 3 acima).
5. **Suavizacao majoritaria 3x3 dos rotulos** (`:382-431`) - corroe franjas de AA e enviesa
   contornos para fora (engrossamento).

Defeitos associados, mesma origem:
* **Empilhamento de camadas opacas** ordenado por contagem de pixels
  (`trace/src/trace.cpp:204-209`, `stack_gapless` padrao `true`) - camadas se ocultam; nao
  ha estrategia *cutout* (recorte) nem comparacao empilhado x recortado.
* O `pencil_sketch` em modo *centerline* (IoU 0,356, 4 926 nos, 25 componentes soltos) mostra
  que a esqueletizacao atual nao reconstroi traco com largura constante - o documento D1
  exige detectar faixas de largura ~constante e emitir `stroke-width`.

---

## 6. A4 - Auditoria da interface e do fluxo

Telas capturadas (GUI real, `QT_QPA_PLATFORM=offscreen`): `docs/audit/screenshots/`
(`01-welcome-dark`, `02-vectorize-workspace`, `03-editor`, `04-editor-light`,
`05-editor-color-svg`).

### 6.1 Fluxo medido (imagem real 1408x768)

| Etapa | Tempo | Cliques |
|---|---|---|
| soltar/abrir imagem -> painel de vetorizar | 21 ms | 1 (abrir arquivo) |
| painel -> previa pronta (thread de trabalho) | 212 ms | 0 |
| previa -> "Apply to Editor" | < 1 s (refresh do editor) | 1 |
| CLI equivalente (trace + escrita) | 90 ms de parede | 1 comando |

**2 cliques e ~1 s para ter um SVG editavel** - o fluxo e curto; o que falta e *tela*
(ver abaixo) e qualidade.

### 6.2 Problemas de interface (com evidencia nas telas)

* **Sem tela de vetorizacao.** O fluxo principal vive no painel direito (~340 px) enquanto a
  area central continua mostrando a tela de Inicio (`02-vectorize-workspace.png`). O
  documento exige workspace dedicado com *split* antes/depois grande, sobreposicao e
  *diferenca*.
* **Sem analise automatica do tipo de imagem.** Nada classifica logo/traco/pixel/ilustracao/
  foto; o usuario escolhe modo e preset as cegas. Padroes iniciais: "Auto-detect colors"
  **desligado** (`trace_panel.cpp:160`) e 8 cores fixas.
* **Sem relatorio de qualidade** na ficha de metricas (so nos/cores/tamanho).
* **Inicio palido:** sem projetos recentes, sem exemplos, sem miniaturas, sem identidade
  visual propria alem da palavra "Ichnos" (`01-welcome-dark.png`).
* **Editor:** a prancheta e apenas um retangulo branco sobre fundo neutro - sem borda/sombra
  de pagina, sem reguas, sem guias visiveis, sem grade; o painel de camadas mostra nomes
  `color_#00...`/`layer_1`; a selecao de traco apos vetorizacao nao e oferecida; sem
  *snapping* visivel; sem atalhos de zoom (+/-) nem de enquadramento alem de Ctrl+0.
* **Camadas:** sem olho/cadeado/miniatura/renomear/arrastar (painel e uma arvore simples).
* **Estados:** controles nao tem tratamento de foco visivel consistente; tema claro existe
  (`04-editor-light.png`) mas herda o "Qt padrao"; tipografia e icones sem sistema unificado.
* **Acessibilidade:** teclado cobre acoes de menu, mas nao ha nomes acessiveis na maior parte
  dos controles do painel de vetorizacao nem contraste verificado.
* **Idioma:** a GUI abre em ingles no sistema pt-BR - as traducoes nao carregam (secao 4.6).

---

## 7. Tabela de problemas priorizada (impacto x esforco)

Severidade: **S1** quebra resultado/uso · **S2** degrada fortemente · **S3** incomodo/padrao.

| # | Problema | Sev | Evidencia | Causa raiz | Correcao proposta | Esforco |
|---|---|---|---|---|---|---|
| 1 | Quantizacao funde cores chapadas (mascot IoU 0,41) | S1 | 5.3, sonda da paleta | mediana-contagem em RGB + auto-stop 180 + merge RGB<=24 | Histograma+agrupamento em **Lab**, fusao por **dE**, parada por dE/ganho, sem fantasma de AA | M |
| 2 | Contorno em fronteira de pixels (sem sub-pixel) | S1 | 5.2-1, Hausdorff 7,6 px | mascara binarizada + caminhada de arestas | **Marching squares com interpolacao no nivel 0,5** por cor + cobertura continua | M |
| 3 | Ponta/cantos viram blob; espessura +1,8 % | S1 | 5.2-4/5, zoom da ponta | `relax_pixel_contour` + RDP 0,75 + sem cantos exatos | Cantos por angulo/curvatura, retas por minimos quadrados com **intersecao exata**, Bezier (Schneider) com G1 | M |
| 4 | Fundo branco vira objeto de canvas | S1 | 5.2-6, `cursor_ai-color.svg` | `ignore_white_bg` padrao false e sem flag CLI | Deteccao de fundo pela borda (tolerante a ruido), **descartar por padrao**, opcao "manter fundo", flag CLI | P |
| 5 | `--preset` apaga flags anteriores (CLI) | S1 | 3.3, `evidence/cli-preset-order` | `cfg.trace_opts = from_preset(...)` | Aplicar preset **como base** e depois flags; ordem irrelevante; teste de regressao | P |
| 6 | Sem metricas de qualidade em nenhuma camada | S1 | 5.2-8 | `TraceStats` sem IoU/erro/tempo | Relatorio unico (nos, caminhos, cores, bytes, erro max/med, IoU, SSIM canonico, tempo) na GUI, CLI `--report` e MCP | P |
| 7 | Empilhamento de camadas opacas sem recorte | S2 | 5.3, mascot | `stack_gapless` ordena por contagem | Estrategia *cutout* (regioes disjuntas) ou empilhado comparado e escolhido por tipo de imagem | M |
| 8 | Sem modo "preservar tracos" (stroke-width) | S2 | 5.3, sketch IoU 0,36 | sem analise de largura constante | Transformada de distancia/esqueleto -> linha central + `stroke-width` quando variacao < 5 % | G |
| 9 | Spritesheet força PixelArt e perde progresso | S2 | `trace.cpp:599,610` | `frame_opts.mode = PixelArt` fixo | Respeitar `options.mode`; propagar progresso/cancelamento | P |
| 10 | `--version` 0.1.0 vs projeto 1.0.0 | S3 | 3.3 | constante literal | Versao injetada pelo CMake | P |
| 11 | i18n morto (`.qm` nao compilados) | S3 | 4.6 | so `.ts` no repo | `qt_add_translations`/lrelease no build + instalacao | P |
| 12 | Copia de imagem inteira por arraste de slider | S2 | `trace_panel.cpp:425` | `ImageBuffer` por valor no job | `shared_ptr` + *debounce* + cache de estagios (recomputar so o que mudou) | P |
| 13 | Booleanos duplicados GUI x MCP fora do core | S3 | 4.6 | logica em `QPainterPath` nas bordas | Mover para `core/geom` e reusar | M |
| 14 | Fuzzer nao compilado; sem CI | S2 | 3.2 | sem alvo CMake; sem workflows | Registrar fuzz no CTest + CI (build/testes/sanitizadores/estatica) | P |
| 15 | Sem testes de regressao de qualidade | S1 | 3.2 | nenhum gate de IoU/nos | Testes CTest com limiares (cursor <= 60 nos, IoU >= 0,995, determinismo) | P |
| 16 | Fluxo de vetorizacao sem tela dedicada/split/diferenca | S2 | 6.2 | painel lateral | Workspace dedicado (Etapa C -> D4) | G |
| 17 | Sem area de transferencia, lote GUI, recentes, presets | S2 | 4.6 | nao implementados | Implementar em D3 | M |
| 18 | `resolve_safe_path` nao conectado | S3 | 4.2 | usado so em testes | Aplicar em MCP/CLI onde faz sentido | P |
| 19 | SSIM de bloco != SSIM canonico | S3 | 4.5 | implementacao propria | Uma unica definicao (Gaussiana 11x11) usada em todos os lugares | P |
| 20 | Autosave so com caminho salvo | S3 | `main_window.cpp:33` | dependencia de `current_path_` | Autosave em diretorio de rascunhos para documentos novos | P |

Esforco: P = pequeno · M = medio · G = grande.

---

## 8. O que esta bom e deve ser preservado

* Build limpo com `-Werror` e conjunto duro de avisos; presets CMake funcionam.
* Arquitetura em camadas com `std::expected` nas bordas; `core` sem Qt.
* Thread de trabalho + cancelamento cooperativo + progresso no painel de vetorizacao.
* Parser SVG com defesas reais (XXE, scripts, href externo) e limites; escrita atomica;
  autosave/recovery.
* Pixel art/sprites: resultado perfeito (IoU 1,0) e instantaneo.
* Determinismo confirmado em todos os casos do baseline.
* CLI/MCP/GUI chamando as mesmas operacoes do core (exceto booleanos, secao 4.6).
* Zero rede em tempo de execucao (verificado no codigo e por grep).

---

## 9. Limitacoes conhecidas desta auditoria

* Imagem do cursor: agora e a **original do usuario** (1408x768). O baseline antigo rodava
  sobre um substituto sintetico (`cursor_surrogate.jpg`, mantido no banco); as duas medicoes
  estao tabuladas para comparacao.
* Metricas de tempo de CPU por estagio nao existiam no programa (`--report` sera criado em
  D1); os tempos por etapa citados sao de parede do processo.
* A GUI foi auditada em modo *offscreen* (sem compositor de GPU); tempos de tela sao
  conservadores.
* `mascot_cartoon`, `logo_*`, `photo_surrogate` etc. sao sinteticos (gerados por
  `tests/data/generate_audit_corpus.py`) - servem para medir o *pipeline*, mas o caso
  principal e o cursor real.

## 10. Proximos passos

Etapa A concluida. Seguir para **Etapa B** (`docs/audit/BENCHMARK.md`): benchmark
reprodutivel `bench/compare` com Ichnos, Potrace, VTracer, Inkscape e AutoTrace sobre o mesmo
banco, tabela comparativa de nos/tamanho/IoU/SSIM/erro/tempo e capturas lado a lado.

