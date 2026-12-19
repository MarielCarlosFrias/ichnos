# Guia de ferramentas e botões do Ichnos

Este guia explica cada ferramenta, menu, painel e botão do editor. O Ichnos é
100% offline: nada é enviado para a internet.

## Tela inicial (Welcome)

Ao abrir o Ichnos sem documento, a tela inicial oferece:

- **New SVG Document / Novo Documento SVG** — cria uma página em branco de 512 × 512.
- **Open SVG... / Abrir SVG...** — abre um arquivo `.svg` do computador.
- **Trace Image... / Vetorizar Imagem...** — carrega um PNG/JPG e abre o painel
  **Vectorize** para transformar a imagem em vetores.
- **Catalog & Training... / Catálogo e Treinamento...** — abre o catálogo
  gratuito com modelos prontos, exercícios de treino e estes guias (atalho **F1**
  também no menu **Help**).
- **Dica:** você pode arrastar e soltar qualquer `.svg`, `.png`, `.jpg`, `.jpeg`,
  `.bmp` ou `.webp` em qualquer lugar da janela.

## Barra de ferramentas (à esquerda)

Cada botão é uma ferramenta de desenho/edição. Passe o mouse para ver a dica e
o texto explicativo na barra de status.

- **Select / Selecionar (V)** — clique em um objeto para selecionar. Arraste o
  corpo para mover; arraste os 8 quadradinhos (cantos/bordas) para redimensionar;
  arraste o círculo acima para rotacionar (segure **Shift** para girar em passos
  de 15°). **Shift+clique** em um segundo objeto marca dois objetos para
  operações booleanas e agrupamento.
- **Hand / Mão (H)** — arraste para mover a visualização (pan). Segurar **Espaço**
  e arrastar funciona com qualquer ferramenta; o botão do meio do mouse também
  move a visualização.
- **Zoom (Z)** — clique para aproximar; **Alt+clique** ou botão direito para
  afastar. A roda do mouse dá zoom em qualquer ferramenta.
- **Rectangle / Retângulo (R)** — arraste para desenhar; segure **Shift** para
  fazer um quadrado.
- **Ellipse / Elipse (E)** — arraste para desenhar; segure **Shift** para fazer
  um círculo.
- **Polygon / Polígono (Y)** — arraste para desenhar um hexágono; **Shift**
  mantém regular.
- **Line / Linha (L)** — arraste para criar um segmento reto; **Shift** trava em
  ângulos de 45°.
- **Freehand / Mão livre (B)** — arraste para desenhar um traço à mão livre.
- **Pen / Caneta (P)** — clique para adicionar pontos de canto; clique e arraste
  para criar curvas Bézier. **Duplo clique** ou **Enter** finaliza o caminho;
  **Esc** cancela; clicar no primeiro ponto fecha o caminho.
- **Node Edit / Editar Nós (N)** — com um caminho selecionado, arraste os pontos
  de âncora e as alças Bézier. **Esc** cancela a alteração em andamento.
- **Text / Texto (T)** — clique no canvas e digite; o texto é inserido como
  contornos (curvas), sem depender de fontes depois. Também disponível em
  **Object → Insert Text (as Curves)...**.
- **Eyedropper / Conta-gotas (I)** — clique em qualquer cor do canvas para
  adotá-la como cor de preenchimento das próximas formas.
- **Zoom to Fit / Ajustar Zoom** (botão de cantos) — enquadra o documento
  inteiro (atalho **Ctrl+0**).
- **Toggle Dark/Light Theme / Alternar Tema** — alterna entre tema escuro e
  claro instantaneamente.

## Menus

### Arquivo (File)

- **New Document / Novo Documento (Ctrl+N)** — novo SVG em branco (pergunta se
  houver alterações não salvas).
- **Open SVG... / Abrir SVG... (Ctrl+O)** — abre um SVG do disco.
- **Trace Image... / Vetorizar Imagem... (Ctrl+T)** — abre uma imagem raster no
  painel de vetorização.
- **Save / Salvar (Ctrl+S)** — salva no arquivo atual (se não houver, abre
  "Salvar Como").
- **Save As... / Salvar Como... (Ctrl+Shift+S)** — salva em outro arquivo SVG.
- **Vectorize Folder... / Vetorizar Pasta...** — converte em lote todas as
  imagens PNG/JPG/BMP/WebP de uma pasta, gerando um `.svg` ao lado de cada uma,
  com relatório e cancelamento.
- **Export PNG... / Exportar PNG... (Ctrl+Shift+E)** — renderiza o documento e
  salva como imagem PNG.
- **Quit / Sair (Ctrl+Q)** — fecha o Ichnos (pergunta se houver alterações).

### Editar (Edit)

- **Undo / Desfazer (Ctrl+Z)** e **Redo / Refazer (Ctrl+Shift+Z; no Windows
  Ctrl+Y)** — histórico completo de edições.
