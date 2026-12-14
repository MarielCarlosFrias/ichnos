# 0009 - Flags da CLI independentes de ordem

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Bug reproduzido: --preset substitui cfg.trace_opts inteiro (cli/src/main.cpp:129-149),
descartando flags anteriores (evidencia em docs/audit/evidence/cli-preset-order).

## Decisao

Preset e base; flags explicitas sobrescrevem campos individuais; a ordem deixa de importar.
Teste de regressao cobre as duas ordens.

## Consequencias

CLI previsivel e testavel; correcao de 20 linhas, risco minimo.
