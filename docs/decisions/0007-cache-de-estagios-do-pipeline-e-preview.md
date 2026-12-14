# 0007 - Cache de estagios do pipeline e preview

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Mudar um slider reexecuta o pipeline inteiro; a GUI copia o ImageBuffer inteiro por job
(trace_panel.cpp:425) e nao tem debounce; nao ha cache de estagios.

## Decisao

Pipeline em estagios com cache: cada estagio e memoizado por hash dos parametros que o
afetam; mudar um slider invalida apenas os estagios seguintes. Preview em resolucao reduzida
durante o arraste, render final ao soltar, com debounce. Jobs usam shared_ptr do imagem.

## Consequencias

Preview < 300 ms mesmo em imagens grandes; zero copias integrais por arraste.
Chave de cache precisa de teste dedicado (invalidacao correta).
