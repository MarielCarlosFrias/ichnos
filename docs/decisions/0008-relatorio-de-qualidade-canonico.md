# 0008 - Relatorio de qualidade canonico

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Nao existe metrica de qualidade em nenhuma camada (GUI: nos/cores/tamanho; CLI: SSIM de bloco;
MCP: nos/cores/caminhos). O SSIM da CLI (bloco 8x8) nao e o SSIM convencional.

## Decisao

Um unico QualityReport (trace::QualityReport, sem Qt): nos, caminhos, cores, bytes, erro
maximo/medio (Hausdorff), IoU, SSIM canonico (Gaussiana 11x11 sigma 1,5), tempo por estagio e
total. render::compute_ssim delega para a implementacao canonica. CLI --report, GUI ficha de
metricas, MCP trace_image/render_preview devolvem o relatorio.

## Consequencias

Agentes e usuarios veem a qualidade de verdade; benchmark e CI usam a mesma implementacao.
Custo de calculo pequeno (uma renderizacao de referencia) e cacheavel.
