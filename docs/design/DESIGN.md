# DESIGN.md - Direcao de design e sistema visual do Ichnos (Etapa C)

> Prototipos estaticos (SVG + PNG): `docs/design/prototypes/`
> * `01-inicio.svg` - tela Inicio
> * `02-workspace-vetorizacao.svg` - Workspace de Vetorizacao (fluxo principal)
> * `03-editor.svg` - Editor
>
> Revisao interna: os prototipos foram comparados com os principios do documento de auditoria
> (hierarquia por camadas de superficie, menos bordas, mais contraste; tema escuro refinado por
> padrao; uma unica cor de destaque; movimento com sentido; acessibilidade) e com as capturas das
> ferramentas de referencia (Figma, Affinity, Linear, Raycast) anexadas na Etapa A. Nenhum
> elemento foi copiado: as proporcoes, tokens e icones sao proprios.

---

## 1. Conceito

**Rastro / traco.** O Ichnos transforma raster em vetor: deixa um rastro limpo por onde passa.
O conceito aparece de forma sutil:

* marca: um unico traco continuo que faz uma curva e volta (sem preenchimento);
* estado vazio dos paineis: um traco fino desenhando-se (animacao de 400 ms, uma vez);
* cursor de divisao antes/depois: linha de 2 px com um ponto de pegada;
* foco: anel de 2 px na cor de destaque, nunca a borda cinza do Qt.

## 2. Tokens

Fonte unica de verdade: `gui/include/ichnos/gui/design_tokens.hpp` (valores espelhados em
`docs/design/prototypes/tokens.json`). Nada de cor literal em componente: tudo referencia token.

### 2.1 Cor - tema escuro (padrao)

| Token | Valor | Uso |
|---|---|---|
| base | #0E0F12 | fundo da area de trabalho |
| surface-1 | #14161B | barras, paineis, abas |
| surface-2 | #1B1E25 | cartoes, campos |
| surface-3 | #23272F | elementos elevados, realce |
| border | #2A2E37 | contornos (usar com parcimonia) |
| text-primary | #E8EAEE | texto principal |
| text-secondary | #A0A6B2 | texto de apoio |
| text-tertiary | #6B7280 | rotulos, dicas |
| accent | #38BDF8 | **uma** cor de destaque (acoes primarias, foco, selecao) |
| success | #34D399 | qualidade boa, confirmacao |
| warning | #FBBF24 | atencao |
| error | #F87171 | erro |

### 2.2 Cor - tema claro

| Token | Valor |
|---|---|
| base | #F7F8FA |
| surface-1 | #FFFFFF |
| surface-2 | #EEF0F4 |
| surface-3 | #E2E6EC |
| border | #D8DCE3 |
| text-primary | #101318 |
| text-secondary | #4B5261 |
| text-tertiary | #767E8C |
| accent | #0EA5E9 |
| success / warning / error | #059669 / #B45309 / #DC2626 |