- **Copy / Copiar (Ctrl+C)** e **Paste / Colar (Ctrl+V)** — copiam/colam objetos
  selecionados (grupos inteiros são preservados).
- **Duplicate / Duplicar (Ctrl+D)** — duplica o objeto selecionado com
  deslocamento.
- **Copy SVG (Ctrl+Shift+C)** — copia o documento inteiro como texto SVG.
- **Paste SVG (Ctrl+Shift+V)** — substitui o documento pelo SVG do clipboard.
- **Paste Image to Vectorize / Colar Imagem para Vetorizar (Ctrl+Shift+I)** —
  envia uma imagem da área de transferência direto ao painel **Vectorize**.
- **Delete Selected / Excluir Selecionado (Delete)** — remove o objeto
  selecionado (pode desfazer).
- **Command Palette... / Paleta de Comandos... (Ctrl+K)** — busca e executa
  qualquer comando digitando o nome (aceita correspondência aproximada).
- **Preferences... / Preferências... (Ctrl+,)** — ajustes de encaixe
  (Snap to grid / Snap to objects), tamanho da grade, tolerância de ímã, tema
  (Dark/Light) e idioma da interface (System default / English / Português BR —
  o idioma muda ao reiniciar).

### Exibir (View)

- **Zoom to Fit / Ajustar Zoom (Ctrl+0)** — enquadra o documento na tela.
- **Snap to Grid / Alinhar à Grade (Ctrl+G)** — encaixa desenho e arrasto na
  grade.
- **Snap to Objects / Alinhar a Objetos (Ctrl+Shift+G)** — ao arrastar um
  objeto, encaixa bordas e centro nos outros objetos e mostra guias inteligentes.
- **Toggle Dark/Light Theme / Alternar Tema** — troca o tema da interface.

### Objeto (Object)

