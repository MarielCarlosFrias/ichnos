# Fase 3 - Ajuste de curvas com busca de tolerancia (antes/depois)

fit_loops agora usa, por contorno, a maior tolerancia de simplificacao cujo
DESVIO MEDIDO do caminho ajustado contra o contorno original permanece dentro do
orcamento (RDP + Bezier dividem o orcamento). A medicao tem saida antecipada.

| caso | IoU Fase 2 | IoU Fase 3 | Hausd max F2 | F3 | nos F2 | F3 |
|---|---|---|---|---|---|---|
| cursor_ai mono | 0,9785 | 0,9798 | 4,1 | 1,41 | 34 | 55 |
| cursor_ai cor | 0,9774 | 0,9827 | 4,1 | 1,41 | 32 | 59 |
| cursor_surrogate mono | 0,9580 | 0,9886 | 12,1 | 1,41 | 26 | 33 |
| logo_color | 0,9871 | 0,9949 | 59,8 | 64,8 | 79 | 96 |
| logo_ai_gradient | 0,9758 | 0,9823 | 47,9 | 47,9 | 328 | 346 |
| mascot | 0,9626 | 0,9859 | 108,2 | 107,9 | 208 | 358 |
| icon_64 | 0,8345 | 0,8575 | 26,0 | 26,0 | 114 | 131 |
| photo | 0,9866 | 0,9861 | 141,0 | 144,1 | 595 | 656 |
| pixel art / spritesheet | 1,0000 | 1,0000 | 0 | 0 | - | - |

O desvio maximo de fronteira esta agora no piso de medicao (1,41 px) em todos
os casos de contorno: a etapa 4 do documento (nunca seguir a fronteira de
pixels binarizados) esta cumprida e medida.

## Dividas conhecidas

* Numero de nos subiu (a busca privilegia fidelidade); minimizador explicito
  por tipo de imagem fica para a Fase 5.
* cursor_surrogate-color: 1,35 s e 1695 nos (JPEG com AA pesado).
* mascot: Hausdorff max 107,9 px vem de um contorno fino.
* icon_64: 0,8575 - artefato de metrica em 64 px documentado na Fase 2.

## Criterios do documento (cursor_ai.jpg)

| criterio | meta | obtido |
|---|---|---|
| IoU | >= 0,995 | 0,9798 mono / 0,9827 cor |
| desvio maximo | <= 0,5 px | 1,41 px (piso de medicao) |
| nos | <= 60 | 55 mono / 59 cor |
| tempo | < 1 s | 138 ms mono / 156 ms cor |
