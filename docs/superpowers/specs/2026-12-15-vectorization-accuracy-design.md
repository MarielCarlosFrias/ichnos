# Design — Precisão da vetorização: costura de contornos fechados, tangentes e primitivas

- Data: 2026-12-15
- Status: aprovado quanto à abordagem e às decisões registradas (§5.1.2, §5.1.4, §5.1.5, §5.2, §5.3.2, §8) — aguardando aprovação final do documento
- Abordagem escolhida: **A + wiring** (decisão do usuário em 2026-12-15)
- Pré-requisito de branch: ver §8 (WIP não-commitado)

## 1. Intenção e porquê

O Ichnos vetoriza com boa extração de contorno subpixel (campos de cobertura
contínuos em Lab + marching squares, `trace/src/coverage.cpp`), mas o SVG
resultante desvia mais do que deveria do original: no caso regressivo principal
(`cursor_ai.jpg`, mono) o baseline atual é IoU 0,9798 / Hausdorff máx 1,41 px /
55 nós (`docs/audit/baseline/baseline.csv`), contra IoU 0,9927 do Potrace no
benchmark (`docs/audit/benchmark/results.csv`) e a meta do PLAN (IoU ≥ 0,995,
≤ 20 comandos). Pior: com a métrica de contorno a 50% — a definição correta de
"desvio em relação ao contorno do original" — aparecem defeitos reais que a
métrica legada (`distance > 32`) escondia: um buraco de ~13 px dentro de um
círculo sólido 64×64 (fases 10–11) e Hausdorff@50 de 119,6 px em `logo_color`,
85 px em `logo_ai_gradient_text`, 64,1 px em `mascot_cartoon`.

Este trabalho corrige a causa no ajuste de curvas (`geom/src/bezier_fit.cpp`),
não na extração de contorno, e liga código já existente mas nunca chamado
(`geom/src/primitive_fit.cpp`). Não reescreve o pipeline estilo Potrace
(abordagem B, descartada: maior superfície de regressão, e as fases 10–11
mostram que esse código pune otimismo).

## 2. Diagnóstico (evidência)

| # | Defeito | Evidência |
|---|---|---|
| D1 | Costura de contorno fechado sem tratamento: detecção de canto não-cíclica (`bezier_fit.cpp:277` nunca avalia o vértice 0), runs degenerados de 2 pontos nascem na costura, e o primeiro cúbico pode cruzar a corda de fechamento → buraco com fill-rule evenodd | `docs/audit/phases/fase-10/README.md:19-21`, `fase-11/README.md:58-64` |
| D2 | Tangentes de extremo ruidosas: diferença de 1 ponto (`bezier_fit.cpp:290-291`) injeta o ruído subpixel do JPEG direto nos pontos de controle | leitura de `geom/src/bezier_fit.cpp` |
| D3 | `detect_primitive()` e `snap_near_axis_corners()` implementadas e testadas, nunca chamadas pelo trace; `TraceOptions::detect_primitives{true}` (`trace.hpp:66`) é decorativa | grep em `trace/`: só a declaração da opção |
| D4 | CLI sem flags para opções existentes em `TraceOptions` (`corner_angle_deg`, `merge_delta_e`, `min_color_fraction`, `pixel_scale`, `stroke_width`, toggle de primitivas) | `cli/src/main.cpp` (flags atuais) e `trace.hpp:32-73` |
| D5 | Métrica legada mascara D1; a métrica `_50` (já no WIP) é a régua correta | `tests/data/audit_baseline.py:235-264`, baseline.csv colunas `*_50` |

Tentativas anteriores registradas e **não repetir**: fundir runs degenerados
por contagem de vértices (fase 11 rodada 1: `cursor_surrogate` IoU 0,9886 →
0,4747, porque remove canto genuíno na costura) e dobrar a costura no run
anterior por heurística de ângulo (rodada 2: círculo 64×64 piorou, Hausdorff
1,0 → 3,0 px). Conclusão da fase 11: mesmo sintoma local, tratamentos opostos —
**a decisão tem que ser geométrica (desvio medido), não contagem**.

## 3. Objetivos / não-objetivos

**Objetivos**
1. Eliminar o buraco da costura (D1) em contornos fechados mono e cor,
   provado por teste regenerador do caso 64×64 (hole=0, sem autointerseção
   do caminho fechado).
2. Reduzir o ruído de tangente (D2) sem mudar a interface pública de
   `fit_bezier`.
