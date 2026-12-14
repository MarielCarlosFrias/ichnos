# 0010 - Sistema de design proprio

- Status: aceito
- Data: 2026-12-14
- Fonte: Etapa C (docs/PLAN.md), derivado de docs/audit/AUDIT.md e docs/audit/BENCHMARK.md

## Contexto

A interface parece o estilo padrao do Qt (auditoria A4); tokens existem mas o sistema e
incompleto (sem componentes proprios, icones unificados, tipografia embutida, estados
completos, motion, acessibilidade verificada).

## Decisao

Implementar docs/design/DESIGN.md: tokens em um unico lugar (cor, espacamento em grade de
4 px, raios, sombras, duracoes), QSS derivado dos tokens, componentes proprios onde o Qt for
insuficiente, conjunto de icones SVG unico, temas claro/escuro, fonte embutida de licenca
livre (Inter ou similar), estados completos, animacoes <= 150 ms respeitando reduzir
movimento, navegacao por teclado completa e contraste WCAG AA.

## Consequencias

Identidade visual propria (conceito rastro/traco) e consistencia; custo de manutencao maior
que QSS padrão, mitigado por gerar o QSS a partir dos tokens.
