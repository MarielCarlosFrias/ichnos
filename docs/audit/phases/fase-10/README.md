# Fase 10 - Experimento de metrica 50%: defeito real encontrado e revertido

## O que foi tentado

Substituir a mascara de foreground (limiar fixo de distancia > 32 ao fundo) pelo
**contorno de 50%**: Otsu sobre o histograma de distancias para separar as classes
e depois metade do nivel mediano do foreground como limiar - a definicao que o
documento de auditoria pede ("desvio em relacao ao contorno de 50 % do original").

## O que a metrica nova revelou (defeito REAL, nao metrico)

Imagem de teste 64x64 (quadrado vermelho 8..55 com circulo azul raio 12):

* com o limiar antigo (>32): IoU 0,959, Hausdorff max 1,0 px - aparentava bom;
* com o limiar de 50%: IoU 0,958, **Hausdorff max 13,0 px** em (28,21).

Investigacao: a mascara renderizada tem um **buraco de ~13 px dentro do circulo
azul**. O SVG gerado contem, no caminho do circulo, a sequencia final
"... C44.5 27.909 41.303 23.545 38 21.5 L32 19.5 L31 20.5 Z": um run de dois
pontos na costura do contorno fechado, convertido em corda, que se cruza com o
cubico vizinho; com fill-rule evenodd o cruzamento vira um furo na arte.

Reproducao minima: tracedr uma imagem com um circulo solido e inspecionar o `d`
do grupo - as duas linhas antes do Z.

## Correcoes tentadas e revertidas

1. tangente por diferenca central em contornos fechados: sem efeito no caso;
2. fusao de runs degenerados (< 3 pontos) no vizinho: piorou (13 -> 16 px) e
   quebrou um teste - a implementacao do wrap-around do ultimo run estava
   errada. Ambas revertidas; a arvore volta ao estado com todos os testes
   verdes.

## Decisao

A metrica antiga (>32) continua em uso porque: (a) e a que o baseline e a CI
usam, e troca-la exigiria renormar todos os numeros; (b) a metrica nova expoe
um defeito de motor que ainda nao esta corrigido - adota-la agora publicaria
numeros piores por um defeito conhecido.

## Proxima fase (registrada, com reproducao)

* Corrigir a costura de contornos fechados em fit_bezier: fundir runs com menos
  de 3 pontos tratando corretamente o wrap-around, e so colapsar para linha
  quando o desvio medido do arco ate a corda for realmente <= tolerancia
  (hoje o limite implicito corta a linha do topo de um circulo de raio 12).
 Depois: reexecutar o experimento da metrica 50% e adota-la se os numeros
  fecharem (metrica alinhada com o criterio do documento).
