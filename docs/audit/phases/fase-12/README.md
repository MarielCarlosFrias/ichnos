# Fase 12 - Costura ciclica, merge medido, guarda anti-cruzamento, primitivas ligadas

Spec: `docs/superpowers/specs/2026-12-15-vectorization-accuracy-design.md`
Plano: `docs/superpowers/plans/2026-12-15-vectorization-accuracy.md` (Tasks 0-8)

## O que ficou (medido)

1. **Cantos ciclicos em contornos fechados** (`geom/src/bezier_fit.cpp`): o
   vertice 0 agora e avaliado como canto. Teste: canto genuino exatamente na
   costura preservado como endpoint de segmento desenhado.
2. **Merge geometrico de runs curtos (leave-one-out)**: run de <3 pontos so
   funde ao vizinho se o canto absorvido estiver a <= tolerancia da cubica
   suave ajustada SEM ele. O criterio literal do spec (erro da cubica
   candidata incluindo o canto) foi vazio em ranges de 3 pontos — as tangentes
   derivam dos proprios segmentos do canto e o interpolam trivialmente;
   fundia o spike do teste de guarda e quebrava o teste quadrado+disco.
3. **Guarda bufferizada anti-autointerseccao**: cada run e ajustado em buffer
   e amostrado contra o segmento anterior e a corda de fechamento antes de
   anexar; escada alpha-minimo -> dividir o run -> original.
4. **Primitivas ligadas** (`detect_primitive` + emissao canonica 4 retas /
   4 cubicos dentro do path composto), com refinamento de raios por momentos
   no detector e portao de desvio a 0,75x do budget. Disco limpo e retangulo
   limpo viram primitivas exatas; fronteira compartilhada continua bitwise.
5. **Flags CLI**: `--corner-angle`, `--merge-delta-e`, `--min-color-fraction`,
   `--pixel-scale` (alias de `--scale`), `--stroke-width`,
   `--detect-primitives`/`--no-detect-primitives`.

## O que foi tentado e revertido (evidencia no baseline)

- **Rotacao da costura** (comecar o contorno no meio do run suave mais longo):
  melhorou `cursor_ai-mono` (0,9798 -> 0,9815) mas destruiu
  `cursor_surrogate-mono` (0,9886 -> 0,6203 na Task 2; 0,9846 apos o merge).
  Formas com canto genuino perto da costura ajustam pior com a costura movida.
  Ficou so a deteccao ciclica.
- **Tangentes secante alargadas (±3 endpoints, ±2 no split)**: em contornos ja
  simplificados por RDP os vizinhos sao esparsos; a secante corta os cantos.
  Resultado: cursor com nos dobrados (55 -> 125) e Hausdorff@50 de 1,4 para
  177 px; surrogate 0,62-0,97 dependendo da combinacao. Revertido inteiro;
  tangentes de 1 passo originais restauradas.
- **Snap de eixos antes do fit**: regressao isolada em `icon_64`
  (IoU legado -0,0067). Removido do caminho; funcao mantida para uso futuro.

## Resultado (baseline final vs referencia da Task 0)

Hard gate do spec: **nenhum caso regredindo > 0,002 de IoU (legado ou _50)** —
cumprido (0 falhas); pixel-art byte-identico; deterministico em todos.

| caso | dIoU | dIoU50 | Hausdorff@50 ref -> novo | nos |
|---|---|---|---|---|
| cursor_ai-mono | +0,0002 | +0,0002 | 1,4 -> 1,4 | 55 -> 58 |
| cursor_ai-color | +0,0000 | +0,0002 | 1,4 -> 1,4 | 59 -> 62 |
| cursor_surrogate-mono | +0,0002 | +0,0002 | 1,4 -> 1,4 | 33 -> 57 |
| cursor_surrogate-color | +0,0003 | +0,0051 | 16,0 -> 16,0 | 1695 -> 1403 |
| logo_color | +0,0000 | +0,0000 | 119,6 -> 119,6 | 96 -> 96 |
| mascot_cartoon | +0,0008 | -0,0004 | 64,1 -> 64,1 | 358 -> 347 |
| icon_64 | -0,0006 | +0,0000 | 12,8 -> 12,8 | 131 -> 131 |
| pixel art (4 casos) | 0 | 0 | 0 -> 0 | identico |
| photo_surrogate | +0,0000 | -0,0001 | 145,0 -> 145,0 | 664 -> 625 |

Testes: suite completa 5/5 (release) e unitaria sob ASan/UBSan sem achados.
Novos testes: canto na costura, merge/guarda de run curto, circulo sem
autointerseccao em 5 budgets, circulo ruidoso, disco mono sem buraco,
primitivas disco/retangulo, fronteira compartilhada com primitiva, quadrado
minusculo.

## Correcao pos-revisao (revisao final da branch)

A revisao independente achou um bug de sinal na tangente do fallback da guarda
(`t_mid` direto onde todos os call sites usam a convencao invertida) e cobertura
da guarda mais estreita que o comentario afirmava. Correcoes:

- sinal de `t_mid` alinhado a convencao de `fit_cubic_range`; rung 3 agora emite
  as metades recursivamente pela guarda (profundidade <= 4), nao num buffer unico;
- guarda verifica o candidato contra TODOS os runs ja emitidos (historico com
  pre-filtro por bounding box), contra si mesmo e contra a corda de fechamento;
  comentario declara a cobertura real;
- forma do teste do spike corrigida: a versao original era um poligono
  autointersectante (o "cruzamento" era da propria forma, nao do fit).

Baseline apos a correcao: hard gate continua verde (mascot IoU +0,0014 com mais
nos por splits da guarda; icon_64 -0,0013 dentro do gate). Numeros finais no
`baseline.csv` commitado junto.

## Achado residual (proxima fase, fora do fitting)

Hausdorff@50 catastrophico e **inalterado** por todo este trabalho
(`logo_color` 119,6 px, `logo_ai_gradient_text` 85,0 px, `mascot_cartoon`
64,1 px, `photo_surrogate` 145,0 px): nao e defeito de curva — e perda/
fusão de camada ou componente na quantização Lab (bordas pretas finas somem
ou fundem no traço). Candidato a fase 13: auditar `trace/src/lab.cpp`
(phantom-color filtering / merge_delta_e) e o descarte de minimas areas nos
casos com H50 alto, usando a metrica _50 como gate.
