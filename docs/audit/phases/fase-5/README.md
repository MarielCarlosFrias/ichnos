# Fase 5 - Eficiencia (memoria e tempo)

## Mudancas

1. SSIM canonico em float (era double) com intermediarias em escopo: no maximo
   cinco planos vivos (2 medias + varA + varB + cov).
2. Campo de cobertura liberado apos a extracao do contorno (mono) e por cor
   (cor), em vez de acumular todos os campos.
3. Analise de traco so executa quando preserve_strokes esta ligado.

## Medicoes (cursor_ai.jpg 1408x768, GNU time)

| metrica | antes | depois |
|---|---|---|
| pico RSS (trace puro) | 132 MB | 62 MB |
| pico RSS (trace + render + SSIM) | 132 MB | 77 MB |
| tempo mono | 210 ms | 141 ms |
| tempo cor | 223 ms | 159 ms |

## Qualidade (inalterada, como exigido)

| caso | IoU | Hausdorff max | nos |
|---|---|---|---|
| cursor mono | 0,9798 | 1,41 | 55 |
| cursor cor | 0,9827 | 1,41 | 59 |
| mascot | 0,9859 | 107,9 | 358 |
| logo_color | 0,9949 | 64,8 | 96 |
| pixel art | 1,0000 | 0 | - |

## Experimento registrado (revertido)

Corte antecipado da busca de tolerancia (parar no primeiro candidato que
qualifica): 141 ms -> 93 ms MAS 55 -> 68 nos (a contagem de nos NAO e monotona
na tolerancia, porque eps grossa reduz o orcamento do fit e gera mais
segmentos). Revertido; a busca completa foi mantida.

Calibracao do limiar de cantos (35..85 graus): 55-68 nos e IoU 0,9815-0,9819 -
55 graus (preset logo) confirmado como bom. Limiares baixos (35-45) explodem
para ~710 nos e 900 ms.

## Dividas restantes da Fase 5

* cache de estagios + preview em baixa resolucao + debounce (GUI);
* paralelismo por cor/bloco;
* cursor_surrogate-color: 1,4 s e 1695 nos (JPEG com AA pesado) - candidato a
  orcamento adaptativo por tipo de imagem;
* lab_cache de 26 MB (float Lab ou cache preguioso).
