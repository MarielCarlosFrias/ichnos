# 0005 - Poligono otimo e ajuste de curva com orcamento de erro

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Potrace resolve o cursor com 8 comandos e IoU 0,9927; o Ichnos usa 30 comandos e 0,9639
(docs/audit/BENCHMARK.md). Falta a busca do menor numero de vertices dentro de uma tolerancia
(alphamax como limiar de canto) e a otimizacao de curvas (opttolerance).

## Decisao

Adotar o pipeline do Potrace como referencia de design: deteccao de cantos (angulo/curvatura),
retas por minimos quadrados total com intersecao exata, Bezier de Schneider com continuidade
G1 nas juncoes suaves, e uma busca automatica de tolerancia que minimiza o numero de nos
dentro de um orcamento de erro medido contra o original.

## Consequencias

Saida mais enxuta e mais fiel ao mesmo tempo (metas do PLAN: cursor <= 20 comandos,
IoU >= 0,995). Implementacao propria, inspirada no algoritmo (licenca GPL compativel,
sem copiar codigo).
