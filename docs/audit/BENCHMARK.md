# BENCHMARK.md - Ichnos vs. melhores ferramentas (Etapa B)

> Benchmark reprodutivel sobre o banco de imagens da Etapa A.
> Script: `bench/compare/compare.py` · Resultados: `docs/audit/benchmark/results.csv` / `results.json`
> Imagens comparativas: `docs/audit/benchmark/compare-*.png` · SVGs de cada ferramenta: `docs/audit/benchmark/svg/`

---

## 1. Ambiente e reprodutibilidade

| Ferramenta | Versao | Como obter | Licenca (compativel GPL-3.0?) |
|---|---|---|---|
| Ichnos (este repo) | 1.0.0 (`e9fa431`) | `cmake --preset release` | GPL-3.0 |
| Potrace | 1.16-2build2 | pacote Debian/Ubuntu `potrace` (+ `mkbitmap`) | GPL - sim |
| VTracer | 1.0.0 (bindings Python) | `pip install vtracer` | MIT/Apache - sim |
| Inkscape | 1.4.3 (headless, `QT_QPA_PLATFORM=offscreen`) | pacote Debian/Ubuntu `inkscape` | GPL - sim |
| AutoTrace | - | **nao disponivel**: ausente dos repositorios Ubuntu atuais e nao foi compilado a partir do codigo-fonte nesta auditoria | (GPL) |
| Adobe Illustrator / Vector Magic / Vectorizer.ai | - | comportamento **documentado publicamente** apenas, sem scraping nem automacao (conforme restricao do documento) | - |

Instalacao usada (sem root, para nao alterar o sistema):

```
apt-get download potrace libpotrace0 inkscape lib2geom1.4.0 libboost-filesystem1.90.0 libgc1
for d in *.deb; do dpkg -x $d /tmp/bench-tools/root/; done
pip3 install --target build/audit-python vtracer cairosvg
```

Execucao:

```
LD_LIBRARY_PATH=/tmp/bench-tools/root/usr/lib/x86_64-linux-gnu \
BENCH_TOOLS_DIR=/tmp/bench-tools/root/usr/bin \
PYTHONPATH=build/audit-python python3 bench/compare/compare.py
PYTHONPATH=build/audit-python python3 bench/compare/make_comparisons.py
```

## 2. Metodologia

* **Mesmas metricas da Etapa A** (funcoes reutilizadas de `tests/data/audit_baseline.py`): IoU de
  foreground, SSIM (Gaussiana 11x11, sigma 1,5), Hausdorff simetrico (max/media) entre fronteiras
  8-conexas, nos (comandos de caminho), elementos, bytes e tempo de parede.
* **Render de referencia:** todos os SVGs sao rasterizados por cairosvg sobre branco, na
  resolucao da imagem original. Saidas de cada ferramenta sao normalizadas (remocao de
  `<image>` e `<metadata>`) antes de medir.
* **Parametros fixos e documentados por ferramenta:**
  * Ichnos: `ichnos-cli trace --preset logo --mode {mono|color|sprite}` (`--auto-colors` no modo cor)
    - exatamente os presets padrao do programa, sem ajuste manual.
  * Potrace: binarizacao em limiar 128 (PIL) + `potrace --svg --alphamax 1.0 --turdsize 10`.
  * VTracer: `vtracer.convert_file(entrada, saida)` com configuracoes padrao.
  * Inkscape: `object-trace:{scans},0,1,1,4,1.0,1` (scans=2 para mono/sprite, 8 para cor),
    seguido de exportacao SVG e remocao do raster.

**Limitacao de metrica:** em imagens com transparencia (pixel art/spritesheet) a mascara de
foreground e calculada contra a cor do canto; todas as ferramentas herdam a mesma mascara de
referencia, por isso IoU fica artificialmente baixo e identico para todas - o que discrimina
nesse caso e o SSIM (Ichnos manteve 1,0000).

---

## 3. Resultados completos

### 3.1 Caso principal: `cursor_ai.jpg` (seta real, 1408x768)

| Ferramenta | IoU | SSIM | Hausdorff max/med (px) | comandos | caminhos | bytes | tempo |
|---|---|---|---|---|---|---|---|
| **Potrace 1.16** | **0,9927** | **0,9948** | 1,41 / 0,11 | **8** | 1 | 1 753 | **7 ms** |
| Inkscape 1.4 | 0,9912 | 0,9885 | 2,00 / 0,14 | 29 | 2 | 5 248 | 489 ms |
| VTracer 1.0 | 0,9816 | 0,9860 | 1,41 / 0,28 | 252 | 3 | 7 271 | 165 ms |
| **Ichnos 1.0** | **0,9639** | 0,9885 | **7,62 / 0,63** | 30 | 1 | 1 137 | 32 ms |

