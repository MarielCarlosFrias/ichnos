# 0012 - Politica de determinismo

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

Restricao inegociavel do projeto: mesma entrada + mesmos parametros = mesmo SVG byte a byte.
Paralelismo (Fase 5) pode introduzir ordem nao deterministica de saida.

## Decisao

Regras: (1) resultados paralelos sao reunidos em ordem deterministica (indice de
cor/bloco, nao conclusao); (2) nenhum horario, endereco de memoria ou iteracao de hash entra no
SVG; (3) numeracao de objetos/cores por regra estavel (contagem, depois criterio lexical);
(4) teste de regressao compara SHA-256 de 3 execucoes.

## Consequencias

Paralelismo permitido sem risco de determinismo; teste dedicado falha o CI se quebrar.
