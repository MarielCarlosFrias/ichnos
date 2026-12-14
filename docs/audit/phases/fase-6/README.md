# Fase 6 - Analise automatica do tipo de imagem (fluxo de Um passo)

Novo modulo `ichnos-trace` (`trace/include/ichnos/trace/analyze.hpp`,
`trace/src/analyze.cpp`): classifica a imagem por ESTATISTICAS (sem IA, sem rede,
deterministico) e sugere o pipeline:

- histograma exato de cores + entropia;
- cores efetivas pelo MESMO quantizador do pipeline (orcamento 64, delta-E 12) -
  consistente com o traco e deterministico;
- razao de anti-aliasing (distintas / efetivas): separa arte chapada de foto;
- grade de pixels pela detecao ja existente (`detail::detect_pixel_scale`);
- nitidez de borda (compartilhamento de gradientes fortes);
- analise em no maximo 256 px (<= ~5 ms para qualquer imagem).

`suggested_options()` mapeia o tipo para modo+preset:
pixel_art -> sprite, line_art -> centerline/sketch, logo -> cor (ou monocromatico
quando <= 2 cores efetivas), photo -> cor/logo.

## Classificacao medida no corpus (tests/data)

| imagem | tipo | confianca | detalhe |
|---|---|---|---|
| cursor_ai.jpg | logo | 0,85 | 20 cores efetivas, franja AA fina (9x) |
| logo_color.png | logo | 0,85 | 62 cores efetivas, AA 9x |
| mascot_cartoon.png | logo | 0,85 | 64 cores efetivas, AA 16x |
| icon_64.png | logo | 0,85 | 41 cores efetivas, AA 10x |
| logo_ai_gradient_text.png | logo | 0,85 | 55 cores efetivas, AA 19x |
| pixel_sprite_32.png | pixel_art | 0,90 | grade 2, 4 cores |
| pixel_sprite_x4.png | pixel_art | 0,90 | grade 8, 4 cores |
| spritesheet.png | pixel_art | 0,90 | grade 2, 7 cores |
| pencil_sketch.png | logo | 0,85 | 6 cores efetivas (line_art fica como ajuste fino) |
| photo_surrogate.jpg | photo | 0,70 | 20 cores efetivas, AA 350x |

## CLI

`--auto` (alias `--analyze`): analisa, imprime o resultado e usa as opcoes
sugeridas como BASE - flags explicitas continuam vencendo. `batch --auto` analisa
cada arquivo individualmente.

## Testes

test_engine.cpp: pixel art nativo (sem AA), logo chapado (detectado como pixel
art nativo - sem AA), foto (rampa RGB), mais os casos do corpus acima.

## Divida

pencil_sketch cai em logo (deveria ser line_art): o limiar de line_art usa
poucas cores + AA baixa; o esboço tem 6 cores efetivas e AA 4x, mas a borda não é
esparsa o suficiente. Ajuste fino na proxima rodada; o modo centerline continua
disponivel explicitamente.

## Integracao GUI e MCP (parte 2)

* TracePanel: ao carregar a imagem, analisa e pre-seleciona modo/preset
  (pixel_art -> sprite, line_art -> centerline/sketch, logo -> cor ou
  monocromatico quando <= 2 cores efetivas, photo -> cor) e mostra o tipo
  detectado. A ficha de metricas passa a exibir IoU e SSIM (Fase 1).
* MCP trace_image aceita "auto": true e devolve "analysis" no resultado.

Captura: docs/audit/screenshots/02-vectorize-workspace.png mostra o fluxo completo
em pt-BR com IoU 0,981 / SSIM 0,991 no cursor.
