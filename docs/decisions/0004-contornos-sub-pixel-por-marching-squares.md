# 0004 - Contornos sub-pixel por marching squares

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

O contorno e extraido da fronteira de pixels de uma mascara binarizada
(trace/src/contour.cpp:95-222): sem interpolacao sub-pixel, com vies de meio pixel e
serrilhado; o relax_pixel_contour e um corretivo heuristico com constantes magicas.
Resultado: Hausdorff maximo 7,6 px no cursor (meta: <= 0,5 px).

## Decisao

Extrair contornos no nivel 0,5 de campos de cobertura continua por cor (mascara alpha
por paleta, com anti-aliasing preservado), usando marching squares com interpolacao linear
entre os dois pixels da aresta. Nunca seguir a fronteira de pixels binarizados.

## Consequencias

Hausdorff maximo e medio caem para a casa de 1 px (piso da rasterizacao de referencia).
Topologia precisa de invariantes testadas (paridade de subcaminhos, area sinalizada).
O relax_pixel_contour e removido (codigo morto eliminado).
