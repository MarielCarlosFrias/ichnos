# Fase 9 - Lote na GUI (Vetorizar pasta...)

## O que foi entregue

* Acao **Arquivo > Vetorizar pasta...**: escolhe uma pasta, lista as imagens
  (PNG/JPG/JPEG/BMP/WebP, maiusculas e minusculas) e vetoriza cada uma
  escrevendo um SVG ao lado do original (escrita atomica).
* Dialogo de progresso modal com **Cancelar** (cancelamento cooperativo via
  std::atomic<bool>).
* Relatorio consolidado ao final: arquivo, tipo detectado, nos, cores, bytes,
  IoU e SSIM por imagem (QMessageBox com texto detalhado).

## Arquitetura (responsabilidade unica)

A logica ficou em `ichnos::gui::run_batch_trace(files, cancel, progress)`
(`gui/include/ichnos/gui/batch_trace.hpp`, `gui/src/batch_trace.cpp`) - sem
widgets, portanto testavel e reutilizavel (CLI/MCP podem usa-la depois).
Cada arquivo passa pelo mesmo caminho de um clique: analise do tipo -> opcoes
sugeridas -> trace -> escrita -> render -> qualidade.

## Verificacao (teste real, nao so compilacao)

Novo caso em `ichnos_gui_tests` (4/4 verdes):

* pasta temporaria com duas imagens (logo e sprite) + um caminho inexistente;
* `run_batch_trace` escreve `logo.svg` e `sprite.svg`, reporta falha para o
  arquivo ausente (sem escrever `missing.svg`);
* progresso reportado como (3,3);
* cancelamento previo (flag ligada) devolve lista vazia;
* linhas do relatorio com nos > 0 e IoU > 0.

release + ASan/UBSan: 5/5 testes verdes.

## Dividas

* o relatorio e uma caixa de texto simples (tabela rica fica para a fase de
  design);
* parametros fixos (os suggeridos pela analise) - escolher preset manualmente
  no lote fica para a proxima rodada;
* paralelismo entre arquivos ainda nao existe (sequencial e determinista).
