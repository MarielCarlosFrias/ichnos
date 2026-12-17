# Design — Preferences no menu superior + snap entre objetos (smart guides)

Data: 2026-12-17
Status: aprovado em conversa ("siga"); implementação em seguida.

## Intent e por quê

O usuário (editor vetorial Ichnos, app desktop Qt) quer:
1. Uma aba de **Preferences** no menu superior — hoje não existe nenhuma tela de
   preferências; as opções existentes (tema, snap à grelha) são espalhadas pelo
   menu View e não persistem entre sessões.
2. **Snap entre objetos**: ao arrastar um objeto, ele deve grudar no alinhamento
   (mesma linha) com outros objetos do documento, com feedback visual — mesmo
   comportamento de "smart guides" do Illustrator/Figma. Hoje só existe snap à
   grelha, opt-in via View → Snap to Grid.

## Decisões (perguntadas ao usuário)

- **Onde fica**: item "Preferences…" no menu de cima (Edit → Preferences…,
  Ctrl+,). Não é uma aba no Inspector.
- **Conteúdo**: snap à grelha + tamanho da grelha; snap a objetos + tolerância;
  tema claro/escuro; idioma (Sistema / English / Português (BR)).
- **Snap entre objetos**: magnético **com linhas-guia** (smart guides), não um
  snap silencioso e não só alinhamento centro-centro.
- Defaults: snap a objetos **ligado** por omissão; tolerância 6 px de tela;
  grelha 16 unidades de documento; idioma = Sistema por omissão; tema = Escuro
  (como hoje).

## O que existe hoje (grounding)

- Menus em `gui/src/main_window.cpp` (`setup_ui`): File / Edit / View / AI /
  Object. Snap à grelha: View → "Snap to &Grid" (Ctrl+G, checkable) ligado a
  `CanvasWidget::set_snap_to_grid` (`canvas_widget.cpp`).
- `CanvasWidget` já tem: `snap_threshold_doc()` (6 px de tela → unidades de
  documento), `maybe_snap()` (pontos, só grelha) e `snap_move_delta()` (arraste
  de objeto: alinha bbox do objeto às **linhas da grelha**, menor correção por
  eixo). Chamado em `mouseMoveEvent` no ramo `moving_object_`.
- Sem `QSettings` em lugar nenhum; idioma vem de `QLocale::system()` no
  `main.cpp` via `QTranslator` (`resources/i18n/ichnos_en.ts`,
  `ichnos_pt_BR.ts`, compilados via lrelease no CMake).
- `Document::object_bounds(id)` dá a bbox transformada de qualquer objeto;
  objetos top-level ficam em `root_id()` → `GroupGeometry.children`; cada
  `SceneObject` tem `visible`.
- Overlays de seleção são desenhados em `paintEvent` (dashed, cor de acento).

## Design

### 1. Settings e Preferences

- Novo `ichnos::gui::Settings` (ou acesso direto a `QSettings` com chaves
  versionadas): org/app = "Ichnos" (já definidos em `main.cpp`).
  Chaves: `snap/gridEnabled` (bool, default false — mantém o comportamento
  atual), `snap/gridSize` (double, default 16), `snap/objectsEnabled` (bool,
  default true), `snap/objectTolerancePx` (int, default 6),
  `ui/theme` ("dark"|"light"), `ui/language` ("system"|"en"|"pt_BR").
- `PreferencesDialog` (novo `gui/preferences_dialog.cpp`): grupo "Snap"
  (checkbox grelha + spin de tamanho; checkbox objetos + spin de tolerância em
  px), grupo "Appearance" (combo Tema), grupo "Language" (combo + aviso
  "Applies on restart"). Botão único "Close"; **aplica e persiste na hora**
  (tema via `apply_theme`, snap/grid via setters no canvas + sincronia do
  toggle do menu View). Language só persiste (troca em runtime quebraria os
  textos já construídos).
- Edit menu ganha "Preferences…" (Ctrl+,). O toggle View → Snap to Grid passa a
  refletir a preferência persistida.
- Erros de leitura/escrita do QSettings: ignorados silenciosamente com default
  (padrão Qt), sem diálogo de erro.

### 2. Snap entre objetos (smart guides)

- Novo membro em `CanvasWidget`: `snap_objects_enabled_` (default true, lido
  de QSettings), mais `set_snap_objects(bool)`.
- Durante `moving_object_` (só arrastar, não resize/rotação — escopo), além da
  grelha: montar linhas-alvo a partir de **todos os objetos visíveis exceto o
  arrastado** (recursivo por grupos? — não: só top-level e grupos inteiros,
  bbox transformada via `object_bounds`, igual ao resto do canvas):
  - verticais: left, centerX, right de cada alvo
  - horizontais: top, centerY, bottom de cada alvo
- Para o objeto arrastado: as mesmas 3 linhas por eixo. Escolhe o par
  (linha do objeto × linha-alvo) com menor |correção| ≤ tolerância (6 px de
  tela → unidades de documento, mesma conta de `snap_threshold_doc`). Se achar
  snap de objeto, ele **vence** a grelha naquele eixo; senão cai na grelha.
- Guias: enquanto arrasta com snap ativo, pinta linhas tracejadas de acento
  (vertical/horizontal) nas posições alinhadas, de ponta a ponta do canvas,
  por cima do overlay de seleção; some no `mouseReleaseEvent`.
- Canvas ganha `snapGuides_` (2 pontos opcionais) preenchidos durante o snap e
  limpos na soltura/fim do gesto.

### 3. i18n

- Novas strings em `tr()` com contexto próprio; adicionar as entradas novas em
  `resources/i18n/ichnos_en.ts` e `ichnos_pt_BR.ts` (traduções pt incluídas),
  regenerar `.qm` no build (já automatizado).
- `main.cpp`: se `ui/language != "system"`, usar esse locale em vez de
  `QLocale::system()`. Troca só no próximo arranque (label no diálogo avisa).

### 4. Testes

- `test_gui.cpp`: novo caso — ligar/desligar `snap_to_grid` persiste/lê do
  QSettings (com QSettings apontado para diretório temporário); snap entre
  objetos: simular `set_snap_objects(true)` + `snap_move_delta` equivalente —
  a lógica do snap de objetos vive numa função pura estática testável
  (`compute_object_snap(bounds, targets, threshold)`), testada sem GUI:
  alinha borda-esquerda→centro-X, prioriza menor correção, respeita
  tolerância, ignora quando desligado.
- Guias visuais: verificados manualmente (harness offscreen) + assert de que
  `snap_guides()` fica vazio após mouseRelease.

### Fora de escopo

- Snap durante resize/rotação/caneta; encaixe à página/margens; guias
  "distância igual" (espaçamento equidistante); troca de idioma em runtime.