As operações booleanas e de agrupamento usam **dois objetos**: clique no
primeiro para selecionar e **Shift+clique** no segundo (o status mostra "2
objects selected"). Eles usam as formas achatadas (retângulo, elipse, caminho).

- **Boolean Union / União** — junta os dois objetos em uma única forma.
- **Boolean Subtract / Subtrair** — recorta o segundo objeto (Shift+clique) do
  primeiro.
- **Boolean Intersect / Interseção** — mantém apenas a área onde os dois se
  sobrepõem.
- **Boolean Exclude (XOR) / Excluir** — mantém as partes cobertas por exatamente
  um dos objetos.
- **Align Center on Canvas / Centralizar na Página** — centraliza o objeto
  selecionado na página.
- **Mirror Horizontal / Espelhar Horizontal** e **Mirror Vertical / Espelhar
  Vertical** — invertem o objeto em torno do próprio centro.
- **Group Selected / Agrupar** — agrupa os dois objetos selecionados (repita para
  agrupar mais objetos).
- **Ungroup / Desagrupar** — dissolve o grupo selecionado mantendo a posição dos
  filhos.
- **Bring to Front / Trazer para Frente** e **Send to Back / Enviar para Trás** —
  mudam a ordem de desenho (quem fica por cima).
- **Insert Text (as Curves)... / Inserir Texto (como Curvas)...** — abre a caixa
  de texto e insere as letras como caminhos vetoriais.

### AI (opcional)

- **Manage Offline Models... / Gerenciar Modelos Offline...** — abre o
  gerenciador de modelos ONNX Runtime. Mostra o estado do tempo de execução
  (verificado fora da interface, sem travar a janela), o catálogo recomendado
  com tamanho/RAM/licença/URL, botões **Copy Download URL** e **Open Models
  Folder**, a lista de modelos `.onnx` instalados e **Import .onnx Model...**.
  O editor e o vetorizador funcionam 100% sem isso; os modelos só habilitam
  recursos extras de IA offline.

### Ajuda (Help)

- **Catalog & Training... / Catálogo e Treinamento... (F1)** — reabre este
  catálogo a qualquer momento: modelos gratuitos, exercícios de treino e guias.

## Painéis da direita (Inspector)

### Camadas (Layers)

- Mostra todos os objetos do documento, com os mais acima (desenhados por
  último) no topo da lista.
- Clique em uma linha para selecionar o objeto no canvas; **duplo clique** no
  nome renomeia (ou **F2** / menu de contexto **Rename...**).
- Ícone de **olho** mostra/oculta o objeto; ícone de **cadeado** bloqueia a
  seleção no canvas.
- **Botão direito** em uma linha abre: Rename..., Duplicate, Hide/Show,
  Lock/Unlock, Delete.

### Propriedades (Properties)

Mostra e edita o objeto selecionado (pode desfazer cada alteração):

- **Name** — nome da camada.
- **Fill** — tipo de preenchimento: Solid, None, Linear gradient ou Radial
  gradient; **Choose...** abre o seletor de cor com transparência (alpha).
- **Gradient** — para gradientes: botões **Start** e **End** escolhem as cores
  das pontas e o campo em graus define a direção (0° = esquerda para direita).
- **Stroke** — **Choose...** define a cor do contorno; **None** remove o
  contorno; **Stroke Width** define a espessura em px; **Line Cap** (Butt,
  Round, Square) e **Line Join** (Miter, Round, Bevel) controlam pontas e
  cantos.
- **Opacity / Fill Opacity / Stroke Opacity** — opacidade total, só do
  preenchimento e só do contorno (0 = transparente, 1 = opaco), com sliders.
- **Position X / Position Y** — posição da caixa delimitadora em unidades do
  documento.
- **Size W / Size H** — largura e altura; o botão **Link** (corrente) mantém a
  proporção ao redimensionar.
- **Rotation** — rotação em graus (sentido horário), com slider.
- Botões rápidos: **Duplicate**, **Delete**, **To Front**, **To Back**, **Center**.

### Vetorizar (Vectorize / Trace)

Transforma uma imagem raster (PNG/JPG/BMP/WebP) em SVG:

- **Pré-visualização antes/depois** — arraste a divisória para comparar original
  e resultado; a área de preview aceita arrastar e soltar imagens.
- **Mode**: *Color (Logo / Illustration)* para logos e ilustrações coloridas;
  *Monochrome (B&W)* para silhuetas/preto e branco; *Pixel Art / Sprite* para
  pixel art e spritesheets; *Centerline (Thin Strokes)* para desenhos de traço
  fino.
- **Preset**: Logo, Icon, Sprite ou Sketch — ajusta tolerâncias e remoção de
  ruído de acordo com o tipo de imagem.
- **Auto-detect colors** e **Colors** — detecta automaticamente ou limita o
  número de cores planas.
- **Ignore white background** — remove a camada branca do fundo (áreas brancas
  internas continuam).
- **Smoothness** — quanto os contornos podem se afastar do original (menor =
  mais fiel aos pixels; maior = curvas mais suaves).
- **Denoise** e **Despeckle** — suavizam ruído/artefatos de JPEG e removem
  manchas pequenas.
- **Auto threshold (Otsu)**, **Threshold** e **Invert B&W mask** — controle do
  corte preto/branco nos modos monocromáticos.
- **Scale2x (EPX) smoothing** — suaviza escadas de pixel art.
- **Separate shapes into objects** — emite um objeto por forma conectada
  (útil para ícones e sprites).
- **Fit page to content** — corta a página para a caixa do conteúdo traçado.
- **Métricas** — nós, cores, tamanho, IoU e SSIM do resultado.
- **Palette** — amostras de cada cor detectada. Clique com o botão direito (ou
  clique) para **Change colour...**, **Merge into...** ou **Hide this colour**;
  as mudanças atualizam o preview na hora.
- **Show difference (x4)** — mostra a diferença ampliada entre original e
  vetor.
- **Cancel** — interrompe o trabalho em andamento.
- **Apply to Editor / Aplicar no Editor** — substitui o documento atual pelo
  resultado vetorizado (agrupado por cor), podendo desfazer depois.

## Salvar, exportar e recuperação

- **Ctrl+S** salva o SVG editável; **File → Export PNG** (Ctrl+Shift+E) gera a
  imagem rasterizada.
- O Ichnos faz **autosave** a cada 30 segundos (arquivo ao lado do documento ou
  rascunho na pasta de dados do aplicativo) e oferece recuperação ao reabrir ou
  iniciar o app. Alterações não salvas sempre geram um aviso com **Save**,
  **Discard** e **Cancel**.

## Atalhos em resumo

- Ferramentas: **V** Selecionar, **H** Mão, **Z** Zoom, **R** Retângulo,
  **E** Elipse, **Y** Polígono, **L** Linha, **B** Mão livre, **P** Caneta,
  **N** Editar Nós, **T** Texto, **I** Conta-gotas.
- Arquivo: **Ctrl+N** novo, **Ctrl+O** abrir, **Ctrl+T** vetorizar imagem,
  **Ctrl+S** salvar, **Ctrl+Shift+S** salvar como, **Ctrl+Shift+E** exportar PNG,
  **Ctrl+Q** sair.
- Edição: **Ctrl+Z** desfazer, **Ctrl+Shift+Z** (ou **Ctrl+Y**) refazer,
  **Ctrl+C/V** copiar/colar, **Ctrl+D** duplicar, **Ctrl+K** paleta de comandos,
  **Ctrl+,** preferências, **Delete** excluir.
- Exibição: **Ctrl+0** ajustar zoom, **Ctrl+G** alinhar à grade,
  **Ctrl+Shift+G** alinhar a objetos, **F1** catálogo e treinamento.
- Canvas: **Espaço+arrastar** ou botão do meio move; roda do mouse dá zoom;
  **Shift** mantém quadrado/círculo/45°/15°.
