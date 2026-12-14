# 0003 - Quantizacao de cores em Lab

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

A quantizacao atual (median-cut em RGB, bins de 5 bits, auto-stop por variancia 180 e merge por
distancia RGB <= 24) funde cores chapadas distintas: no mascot_cartoon o rosto laranja desaparece
(IoU 0,4139) e o cursor gera 3 cinzas fantasma de anti-aliasing (sonda em
docs/audit/evidence/quantize/palette-probe-output.txt).

## Decisao

Substituir o quantizador por: conversao para Lab, histograma com agrupamento, fusao por
distancia perceptual dE (limiar configuravel, padrao sensato), parada por ganho de dE e nao por
variancia RGB. Pixels de anti-aliasing nao geram cores proprias: sao absorvidos pelas cores
vizinhas dentro do limiar de dE. A contagem real de cores e detectada (auto-colors confiavel).

## Consequencias

Qualidade de cor sobe para o nivel do VTracer (referencia 0,9937 no mascot).
Custo computacional maior por pixel (conversao sRGB->Lab); mitigado por histograma e cache de
estagio (ADR 0007). Novos parametros expostos na GUI/CLI (limiar dE) com padrao documentado.