3. Ligar primitivas (D3) preservando a identidade bitwise de fronteiras
   compartilhadas entre camadas (restrição do WIP `align_complementary_loops`).
4. Expor as opções existentes na CLI (D4).
5. Zero regressão medida: baseline completo sem nenhum caso pior (IoU cai no
   máximo 0,002 em qualquer caso; pixel art byte-idêntico).

**Não-objetivos**
- Reescrita estilo Potrace (alphamax/opttolerance/G1 otimizado) — abordagem B.
- Mexer em quantização Lab, coverage, marching squares ou pixel-art.
- Trocar a métrica legada do baseline pela `_50` (as duas coexistem; a `_50`
  vira gate de defeito, a legada continua a régua de regressão).
- Corrigir `pencil_sketch` (IoU 0,356, modo sketch/centerline) e `icon_64`
  (IoU 0,858) — são problemas de quantização/modo, fora do fitting; este
  design só garante que não piorem.

## 4. Restrições

- **Determinismo:** mesma entrada → mesma saída (o baseline verifica
  `deterministic=True`); primitivas são função determinística do anel.
- **Fronteiras compartilhadas bitwise:** anéis complementares alinhados por
  `align_complementary_loops` (WIP em `trace/src/trace.cpp`) recebem o mesmo
  tratamento dos dois lados, senão o furo em crescente da fase 10 volta.
- **Arquitetura:** mudanças em `geom/` e na integração em `trace/` + flags em
  `cli/`; sem novas dependências; C++20 conforme o restante do repo.
- **Orçamento de erro (ADR 0005):** toda aproximação nova (primitiva, merge)
  passa pelo mesmo portão `path_deviation(...) <= budget` já usado na busca
  de tolerância; fora do orçamento, cai para o caminho atual.
- **WIP preservado:** ver §8.

## 5. Desenho

### 5.1 `fit_bezier` — costura cíclica (D1)

Em `geom/src/bezier_fit.cpp`, apenas para `closed == true`:

1. **Cantos cíclicos:** avaliar o ângulo de virada com índices módulo `n`;
   o vértice 0 é elegível a canto como qualquer outro.
2. **Rotação do início:** antes de dividir em runs, rotacionar o polígono
   simplificado para começar no início do run suave mais longo (ponto
   imediatamente após um canto; se não houver cantos — círculo puro — o ponto
   de menor curvatura local suavizada numa janela de ±2 pontos). A costura
   cai no meio de um trecho suave, nunca sobre canto nem run degenerado.
   Empates (inclusive círculo perfeito, onde a rotação é no-op) resolvem para
   o menor índice: nesse caso quem garante a costura é o tratamento cíclico
   dos itens 1 e 3 — a rotação é redundância, não o mecanismo principal.
3. **Runs que cruzam a costura:** a lista de splits é tratada ciclicamente
   (o run final pode embrulhar para o primeiro split), eliminando por
   construção o "run de 2 pontos na costura" como artefato de indexação.
4. **Merge geométrico de run curto:** se um run tem < 3 pontos, montar o
   cúbico candidato **único** (um passe de `generate_bezier`, sem iteração de
   Newton nem split) para o run **anterior + run curto** e para **run curto +
   próximo run**, medir o erro máximo desse cúbico sobre todos os pontos
   interiores dos dois runs fundidos — **incluindo o ponto de canto absorvido**
   — via `compute_max_error`, e fundir no vizinho de menor erro **somente se**
   esse erro ≤ `max_error`; caso contrário o canto é mantido. É a correção
   especificada nas fases 10–11, agora implementada — geometria decide.