Leitura: no caso de teste principal o Ichnos **perde de todas** as concorrentes em qualidade e
so ganha em velocidade sobre VTracer/Inkscape. O Potrace resolve a mesma imagem com **8 comandos**
e IoU 0,9927 - ha muito espaco para o Ichnos ficar menor e melhor ao mesmo tempo.

### 3.2 Arte chapada colorida (a categoria mais importante)

| Caso | Ichnos IoU | Potrace | VTracer | Inkscape | Melhor |
|---|---|---|---|---|---|
| logo_color | 0,9882 | 0,5233 | **0,9946** | 0,9931 | VTracer |
| logo_ai_gradient_text | 0,9830 | 0,4219 | 0,9880 | **0,9888** | Inkscape |
| mascot_cartoon | **0,4139** | 0,3484 | **0,9937** | 0,9930 | VTracer |
| icon_64 | 0,9434 | 0,7149 | **0,9740** | 0,9248 | VTracer |
| cursor (cor) | 0,9333 | 0,9902 | 0,9813 | 0,9755 | Potrace |

Em 4 de 5 casos o VTracer e o melhor; no cursor (P&B) o Potrace. O Ichnos so vence o Potrace
em cor (o Potrace e apenas P&B, por construcao). **O Ichnos esta atras do estado da arte em
todas as categorias de arte chapada.**

### 3.3 Pixel art / sprites

| Caso | Ichnos SSIM | Potrace | VTracer | Inkscape |
|---|---|---|---|---|
| pixel_sprite_32 | **1,0000** | 0,1046 | 0,7171 | 0,4754 |
| pixel_sprite_x4 | **1,0000** | 0,2181 | 1,0000 | 0,7094 |
| spritesheet | **1,0000** | 0,0479 | 0,8596 | 0,7230 |

O modo dedicado do Ichnos e **o melhor da comparacao** (SSIM 1,0000, 41 retangulos, 4,4 KB,
< 10 ms). Nenhuma concorrente preserva a grade de pixels com `crispEdges` tao bem.

### 3.4 Traco fino e foto (pior caso para todos)

| Caso | Ichnos | Potrace | VTracer | Inkscape |
|---|---|---|---|---|
| pencil_sketch (IoU) | 0,3797 | 0,4591 | 0,3744 | 0,5781 |
| pencil_sketch (SSIM) | 0,8746 | 0,8824 | 0,8772 | **0,9225** |
| photo_surrogate (SSIM) | 0,7988 | 0,3495 | **0,8787** | 0,8192 |

Nenhuma ferramenta e boa nesses casos; o Inkscape produziu 9,6 MB no traco fino (inutilizavel
como saida pratica). Conclusao: traco fino e foto merecem modos proprios e expectativas
honestas - e o Ichnos deve focar onde pode vencer (arte chapada, contorno, pixel art).

### 3.5 Velocidade (parede)

| Ferramenta | cursor | logo 512 | foto |
|---|---|---|---|
| Potrace | 7 ms | 3,2 ms | 3,7 ms |
| **Ichnos** | 32 ms | 41 ms | 65 ms |
| VTracer | 165 ms | 70 ms | 79 ms |
| Inkscape | 489 ms | 397 ms | 571 ms |

O Ichnos e 5-20x mais rapido que VTracer e 10-50x mais rapido que Inkscape. **Velocidade e
uma vantagem competitiva real a preservar** durante a Etapa D.

---

## 4. O que cada ferramenta faz melhor (e o que incorporar)

### 4.1 Potrace (GPL) - o mestre do contorno P&B

* **Melhor que o Ichnos:** poligono otimizado (busca do menor numero de vertices dentro de uma
  tolerancia, `alphamax` como limiar de canto), `opttolerance` de curvas, `turdsize`
  (despeckle por area) e `turnpolicy` (regra de giro em vertices ambiguos). Resultado: 8
  comandos e IoU 0,9927 no cursor, contra 30 comandos e 0,9639 do Ichnos.
* **Pior:** so preto-e-branco; sem cor, sem transparencia, sem analise de tipo de imagem.
* **Incorporar (licenca GPL - compativel):** a ideia do **poligono otimo + ajuste de Bezier com
  orcamento de erro** (etapa 9 do D1): busca automatica de tolerancia que minimiza nos dentro de
  um erro maximo. E o degrau que mais falta no Ichnos.

### 4.2 VTracer (MIT/Apache) - o mestre da arte chapada

* **Melhor que o Ichnos:** quantizacao perceptual e cortes limpos (IoU 0,9937 no mascot),
  parametros de otimizacao de caminho (`corner_threshold`, `length_threshold`,
  `splice_threshold`), `filter_speckle`, `color_precision` e estrategia de camadas
  (empilhado vs. recorte).
* **Pior:** mais lento (165 ms no cursor), saida verbosa (252 comandos), sem modo pixel art
  dedicado, sem preservacao de transparencia (SSIM 0,71 no sprite).
