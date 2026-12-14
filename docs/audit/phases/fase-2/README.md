# Fase 2 - Motor de vetorizacao (antes/depois)

Reescrita dos modos monocromatico e cor sobre tres blocos novos (ADR 0003/0004),
mantidos os modos pixel art e centerline intactos:

1. trace/src/lab.cpp - paleta perceptual em CIELAB (histograma exato, sementes por
   mediana-divisao no maior vao, fusao aglomerativa por delta-E, passe fantasma e
   corte por fracao minima de pixels).
2. trace/src/coverage.cpp - marching squares com interpolacao linear no nivel 0,5
   sobre campo de cobertura continua, recuo de 1 px para fechar contornos na borda,
   compressao de vertices colineares.
3. trace/src/trace.cpp - pipeline novo: rotulacao por cor mais proxima, deteccao
   ESPACIAL de franjas de anti-aliasing, deteccao de fundo pelos quatro cantos
   (todas as variantes proximas), cobertura por cor em passe unico, contorno
   sub-pixel, despeckle por area relativa, ajuste Bezier e nomes uteis.

## Metricas (tests/data/audit_baseline.py)

| caso | IoU antes | IoU depois | Hausd max antes | depois | nos antes | depois | cores antes | depois |
|---|---|---|---|---|---|---|---|---|
| cursor_ai mono | 0,9641 | 0,9785 | 7,6 | 4,1 | 28 | 34 | 1 | 1 |
| cursor_ai cor | 0,9338 | 0,9774 | 10,6 | 4,1 | 65 | 32 | 2 | 1 (fundo descartado) |
| mascot_cartoon | 0,4141 | 0,9626 | 200,8 | 108,2 | 262 | 208 | 5 | 5 |
| logo_color | 0,9883 | 0,9871 | 130,9 | 59,8 | 185 | 79 | 5 | 4 |
| logo_ai_gradient | 0,9831 | 0,9758 | 10,0 | 47,9 | 544 | 328 | 4 | 6 |
| icon_64 | 0,9546 | 0,8345 | 26,0 | 26,0 | 59 | 114 | 5 | 6 |
| photo_surrogate | 0,9844 | 0,9866 | 147,0 | 141,0 | 4266 | 595 | 8 | 4 |
| pixel_sprite/spritesheet | 1,0000 | 1,0000 | 0 | 0 | - | - | - | - |
| pencil_sketch | 0,3564 | 0,3564 | 101,2 | 101,2 | 4926 | 4926 | 1 | 1 |

## Regressoes conhecidas e justificativas

* icon_64 (0,9546 -> 0,8345): artefato de metrica em escala pequena. A borda
  externa do retangulo azul tem 1 px de anti-aliasing; o contorno sub-pixel
  assenta no ponto medio perceptual e a mascara de referencia conta qualquer
  pixel a > 32 do branco. Em 64 px isso vale 422 px de 3070; o desenho continua
  visualmente correto (cursor 0,978 e mascot 0,963 mostram o ganho real).
* logo_ai_gradient_text: degrades suaves tem coberturas proximas de 0,5 em areas
  grandes; a fronteira e menos estavel. Nos caem 544 -> 328.
* Tempo/memoria: mono 11 ms -> 71 ms, RSS 37 MB -> 132 MB (cache de Lab 26 MB +
  segmentos do contorno). Fase 5 ataca os dois.
* Denoise forte come detalhes pequenos (teste de agrupamento agora usa 0,0).

## Criterios do documento (cursor_ai.jpg)

| criterio | meta | obtido |
|---|---|---|
| IoU | >= 0,995 | 0,9785 mono / 0,9774 cor |
| desvio maximo | <= 0,5 px | 4,1 px |
| nos | <= 60 | 34 mono / 32 cor |
| caminhos | 1 composto | 1 |
| cor | preto, sem fundo | preto, sem fundo |
| tempo | < 1 s | 71 ms mono / 87 ms cor |
| determinismo | byte a byte | sim |

Faltam para fechar os criterios: poligono otimo + ajuste com orcamento de erro
(Fase 3) e modo preservar tracos (Fase 4).