5. **Guarda de autointerseção:** `fit_cubic_range` passa a emitir para um
   buffer temporário por run; antes de anexar ao caminho, o cúbico amostrado
   (16 amostras) é testado contra a corda de fechamento do contorno e contra
   o último segmento do run anterior. Em cruzamento: (a) re-ajustar com α
   mínimo (`seg_len/3`, fallback já existente em `generate_bezier`); (b)`
   dividir o run ao meio no ponto de maior erro e re-ajustar as metades;
   (c) se o run não puder ser dividido (≤ 3 pontos), emitir o original.
   Fecha o mecanismo exato do furo da fase 10 (cúbico × corda) mesmo se
   1–4 não bastarem num caso futuro.

Impacto esperado: contornos fechados suaves (círculos, blob do cursor) sem
buraco em qualquer orçamento; cantos genuínos na costura (caso surrogate)
preservados pelo item 4.

### 5.2 Tangentes por secante alargada (D2)

Decisão registrada: **secante**, não regressão LSQ/PCA — é determinística,
barata e o erro que ela possa introduzir é medido a jusante pelo portão de
desvio existente.

- Tangente de extremo de run: direção de `pts[first]` ao ponto 3 vizinhos
  adiante **dentro do run** (menos se o run for curto; aí usa o que houver),
  em vez da diferença de 1 passo. Para runs das pontas de um contorno
  fechado, a janela pode embrulhar pela costura (vizinhos cíclicos), desde
  que não atravesse um canto detectado.
- Tangentes de split já usam diferença central (`bezier_fit.cpp:238`) —
  manter a ideia, passando a ±2 vizinhos quando existirem no trecho
  contíguo sem canto.
- Nenhuma mudança de assinatura; `BezierFitOptions` intacta.

### 5.3 Primitivas ligadas (D3) — decisão de emissão

Ponto de integração: `fit_loop_with_search` (`trace/src/trace.cpp:455`),
que hoje recebe cada anel (já alinhado entre camadas), roda a busca de
tolerância RDP+Bézier e mede desvio contra o anel original. Ordem nova, sob
`options.detect_primitives`:

1. `snap_near_axis_corners(simplified, 3°)` sobre o candidato simplificado
   **antes** do `fit_bezier` (o portão de desvio continua medindo contra o
   anel original, então snap ruim é rejeitado pela busca, não vira verdade).
2. `detect_primitive(ring_original, budget)` por anel. Se detectar:
   - `RectGeometry` → `PathData` de 4 retas fechado;
   - `EllipseGeometry` → `PathData` de 4 cúbicos (constante κ de elipse),
     começando sempre em `(cx+rx, cy)`.
   - **Direção canônica fixa, independente da orientação do anel:** elipse
     sempre no mesmo sentido a partir de `(cx+rx, cy)`; retângulo sempre
     TL→TR→BR→BL começando em TL. Assim os dois lados de uma fronteira
     compartilhada emitem segmentos bitwise idênticos **mesmo se**
     `align_complementary_loops` não os tiver agrupado (anel externo CW vs
     furo CCW); o fill-rule evenodd não depende de winding.
   Emissão como **caminho dentro do path composto da camada** (não como
   `SceneObject` separado): `fit_loops` continua devolvendo um único path
   por cor, os furos evenodd continuam sendo subpaths, e — crucial — como a
   detecção é função determinística do anel, os dois lados de uma fronteira
   compartilhada emitem os mesmos 4 cúbicos bitwise. Objetos `<ellipse>`/
   `<rect>` nativos do SVG ficam para uma fase futura (mudaria a estrutura
   de camadas e o `node_count`).
3. Portão: `path_deviation(primitiva, ring, budget) <= budget`, senão cai
   para a busca Bézier atual. A primitiva vencedora dispensa a busca
   (é exata por construção dentro do orçamento) e conta nós normalmente.

Nota: a detecção hoje usa bbox+razão de área com tolerâncias fixas
(8% de área, `primitive_fit.cpp:71-105`); o portão de desvio medido é a rede
de segurança real — se a heurística aceitar demais, o portão rejeita.

### 5.4 CLI (D4)

Flags novas espelhando `TraceOptions`, no estilo `std::optional` já usado:
`--corner-angle F`, `--merge-delta-e F`, `--min-color-fraction F`,
`--pixel-scale N`, `--stroke-width F`, `--detect-primitives` /
`--no-detect-primitives`. Defaults = valores atuais de `TraceOptions`
(sem flag, comportamento inalterado, exceto primitivas que passam a funcionar
porque o default é `true`).

### 5.5 Testes

Novos (TDD, um por comportamento):
- `test_geom_trace.cpp`: círculo fechado sintético (polígono de 64 pontos,
  raio 12) ajustado em vários `max_error` → caminho sem autointerseção
  (amostragem + teste de cruzamento) e desvio ≤ `max_error`.
- `test_render_cli.cpp` (ou geom): canto genuíno **na costura** (polígono com
  quina na posição 0) → canto preservado após o ajuste (guarda contra a
  regressão da fase 11: surrogate IoU 0,4747).
- Trace do caso 64×64 da fase 10 (quadrado vermelho + disco azul) em mono
  (disco sólido) e cor → renderizado sem buraco: pixel central e vizinhança
  da corda cobertos; `evaluate_quality` com `max_error_px ≤ 1,5`.
- Primitiva: imagem com círculo nítido grande → saída contém exatamente
  4 cúbicos para aquele anel; retângulo nítido → 4 retas.
- Existentes devem continuar verdes, em especial o teste de fronteira
  compartilhada bitwise (fase 10) — é ele que prova a restrição do §4.

### 5.6 Gates de aceitação (baseline)

`python3 tests/data/audit_baseline.py` (já roda as duas métricas), comparado
contra o `baseline.csv` atual:
- **Hard gate:** nenhum caso com IoU (legado ou `_50`) regredindo > 0,002;
  pixel art (`pixel_sprite_*`, `spritesheet`) com SVG byte-idêntico;
  `ctest` 5/5 verde; `deterministic=True` em todos.
- **Meta (reportar, não bloquear):** `cursor_ai-mono` IoU ≥ 0,985 e
  `hausdorff_max_px_50 ≤ 2,0`; `logo_color`/`mascot` Hausdorff@50 caindo de
  ~120/~64 px para ≤ 5 px (se o resíduo for camada/componente perdido na
  quantização, registrar como achado para a fase seguinte, não mascarar).
- Sanitizers: suíte unitária sob ASan/UBSan em build separada, sem achados.

## 6. Abordagens consideradas

| | Descrição | Trade-off | Decisão |
|---|---|---|---|
| A | Costura cíclica + merge geométrico + tangentes LSQ em `geom/`, primitivas depois | Ataca D1/D2 com mudança contida; risco concentrado e testável | **Escolhida** (núcleo) |
| B | Fitting estilo Potrace completo (alphamax, retas LSQ c/ interseção, G1/opttolerance) | Melhor contagem de nós (meta ≤20 comandos); maior superfície de regressão | Adiada; baseline atual é a régua |
| C | Só fiar primitivas mortas + flags CLI | Barato; não toca o buraco nem a tangente | **Escolhida como etapa 2** de A |

## 7. Riscos e alternativas locais

- **Rotação da costura muda a parametrização** de todos os contornos fechados
  → `svg_bytes`/nós mudam no baseline mesmo sem ganho; aceitável se IoU não
  regredir, mas o diff precisa ser lido caso a caso no gate.
- **Merge geométrico mal calibrado** repete a fase 11 → o teste do canto na
  costura (§5.5) é o guarda; se falhar, manter o split (comportamento atual)
  é o fallback seguro.
- **Primitiva aceita demais** (heurística 8% área) → portão de desvio §5.3.3;
  se virar fonte de regressão no baseline, apertar `detect_primitive` é a
  alavanca local.
- **Guarda de autointerseção cara** em contornos gigantes (photo 664 nós) →
  early-exit no primeiro cruzamento; custo aceitável frente à busca de
  tolerância já existente (6 candidatos × `path_deviation`).

## 8. Pré-condição: o WIP não-commitado

A árvore atual tem mudanças não-commitadas que **são** o estado conhecido
melhor (`trace/src/trace.cpp` com `align_complementary_loops` e a medição de
desvio na costura, `tests/unit/test_render_cli.cpp` com o teste da fase 10,
`tests/data/audit_baseline.py` com as métricas `_50`, `geom.hpp` — só uma
linha em branco — e os artefatos de baseline). Este design **depende** desse
WIP (o alinhamento bitwise é restrição do §4). Antes do worktree:

1. **Decisão do usuário (2026-12-15):** commitar os arquivos de **código**
   como estão (`trace/src/trace.cpp`, `tests/unit/test_render_cli.cpp`,
   `tests/data/audit_baseline.py`, `geom/include/ichnos/geom/geom.hpp`) em
   commits pequenos próprios; **regenerar o baseline a partir desse commit**
   (`tests/data/audit_baseline.py`) e commitar os artefatos regenerados
   (`docs/audit/baseline/*`). Esse `baseline.csv` regenerado é a referência
   única do hard gate do §5.6 — os números atualmente na árvore suja não são
   referência (foram produzidos por um estado de código possivelmente
   diferente do que será commitado).
2. `.scratch/` e `.session-export/` ficam fora (não rastreados, não mexer).

## 9. Ordem de implementação (resumo para o plano)

1. Commit do WIP de código + baseline regenerado a partir dele (§8) → worktree isolado a partir daí.
2. TDD: teste do círculo 64×64 reproduzindo o buraco (vermelho).
3. §5.1 costura cíclica + rotação + merge geométrico + guarda → verde.
4. §5.2 tangentes. Gates parciais do baseline a cada passo.
5. §5.3 primitivas + snap. 6. §5.4 CLI. 7. Baseline completo + sanitizers +
   comparação visual (`bench/compare/`) nos casos que mudarem.
