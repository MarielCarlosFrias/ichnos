# Como criar uma figura do zero

Neste tutorial você vai desenhar um **pôster de foguete** usando as ferramentas
básicas do Ichnos. O resultado final está em
`../training/06_figura_completa.svg` — abra-o depois para comparar.

Tempo estimado: 10 a 15 minutos. Tudo funciona offline.

## 1. Criar o documento

1. Abra o Ichnos e clique em **Novo Documento SVG** (ou **Ctrl+N**).
2. A página nasce com **512 × 512** unidades. Se quiser conferir, o tamanho
   aparece ao posicionar o mouse e no painel **Propriedades**.

## 2. Fundo do espaço

1. Escolha a ferramenta **Retângulo (R)** e arraste um retângulo que cubra a
   página inteira (ou desenhe um qualquer e ajuste em **Propriedades**:
   **Position X = 0**, **Position Y = 0**, **Size W = 512**, **Size H = 512**).
2. Em **Propriedades → Fill**, clique em **Choose...** e escolha um azul bem
   escuro, por exemplo `#0f172a`. Em **Stroke**, clique em **None**.
3. Ainda em **Fill**, troque o tipo para **Linear gradient**, escolha **Start**
   `#0f172a` e **End** `#1e3a8a`, e coloque o ângulo em **90°** (de cima para
   baixo).
4. Na aba **Camadas**, faça duplo clique no nome e renomeie para `fundo`.

> Dica: você também pode criar o fundo com **Retângulo (R)**, mudar a cor e
> depois usar **Objeto → Enviar para Trás** (ou **Trazer para Frente**) para
> controlar a ordem de desenho.

## 3. Estrelas

1. Selecione **Elipse (E)** e, segurando **Shift**, desenhe um círculo pequeno
   (cerca de 14 px de diâmetro).
2. Em **Propriedades**, deixe **Fill** amarelo claro (`#fde68a`) e **Stroke**
   **None**.
3. Use **Duplicar (Ctrl+D)** várias vezes e arraste cada estrela para um canto
   diferente do céu. Você também pode mudar o tamanho pelos quadradinhos da
   seleção (**Selecionar (V)**) ou pelos campos **Size W/H**.
4. Opcional: para uma estrela de 5 pontas, escolha **Caneta (P)** e clique em 10
   pontos alternando ponta e vale; clique no primeiro ponto para fechar e pinte
   de `#fde68a`.

## 4. Chama do foguete

1. Com **Elipse (E)**, desenhe uma elipse vertical embaixo, no centro
   (aproximadamente **Position X = 208**, **Y = 360**, **W = 96**, **H = 132**).
2. Pinte com **Fill** laranja `#f97316` e **Stroke** **None**.
3. Desenhe uma segunda elipse menor por dentro (**W = 52**, **H = 78**, no
   centro da primeira) e pinte de amarelo `#fde047`.

A chama já está pronta e deve ficar **atrás** do corpo do foguete — como o corpo
será desenhado depois, ele naturalmente cobre a parte de cima da chama.

## 5. Aletas com a Caneta

1. Escolha **Caneta (P)** e clique em três pontos para formar um triângulo na
   esquerda do foguete: `(204, 304)`, `(144, 384)` e `(204, 358)`.
2. Clique no primeiro ponto (ou dê duplo clique / **Enter**) para fechar o
   caminho.
3. Em **Propriedades**: **Fill** azul `#0284c7`, **Stroke** **None**. Renomeie a
   camada para `aleta_esquerda`.
4. Selecione-a com **Selecionar (V)** e pressione **Ctrl+D** para duplicar.
5. Com a cópia selecionada, use **Objeto → Espelhar Horizontal**. Arraste a
   aleta espelhada para o lado direito do corpo (as guias inteligentes ajudam a
   alinhar; **Ctrl+Shift+G** liga/desliga o encaixe em objetos).

## 6. Corpo do foguete

1. Escolha **Elipse (E)** e desenhe uma elipse alta e centralizada: **Position
   X ≈ 200**, **Y ≈ 70**, **W ≈ 112**, **H ≈ 310**.
2. **Fill** vermelho `#e11d48`; **Stroke** **None**.
3. Renomeie a camada para `corpo`. (O arquivo de referência usa uma curva com
   topo pontudo feita com **Caneta (P)**; a elipse deixa o foguete com ponta
   arredondada — as duas versões funcionam.)

## 7. Faixa e janela

1. **Retângulo (R)**: desenhe uma faixa horizontal sobre o corpo, mais ou menos
   **W = 112**, **H = 28**, em **Position Y ≈ 286**. **Fill** branco `#f8fafc`,
   **Stroke** **None**. Ajuste **Position X** para alinhar com o corpo.
2. **Elipse (E)** com **Shift**: desenhe um círculo branco `#f8fafc` no alto do
   corpo (**W = 80**, **H = 80**, **Position X ≈ 216**, **Y ≈ 160**).
3. Por cima, desenhe outro círculo menor azul-claro `#38bdf8` (**W = 56**,
   **H = 56**, same centro) — é o vidro da janela.
4. Opcional: um círculo pequeno `#e0f2fe` no canto superior esquerdo do vidro
   vira o brilho.

## 8. Organizar e agrupar

1. Na aba **Camadas**, renomeie as partes (`fundo`, `estrelas`, `chama`,
   `aleta_esquerda`, `aleta_direita`, `corpo`, `faixa`, `janela`).
2. Para agrupar: selecione uma parte, **Shift+clique** em outra e use **Objeto →
   Agrupar Selecionados**. Repita para juntar as demais partes do foguete.
3. Agora arraste o grupo: tudo se move junto. Use **Objeto → Desagrupar** para
   separar de novo.
4. Teste **Objeto → Trazer para Frente / Enviar para Trás** e **Centralizar na
   Página**. Teste **Ctrl+Z** (desfazer) e **Ctrl+Shift+Z** (refazer).
5. Use **Ctrl+0** para ajustar o zoom à página e **Ctrl+G** para testar o
   encaixe na grade.

## 9. Texto em curvas (opcional)

1. Escolha **Objeto → Inserir Texto (como Curvas)...** (ou a ferramenta
   **Texto (T)** e clique no canvas).
2. Digite, por exemplo, `ICHNOS`. O texto entra convertido em contornos de
   curva — não depende de fontes instaladas em outro computador.
3. Pinte de `#fde68a`, redimensione e posicione sob o foguete.

## 10. Salvar e exportar

1. **Ctrl+S** (ou **Arquivo → Salvar**) grava o SVG editável.
2. **Arquivo → Exportar PNG** (**Ctrl+Shift+E**) gera uma imagem PNG do
   documento.
3. Abra `../training/06_figura_completa.svg` no Ichnos e compare com o seu
   desenho. O arquivo de referência tem 20 objetos, 28 nós e usa um gradiente no
   fundo.

## Próximos passos

- **Vetorizar uma imagem:** abra `../training/05_rastreio.png` (ou arraste-o
  para a janela), escolha **Modo Color**, **Preset Logo** e clique em **Aplicar
  no Editor**. Compare com `../training/05_rastreio_resultado.svg`.
- **Treinar formas e booleanas:** abra `../training/01_formas_basicas.svg`,
  `../training/03_booleanas_e_grupos.svg` e `../training/04_texto_e_cores.svg`.
- **Editar um modelo pronto:** abra um dos arquivos em `../templates/` e
  personalize cores, formas e nomes das camadas.
