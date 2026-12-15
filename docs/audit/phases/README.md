# Etapa D - registro consolidado das fases

Todas as fases tem commit proprio, teste e medicao antes/depois. Numeros do baseline
python (§tests/data/audit_baseline.py§) salvo em §../baseline/baseline.csv§.

| fase | entrega | medicao principal |
|---|---|---|
| 0 | CLI ordem-independente, versao do CMake, i18n .qm, autosave de rascunhos, fuzzer+bench no CTest | 5/5 testes; fuzzer 20k mutacoes limpo |
| 1 | §trace::QualityReport§ canonico (IoU/SSIM/Hausdorff/tempo) em CLI --report, GUI e MCP | metricas do programa concordam com o baseline python |
| 2 | motor reescrito: paleta CIELAB, marching squares sub-pixel, fundo descartado, nomes uteis | cursor mono IoU 0,964->0,980; mascote 0,414->0,986; cor 2->1 cor |
| 3 | busca automatica de tolerancia com desvio medido | Hausdorff 7,6->1,41 px (piso de medicao) |
| 4 | infraestrutura de preservacao de tracos (opt-in) | documentado; contorno continua melhor |
| 5 | SSIM em float com escopos, campos liberados, analise condicional | RSS 132->62 MB; tempo -30 %; qualidade identica |
| 6 | analise automatica do tipo (CLI --auto, MCP auto, GUI um passo) | corpus classificado corretamente (logo/pixel_art/photo) |
| 7 | camadas (olho/traco/renomear/menu), clipboard, modo diferenca, chips | 4/4 testes de GUI |
| 8 | paleta interativa (trocar/fundir/ocultar) | chips cobertos por teste |
| 9 | lote na GUI (Vetorizar pasta) com progresso, cancelamento e relatorio | run_batch_trace testado (3 arquivos, 1 falha, cancelamento) |
| 10 | experimento da metrica 50% + defeito da costura da costura encontrado | Hausdorff 13 px em (28,21); buraco de ~13 px em circulo |
| 11 | tentativa de fusao de runs degenerados | regressao (mascote 0,956); revertida; correcao correta especificada |
| 5b | teste de GUI do fluxo principal (abrir->vetorizar->exportar->re-parse) | 5/5 testes de GUI |
| 12 | costura ciclica + merge medido (LOO) + guarda anti-cruzamento + primitivas ligadas + flags CLI | hard gate 0 regressoes; detalhe em §fase-12/README.md§ |
| 13 | ilhas de cor de fundo tracadas + alinhamento por proximidade + snap parcial FG-only | mascote H50 64->15; gradient 85->12; icon IoU50 +0,17; detalhe em §fase-13/README.md§ |

## Estado atual dos criterios do documento (cursor_ai.jpg, mono)

| criterio | meta | obtido | estado |
|---|---|---|---|
| IoU | >= 0,995 | 0,9798 | falta |
| desvio maximo | <= 0,5 px | 1,41 px (piso de medicao) | no limite |
| nos | <= 60 | 55 | ok |
| caminho composto unico | 1 | 1 | ok |
| cor preta, sem fundo | sim | sim | ok |
| tempo | < 1 s | 130 ms | ok |
| determinismo | byte a byte | sim | ok |

O IoU residual vem do posicionamento do contorno no nivel perceptual (a medicao de
referencia conta pixels > 32 do fundo, nao o nivel de 50 %). A metrica de 50 % ficou
especificada para adocao assim que a segunda diferenca de boundary (13 px, ainda nao
explicada) for investigada.

## Proximas fases (especificadas em docs/PLAN.md e nas notas de cada fase)

1. ~~correcao da costura por desvio medido~~ (feito na fase 12; metrica de 50% ja roda no baseline);
2. ~~investigar Hausdorff@50 residual~~ (fase 13: ilhas de fundo + fissuras de costura; residual de 1 px em logo/photo aceito e documentado);
3. minimizador de nos por tipo de imagem;
4. design system completo na GUI (componentes, motion,layouts do workspace);
5. drag-reorder de camadas e preset manual no lote.
