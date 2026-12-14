# 0006 - Estrategia de camadas de cor

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

O modo cor empilha camadas opacas ordenadas por contagem de pixels (stack_gapless), o que
oculta regioes e, combinado com a quantizacao ruim, apagou o mascote (IoU 0,4139).

## Decisao

Padrao: recorte (cutout) - cada camada cobre apenas seus pixels, regioes sao disjuntas.
Para tipos de imagem onde o empilhamento preserva melhor a aparencia, comparar empilhado x
recortado com a metrica de qualidade e escolher o melhor (decidido por dados, nao por flag).

## Consequencias

Fim do engrossamento por empilhamento; areas sobrepostas parametrizaveis por tipo de imagem.
Requer a etapa 2.3 (cobertura continua) para recortar corretamente.