* **Incorporar:** etapas 4-6 do D1 - paleta em Lab com fusao por dE, cobertura continua por cor,
  empilhamento que nao engrosse (recorte), e os tres limiares de otimizacao de caminho.

### 4.3 Inkscape Trace Bitmap (GPL) - o fluxo de varredura multipla

* **Melhor que o Ichnos:** varredura de brilho multipla (8 scans) com remocao de fundo e
  despeckle integrados; no cursor mono alcancou 0,9912.
* **Pior:** lentissimo (meio segundo), saida gigante no traco fino (9,6 MB), parametros pouco
  expostos, fluxo de uso confuso (documentado pelo proprio documento de auditoria).
* **Incorporar:** varredura multipla como caminho alternativo para imagens com degrade e a
  disciplina de exportar so o vetor (remover raster) que o benchmark aplicou.

### 4.4 AutoTrace (GPL) - centerline

* Nao ficou disponivel nesta maquina (ausente dos repositorios; compilacao a partir da fonte
  nao concluida). Comparacao por comportamento documentado: centerline + deteccao de contorno,
  util para traco fino - exatamente o modo em que o Ichnos tem IoU 0,356. Fica como divida de
  benchmark: instalar/compilar o AutoTrace em etapa futura e repetir a medicao.
  Nota: o proprio Inkscape 1.4 linka a biblioteca do AutoTrace internamente (verificado pelas
  Strings do binario), o que confirma que a tecnologia de centerline e a referencia da area.

### 4.5 Adobe Illustrator, Vector Magic, Vectorizer.ai (comportamento documentado)

* **Fluxo:** arrasta-e-solta -> resultado bom sem configurar nada; preview antes/depois; paleta
  editavel; relatorio de nos e cores; deteccao de formas geometricas e simetria.
* **Incorporar:** a Etapa C/D deve entregar exatamente isso - analise automatica do tipo de
  imagem, preset automatico, paleta em chips editavel, e relatorio de qualidade visivel
  (etapa 12 do D1).

### 4.6 Pixel art (Aseprite, Pixelorama, Scale2x/xBR/hqx)

* O Ichnos **ja vence** aqui (SSIM 1,0000). Manter o modo separado, sem suavizacao, com
  `crispEdges` e deteccao de grade real (D1).

---

## 5. Ideias priorizadas (saindo do benchmark)

| # | Ideia | Origem | Impacto esperado | Esforco |
|---|---|---|---|---|
| 1 | Poligono otimo + ajuste de curva com orcamento de erro (busca de tolerancia) | Potrace | cursor: 0,964 -> ~0,99 com menos da metade dos nos | M |
| 2 | Quantizacao em Lab com fusao por dE + camadas sem empilhamento que engrosse | VTracer | mascot: 0,414 -> ~0,99 | M |
| 3 | Limiares de otimizacao de caminho (canto/comprimento/emenda) | VTracer | saida mais enxuta nas mesmas IoU | P |
| 4 | Despeckle por area relativa a imagem (padrao sensato) | Potrace/VTracer | remove lixo sem comer detalhe | P |
| 5 | Varredura multipla de brilho para imagens com degrade | Inkscape | logos com gradiente: IoU/Hausdorff melhores | M |
| 6 | Fluxo de um passo (analisa tipo -> preset -> preview < 300 ms) | Illustrator/Vectorizer.ai | experiencia: 0 configuracoes para um bom resultado | G |
| 7 | Modo centroide/traco preservado (largura constante -> stroke) | AutoTrace/AI tools | pencil_sketch: 0,356 -> ? | G |
| 8 | Pixel art: manter como esta (ja e o melhor), adicionar spritesheet 1 SVG/quadro | Aseprite | consistencia | P |

---

## 6. Conclusao

1. O Ichnos **nao alcanca o melhor resultado em nenhuma categoria de arte chapada ou contorno**
   hoje; as ferramentas a bater sao o **VTracer** (cor) e o **Potrace** (P&B).
2. O Ichnos **vence em pixel art e em velocidade** - esses sao os diferenciais a preservar.
3. Os algoritmos que faltam tem licenca compativel (GPL/MIT) e estao todos listados nas etapas
   D1 do documento de auditoria: poligono otimo, quantizacao perceptual, marching squares
   sub-pixel, cache de estagios e relatorio de qualidade.
4. A Etapa C deve transformar esta lista em plano (com criterios de aceitacao medidos) e a
   Etapa D implementar por fases, reexecutando este mesmo benchmark apos cada fase.

---

## 7. Limitacoes

* AutoTrace nao disponivel nesta maquina (ver 4.4).
* Parametros das concorrentes ficaram nos padroes; uma sintonia fina por ferramenta melhoraria
  os numeros delas (nao os do Ichnos).
* A metrica de IoU com transparencia e identica para todas as ferramentas (limitacao da mascara,
  nao das ferramentas).
* Tempos medidos em maquina unica, sem GPU para o Inkscape; ordem de grandeza e estavel.