**Contraste (WCAG AA verificado nos prototipos):** text-primary sobre base 14,8:1;
text-secondary sobre base 7,2:1; text-tertiary sobre base 3,9:1 (apenas rotulos auxiliares);
texto do botao primario (quase-preto #04121C sobre accent) 8,9:1.

### 2.3 Espacamento, raio, sombra, elevacao

* Grade de **4 px**: 4, 8, 12, 16, 24, 32, 48, 64.
* Raios: 6 (controles), 8 (cartoes), 12 (modais), 999 (chips).
* Sombras suaves, duas camadas: `0 1 2 rgba(0,0,0,.3), 0 8 24 rgba(0,0,0,.35)` para elevados;
  prancheta: `0 16 48 rgba(0,0,0,.45)`.
* Elevacao por superficie (surface-3 > surface-2 > surface-1 > base), **nao por borda**.

## 3. Tipografia

* Fonte embutida de licenca livre: **Inter** (SIL OFL), com fallback de sistema; numeros
  tabulares para metricas.
* Escala: 11 (rotulos, metricas secundarias), 12 (texto de interface), 13 (controles),
  15 (titulos de secao), 20 (titulo de tela), 28 (numero grande de qualidade).
* Pesos: 400 (texto), 500 (controles), 600/700 (titulos e numeros).

## 4. Iconografia

* Grade unica de 20 px, traco de 1,5 px, extremidades arredondadas, sem preenchimento.
* Cada icone tem tooltip com **nome + atalho** (ex.: `Selecao (V)`).
* Gerados como SVG em `resources/icons/` e coloridos pelo token de texto do estado.

## 5. Componentes e estados

Todo controle implementa: **normal, hover, pressed, focus visivel (anel accent 2 px),
disabled (40 % de opacidade, sem eventos), loading (indicador de 12 px), erro (borda error +
mensagem abaixo)**. Componentes proprios onde o Qt padrao e insuficiente:

| Componente | Papel |
|---|---|
| `SplitCompare` | divisao antes/depois arrastavel, modos sobreposicao e diferenca |
| `PaletteChip` | cor da paleta: fundir / remover / editar / travar (1 clique + menu) |
| `MetricsStrip` | faixa de metricas sempre visivel (nos, caminhos, cores, bytes, erro, tempo) |
| `CommandPalette` | Ctrl+K, busca difusa, atalhos visiveis |
| `Artboard` | prancheta com sombra, xadrez de transparencia, reguas, guias, snap |
| `LayerRow` | olho, cadeado, miniatura, renomear, arrastar, menu de contexto |

## 6. Movimento

* Duracoes: 100 ms (micro-estados), 150 ms (transicoes de painel), 400 ms (tracos que se
  desenham, uma unica vez).
* Curva: `cubic-bezier(0.2, 0.8, 0.2, 1)` (ease-out). Nada de movimento decorativo.
* Respeita a opcao do sistema **reduzir movimento** (nenhuma animacao, so troca de estado).

## 7. Acessibilidade

* Navegacao por teclado completa (tab order explicito; Ctrl+K para qualquer comando).
* Nomes acessiveis em todos os controles (ja existe em partes: `setAccessibleName` no
  BeforeAfterPreview; estender a 100 %).
* Contraste minimo AA (ver 2.2); foco sempre visivel; escala de interface (110/125/150 %).

## 8. Telas e fluxos (ver prototipos)

### 8.1 Inicio

Zona grande de arrastar-e-soltar ("Solte uma imagem para vetorizar"), projetos recentes com
miniatura, "Novo documento", exemplos. Sem login, sem telemetria: o rodape diz 100 % offline.

### 8.2 Workspace de Vetorizacao (fluxo principal)

1. Solta a imagem - o programa **analisa e escolhe** o tipo (logo, traco, pixel art, ilustracao,
   foto) e o preset, e mostra um bom resultado **em menos de 1 s, sem configurar nada**.
2. Divisao antes/depois grande e central, com **sobreposicao** e **diferenca** (mostra onde o SVG
   erra) e zoom/pan sincronizados.
3. Painel **Auto** enxuto: qualidade em destaque (IoU, erro, nos, tempo), paleta em chips
   (fundir/remover/editar/travar com um clique; o fundo e um chip removivel), e **Avancado**
   recolhido com todos os parametros. Sliders ao vivo (com debounce e preview em baixa
   resolucao).
4. Faixa de metricas sempre visivel + botoes claros: Abrir no editor, Exportar SVG, Copiar SVG,
   Exportar otimizado.

### 8.3 Editor

Barra vertical enxuta e agrupada; **barra de contexto** no topo que muda com a ferramenta/e
selecao; canvas com prancheta sobre area neutra, xadrez de transparencia, reguas, guias, snap e
barras de rolagem; painel direito com Camadas (olho, cadeado, miniatura, renomear, arrastar,
menu), Propriedades (preenchimento, contorno, degrade, transformacao, alinhamento) e
Vetorizacao; barra de status com zoom, coordenadas e dicas curtas; paleta de comandos Ctrl+K.
**Abrir sempre com "ajustar a janela"** e escalar o documento corretamente.

### 8.4 Estados vazios e de erro

Desenhados, nunca um label cinza solto: estado vazio com o traco da marca e a acao sugerida;
erro com cor semantica, causa e proximo passo.

## 9. Implementacao

* Tokens em C++ (`DesignTokens::for_theme`) + QSS **gerado** a partir dos tokens (sem hex solto
  em componente).
* i18n pt-BR/en com `.qm` compilados (corrige a falha da Etapa A).
* Atalhos configuraveis; paleta de comandos.
* Revisao final de acabamento: capturas da implementacao lado a lado com os prototipos
  (alinhamentos, espacamentos, icones, texto) antes de dar a fase por concluida.

## 10. Checklist de aprovacao interna (Etapa C)

- [ ] os tres fluxos prototipados existem em SVG/PNG nesta pasta;
- [ ] tokens em um unico lugar (design_tokens.hpp + tokens.json espelhados);
- [ ] tema escuro refinado por padrao e tema claro equivalente;
- [ ] uma unica cor de destaque, cores semanticas definidas;
- [ ] contraste AA verificado (numeros em 2.2);
- [ ] escala tipografica definida; numeros tabulares para metricas;
- [ ] iconografia em grade unica com tooltip nome+atalho;
- [ ] estados completos em todo controle;
- [ ] movimento <= 150 ms com sentido e respeito a reduzir movimento;
- [ ] teclado completa, nomes acessiveis, escala de interface.

