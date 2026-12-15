# Fase 13 - Ilhas de cor de fundo e costuras parciais entre camadas

Investigacao aberta pela fase 12: Hausdorff@50 catastrofico em
`logo_color` (119,6 px), `logo_ai_gradient_text` (85,0 px), `mascot_cartoon`
(64,1 px) e `photo_surrogate` (145,0 px), com fronteiras de saida distantes
das de referencia mesmo com IoU alto.

## Diagnostico (dois mecanismos, nao um)

1. **Ilhas internas da cor de fundo descartadas junto com o fundo.**
   `detect_background_clusters` + `discard_background` removi o cluster inteiro
   da paleta; regioes internas da mesma cor (branco dos olhos, contadores de
   letras, interiores do icon_64) sumiam do traco e viravam buracos
   transparentes. A fronteira da pupila/contorno flutuava dentro do buraco,
   a dezenas de px da fronteira de referencia.
2. **Fissuras de 1 px em costuras parciais entre camadas.** Anéis
   complementares de campos diferentes carregam vertices de marching-squares
   diferentes ao longo da mesma fronteira; o alinhamento exato por assinatura
   so casa sequencias identicas. Em fronteiras PARCIAIS (base da orelha contra
   a faixa de contorno), os dois fits independentes somam AA < 1 e abrem uma
   fissura transparente de 1 px dentro de regioes preenchidas — um unico pixel
   assim fixa o Hausdorff maximo (o pixel mais distante da fronteira alheia).

## Correcoes (`trace/src/trace.cpp`)

- **Camadas de ilha de fundo**: loops do campo do cluster de fundo cujo
  interior tem cobertura media > 0,5 (grade interna + point-in-polygon;
  loops que tocam a borda do canvas sao o contorno externo e sao descartados)
  sao emitidos como camadas inferiores, na cor media das bordas 5x5 (nao a cor
  media do cluster, que tingia os contadores do gradient).
- **Alinhamento por proximidade** entre camadas distintas: anéis com bbox e
  area compativeis e distancia simetrica amostrada <= 2,0 px sao snapados
  bitwise no mais antigo (orientacao por sinal da area).
- **Snap parcial FG-only**: vertices a <= 1,0 px (1,5 px no vertice inicial do
  loop) de um anel de outra camada de primeiro plano sao projetados sobre ele.
  Pares envolvendo camadas de fundo ficam fora (arrastavam os contadores do
  texto e derrubavam o IoU legado).

## Resultado (baseline vs fase 12)

Hard gate: 0 regressoes > 0,002 de IoU (legado ou _50); pixel-art byte-identico.

| caso | dIoU | dIoU50 | Hausdorff@50 | media@50 |
|---|---|---|---|---|
| mascot_cartoon | +0,0022 | +0,0092 | 64,1 -> 15,0 | 4,63 -> 0,63 |
| logo_ai_gradient_text | +0,0014 | +0,0015 | 85,0 -> 12,1 | 3,12 -> 0,64 |
| icon_64 | +0,0892 | +0,1696 | 12,8 -> 12,8 | 4,01 -> 3,17 |
| cursor_surrogate-color | +0,0131 | +0,0041 | 16,0 -> 7,1 | 1,31 -> 1,28 |
| logo_color | -0,0002 | -0,0001 | 119,6 -> 119,6 | 8,02 -> 8,96 |
| photo_surrogate | -0,0005 | -0,0000 | 145,0 -> 146,7 | 21,46 -> 22,24 |

Teste novo: ilha de fundo interna (olho branco com pupila) tracada e renderizada
sobre fundo preto; suite 5/5 e ASan/UBSan limpos.

## Residual aceito

- `logo_color` (119,6 px) e `photo_surrogate` (145,0 px): o maximo e UM pixel de
  fissura AA no meio de regiao preenchida onde os vertices das duas camadas
  distam > limiares praticos ou a costura e interna a um unico anel. A media
  measura o resto; o maximo e hipersensivel a pixels individuais. Resolver de
  vez pediria hierarquia de regioes estilo VTracer (fronteiras construidas uma
  vez, compartilhadas) — mudanca arquitetural fora do escopo.
- O snap parcial pode arrastar vertices em contornos paralelos a <= 1 px;
  observado apenas em linhas de contorno de 1 px (icon), sem regressao medida.
