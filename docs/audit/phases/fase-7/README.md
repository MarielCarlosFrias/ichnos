# Fase 7 - Funcionalidades de fluxo no editor (camadas, clipboard, diferenca, paleta)

## Entregue

1. **core::SetFlagsCommand** (novo comando desfazivel) + teste unitario: alterna
   visibilidade e bloqueio de um objeto.
2. **LayersPanel** (docs/design/DESIGN.md secao 8.3):
   - coluna de estado com caixa de verificacao (olho) e marcador de bloqueio;
   - menu de contexto: Renomear (F2), Duplicar, Mostrar/Ocultar, Bloquear/Desbloquear,
     Excluir;
   - renomear por duplo clique;
   - dica de uso no rodape do painel.
3. **Clipboard do sistema** (menu Editar):
   - Copiar SVG (Ctrl+Shift+C) - copia o SVG do documento atual;
   - Colar SVG (Ctrl+Shift+V) - substitui o documento pelo SVG da area de
     transferencia (validado pelo parser);
   - Colar imagem para vetorizar (Ctrl+Shift+I) - imagem da area de transferencia
     vai direto para o painel de vetorizacao (que ja analisa o tipo sozinho).
4. **Modo diferenca** no painel de vetorizacao: caixa "Show difference (x4)" que
   mostra |original - traco| ampliado 4x (preto = identico);
5. **Paleta emitida em chips**: cor de cada grupo do documento tracado, com
   tooltip hex e nome acessivel.

## Verificacao

* release + ASan/UBSan: 5/5 testes verdes (29 casos unitarios);
* capturas: docs/audit/screenshots/02-vectorize-workspace.png (paleta + metricas)
  e 02b-vectorize-difference.png (modo diferenca);
* fluxo medido: 2 cliques, ~0,5 s para a previa (GUI offscreen).

## Dividas

* chips ainda nao permitem fundir/remover/travar cores (interacao completa da
  paleta precisa de suporte no pipeline: mesclar clusters e re-traco seletivo);
  hoje os chips sai informativos.
* arrastar para reordenar camadas (drag & drop) e olho/cadeado como icones
  desenhados ficam para a proxima rodada;
* lote na GUI (pasta inteira) continua apenas na CLI.
