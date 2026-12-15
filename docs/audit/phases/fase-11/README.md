# Fase 11 - Correcao da costura: tentativa, regressao, reversao

## Tentativa

Fundir runs degenerados (menos de 3 pontos) no vizinho dentro de fit_bezier, para
eliminar a corda de 2 pontos na costura do contorno fechado que abre um buraco de
~13 px dentro de circulos solidos (defeito registrado na fase 10).

## Resultado por caso (baseline python, antes vs depois da tentativa)

| caso | IoU antes | IoU depois | observacao |
|---|---|---|---|
| cursor_ai mono | 0,9798 | 0,9798 | neutro |
| cursor_ai cor | 0,9827 | 0,9827 | neutro |
| logo_color | 0,9949 | 0,9949 | nos 96 -> 102 |
| logo_ai_gradient | 0,9758 | 0,9531 | regressao |
| mascot | 0,9859 | 0,9559 | regressao |
| cursor_surrogate mono | 0,9886 | 0,4747 | regressao grave |
| photo | 0,9861 | 0,9880 | melhora |

## Diagnostico

A fusao remove cantos genuinos: o contorno do substituto tem um canto real na
regiao da costura; fundi-lo num run curvo distorce a forma (IoU 0,47) e aumenta
os nos (33 -> 48, porque o run fundido precisa de mais divisoes). O caso do
circulo (buraco) e o caso do substituto (canto real) tem a mesma assinatura local
(run de 2 pontos na costura) mas exigem tratamentos opostos.

## Correcao correta (proxima fase, especificada)

Fundir o run de 2 pontos somente quando o desvio medido dos pontos do contorno
ate a corda couber na tolerancia (a corda e boa aproximacao do arco). No split do
run degenerado, medir max_perp dos pontos do run original contra a corda; se for
menor ou igual a tolerancia, fundir; senao, manter o canto. Assim a geometria
decide em vez da heuristica de contagem de vertices.

## Estado

Tentativa revertida; baseline e testes voltaram ao melhor estado conhecido
(todos verdes; cursor mono IoU 0,9798, Hausdorff 1,41 px).

## Segunda tentativa (rodada 9): conserto estreito

Dobrar a costura no run anterior SOMENTE quando o run degenerado for o ultimo de
um contorno fechado e o angulo de entrada indicar canto real (medido contra a
direcao de entrada):

* caso do circulo (64x64): buraco continua ausente (hole=0) mas o Hausdorff piorou
  de 1,0 px para 3,0 px e o IoU de 0,9592 para 0,9428 - o run fundido e longo
  demais para um cubico unico;
* um teste de unidade quebrou.

Conclusao: a corda de 2 pontos na costura e, nesse caso, a MELHOR aproximacao; o
buraco original nao vinha da corda em si, mas da interacao com o cubico vizinho
(ainda nao isolada). Terceira tentativa tambem revertida; o estado conhecido
(todos os testes verdes, cursor mono IoU 0,9819) permanece.

## Estado do conhecimento (para a proxima tentativa)

* o buraco aparece com a metrica de 50 % e algumas configuras de budget;
* a corda pura nao o causa (medido: hole=0 com a corda, Hausdorff 1,0 px);
* fundir o run inteiro piora o ajuste do circulo;
* a reintroducao do buraco depende do par (run anterior, corda) - investigar o
  primeiro cubico do caminho (pontos de controle que cruzam a corda).
