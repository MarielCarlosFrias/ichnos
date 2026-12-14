# Fase 4 - Infraestrutura de tracos (entregue com porta de seguranca)

Implementado e MEDIDO, porem mantido DESLIGADO por padrao porque a calibracao
atual nao supera o contorno:

* analise de faixa de largura constante via transformada de distancia
  (coeficiente de variacao < 5 % por padrao) + esqueletizacao com
  encadeamento de fragmentos;
* busca de tolerancia proporcional a largura da faixa (orcamento = 15 % da
  largura) com medicao de desvio contra o esqueleto;
* emissao de um caminho unico com stroke-width, linecap/linejoin round e nome
  "Traco";
* opcao TraceOptions.preserve_strokes (padrao false) e flag CLI
  --preserve-strokes.

Resultado atual no cursor: a analise roda (~70 ms) e cai no contorno, que e
MELHOR (IoU 0,9819, Hausdorff 1,41 px) do que o traco calibrado de hoje
(IoU ~0,95, 1544 nos). A infraestrutura fica disponivel para a calibracao
fina na proxima fase (esqueletizacao de banda larga + orcamento conjunto).

## Estado final dos modos

| modo | estado |
|---|---|
| monocromatico | reescrito (Lab 2 clusters + cobertura + marching squares + busca de tolerancia) |
| cor | reescrito (paleta Lab, franjas espaciais, fundo por cantos, cutout) |
| pixel art / spritesheet | intacto (IoU 1,0000) |
| centerline (traco fino) | intacto (0,356 - divida conhecida) |
| preservar tracos | implementado, desligado por padrao |

## Numeros finais (baseline completo)

| caso | IoU v1.0.0 | IoU agora | Hausdorff max v1.0.0 | agora | nos v1.0.0 | agora |
|---|---|---|---|---|---|---|
| cursor_ai mono | 0,9641 | 0,9798 | 7,6 | 1,41 | 28 | 55 |
| cursor_ai cor | 0,9338 | 0,9827 | 10,6 | 1,41 | 65 | 59 |
| mascot | 0,4141 | 0,9859 | 200,8 | 107,9 | 262 | 358 |
| logo_color | 0,9883 | 0,9949 | 130,9 | 64,8 | 185 | 96 |
| photo | 0,9844 | 0,9861 | 147,0 | 144,1 | 4266 | 656 |
| pixel art | 1,0000 | 1,0000 | 0 | 0 | - | - |
