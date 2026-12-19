# Design — Animação + exportação GIF ("modo animação")

Data: 2026-12-19
Status: abordagem aprovada em conversa (rota GIF primeiro, MP4 depois);
aguardando revisão do builder antes do plano de implementação.

## Intent e por quê

O usuário quer que o Ichnos consiga **criar animações** (ex.: a animação de um
produto a partir do logo/illustration vetorizado) e **exportar algo enviável
para outra pessoa** (GIF, na v1; MP4 numa v2), usando o programa pelas duas
frentes existentes:

1. **Ele mesmo, pela GUI** — montar a animação de forma simples e ver o preview.
2. **Agentes de IA via MCP** — o agente vetoriza a imagem do produto, aplica a
   animação e pede o export do GIF, sem GUI.

Restas inegociáveis ditas pelo usuário: o programa tem de **continuar leve e
100% offline**. A animação é uma feature nova de ponta a ponta (não existe
nenhum conceito de tempo no código hoje — ver grounding abaixo).

## Goals

- Modelo de animação determinístico no `core` (trilhas por objeto, função pura
  do tempo `t` → estado), reaproveitado por GUI, CLI e MCP.
- Ler/escrever animação em SVG via **SMIL** (`<animate>`, `<animateTransform>`):
  o `.svg` animado funciona no navegador de graça e faz round-trip.
- Renderização em tempo `t` no `render/` (hoje só renderiza quadro estático).
- **Exportação GIF** (GIF89a, loop infinito por omissão) — arquivo que abre em
  WhatsApp, e-mail e navegador.
- Ferramentas MCP para os agentes criarem e exportarem animações.
- CLI: `ichnos-cli animate produto.svg -o produto.gif`.
- GUI: painel de animação simples — play/preview no canvas, keyframes por
  preset (fade in, entrar deslizando, girar, pulsar) no objeto selecionado,
  exportar GIF com progresso não-bloqueante.

## Non-goals (v1)

- **MP4/H.264** — fica para v2 (a fundação é idêntica; ver "Approaches").
- **Timeline multicamada completa** (estilo editor de vídeo) — fase futura; a
  authoring pesada é dos agentes via MCP.
- **Path morphing e animação de cor** — só transform (posição/rotação/escala)
  e opacidade na v1.
- Áudio, Lottie, animação por eventos (`begin="click"`), WebP/AVIF.

## Anti-goals

- Nada de rede (render/encode em cloud, fontes/imagens remotas).
- Nada de dependência pesada (não vendorizar ffmpeg; o exportador tem de caber
  no orçamento de "leve" do projeto).
- Não quebrar o determinismo byte-a-byte (export duas vezes = bytes idênticos).
- Não quebrar documentos estáticos existentes: SVGs sem animação têm de parsear,
  salvar e renderizar exatamente como hoje (tests atuais verdes sem mexer neles).
- Não abrir vetor de ataque novo no parser: SMIL de terceiros é input não confiável.

## Constraints

- C++20, Qt 6 (≥ 6.4), GPL-3.0; compilar com `-Werror` e passar ASan/UBSan/TSan.
- Licença do encoder: **giflib é MIT** — compatível com GPL-3.0, vendorizar em
  `third_party/giflib/` (código-fonte no repositório, sem download em build
  time — o projeto não tem rede nem em build) e registrar em
  `THIRD_PARTY_LICENSES.md`.
- Dependências apontam para dentro: modelo de animação fica no `core` (sem Qt),
  encode no `render/` (que já é headless Qt6Gui). **Grafo de módulos inalterado.**
- Memória constante no export: renderizar quadro → quantizar → escrever, em
  streaming; nunca segurar todos os quadros em RAM.
- Hardening: limites de duração/fps/quadros/dimensões de saída; `<animate>` de
  SVG importado só pode animar atributos numéricos/de estilo conhecidos —
  `attributeName="href"` (e variantes com xlink) é rejeitado com warning
  (vetor conhecido de ataque SVG), atributos `href`/`xlink:href` em elementos de
  animação são stripados, `begin` só é aceito em forma temporal determinística.
- i18n: strings novas em `resources/i18n/*.ts` (en + pt-BR).

## Approaches (o que foi considerado)

| Rota | O que dá | Prós | Contras | Situação |
|---|---|---|---|---|
| 1. GIF primeiro | `produto.gif` universal | giflib minúsculo (MIT), zero risco de empacotamento, determinismo fácil, ponta-a-ponta rápido | 256 cores (ok p/ arte vetorial chapada), arquivos maiores | **Escolhida (v1)** |
| 2. MP4 (MJPEG) | `.mp4` sem dep pesada | muxer à mão, zero deps | mais código próprio, arquivos maiores que H.264 | v2 candidata |
| 3. MP4 (H.264/openh264) | menor arquivo | BSD, ~3 MB | dep nativa nova por SO, fere "leve" | descartada por ora |

O usuário aprovou a rota 1 ("Avança"). A fundação (modelo, SMIL, render em `t`)
é compartimentada de forma que as rotas 2/3 entrem depois só como encoder novo.

## O que existe hoje (grounding)

- `core/.../object.hpp`: `SceneObject` tem `transform`, `style`, geometria —
  nada de tempo. `Document` é armazenamento flat por `ObjectId`.
- `render/.../render.hpp`: `render_document(doc, w, h, bg)` → um `ImageBuffer`
  estático; `render_to_painter` desenha num `QPainter` em coordenadas de doc.
- `svg/src/svg_parser.cpp`: parser defensivo (strip de `script`/`foreignObject`,
  limites de nós/profundidade); elementos `<animate>*` hoje são desconhecidos.
- `svg/src/svg_writer.cpp`: `write_object` recursivo, saída determinística.
- `mcp/.../mcp_server.hpp`: 23 tools, `dispatch_tool` por nome, sandbox
  opcional `ICHNOS_MCP_ROOT`; `export_svg` devolve `{path, …}`; `render_preview`
  devolve base64 PNG.
- `cli/src/main.cpp`: subcomandos `trace`, `batch`, `validate`, `render`.
- `gui/src/`: `canvas_widget.cpp` (paint estático + overlays), `trace_panel.cpp`
  (painel de vetorização com progresso não-bloqueante — precedente de UX),
  `panels.cpp`, `main_window.cpp`.
- `tests/unit`, `tests/gui_shots` (offscreen), testes MCP de protocolo,
  `bench/` com gates de performance no CI.

## Design

### Fase A — Modelo de animação no `core` (sem Qt)

- Novo `core/include/ichnos/core/animation.hpp`:
  - `enum class AnimatedProperty { PositionX, PositionY, Rotation, ScaleX,
    ScaleY, Opacity }` (valores escalares — evita interpolar matrizes/cores na
    v1 e mantém o SMIL mapeável 1:1).
  - `struct Keyframe { double time; double value; Easing easing; }` com
    `enum class Easing { Linear, EaseIn, EaseOut, EaseInOut }` (curvas cúbicas
    fixas; constantes exatas ficam para o builder, testadas).
  - `struct AnimationTrack { AnimatedProperty property; std::vector<Keyframe>
    keyframes; }` (keyframes ordenados por tempo; validação: ≥ 2 keyframes,
    tempos finitos em ordem).
  - `struct ObjectAnimation { std::vector<AnimationTrack> tracks; }` guardado
    **por `SceneObject`** (novo campo `std::optional<ObjectAnimation>` —
    documentos existentes continuam com `nullopt`, custo zero).
  - `Document`: metadados de animação — `animation_duration` (s) e
    `animation_fps` (default 24, clamp 1–30), com defaults seguros.
  - **Avaliação é função pura**: `AnimatedState eval_state(const SceneObject&,
    double t)` devolve `{dx, dy, rotation_deg, scale_x, scale_y, opacity}` —
    fora do intervalo das keyframes, o comportamento (hold no primeiro/último
    valor vs. freeze) é decisão do builder, mas precisa de constante única e
    teste que fixe a escolha.
  - Transform final do objeto = `transform` estático ⊕ estado animado (ordem:
    animação por cima, em torno do centro do objeto — fixar em teste).
  - **Presets compartilhados** (`core/animation_presets.hpp`): `fade_in`,
    `slide_in` (de fora da borda, direção parametrizável), `rotate` (360°),
    `pulse` (escala 1→1.1→1). GUI e MCP usam os mesmos builders (padrão já
    usado por `build_component_path` no MCP).
- Undo/redo: edições de animação passam pelo `CommandHistory` (novos commands
  add/remove/set keyframes), como todo resto do editor.

### Fase B — SMIL no `svg/`

- **Writer**: para cada objeto com animação, emite filhos `<animate>` (opacity:
  `attributeName="opacity"`) e `<animateTransform>` (transform: `type="translate|
  rotate|scale"`, `additive="sum"`), com `keyTimes`/`values` separados por `;`,
  `calcMode="spline"` + `keySplines` para easings não-lineares, `dur`/`fill`
  derivados da trilha, `repeatCount="indefinite"` quando a duração do doc pede
  loop. Formatação numérica usa o mesmo formatador determinístico do writer
  atual (bytes idênticos para a mesma entrada).
- **Parser**: aceitar `<animate>`, `<animateTransform>`, `<set>` dentro de
  elementos de forma conhecidos; mapear `values`+`keyTimes` → keyframes;
  `calcMode="spline"` → easing mais próximo (ou Linear se irreconhecível).
  Segurança (ver Constraints): whitelist de `attributeName`, strip de `href*`,
  rejeição de `begin` não-temporal, limites (nº de keyframes por trilha).
  Elementos de animação desconhecidos/ inválidos → strip + warning (padrão do
  parser atual, nunca erro duro).
- Round-trip: SVG animado importado → salvo → bytes idênticos (teste de
  regressão determinística, como os já existentes).

### Fase C — Render em tempo `t` + encoder GIF + CLI

- `render/`: novo `render_document_at_time(doc, t, w, h, bg)` — mesma pipeline
  de `render_document`, mas cada objeto é desenhado com o estado avaliado em
  `t` (via `render_to_painter` estendido com overload de tempo; o caminho
  estático atual fica intocado).
- **Encoder GIF**: vendorizar giflib (subconjunto de escrita: `dgif_lib.c`,
  `egif_lib.c`, `gif_alloc.c`, `gif_err.c` + headers) em `third_party/giflib/`
  com alvo CMake estático `ichnos_giflib` (C, compila limpa com as flags do
  projeto via `target_compile_options` isolation). Novo
  `render/include/ichnos/render/gif_encoder.hpp`:
  `encode_gif(path, frame_source, settings)` com streaming quadro-a-quadro
  (callback/lazy source — o encoder pede o quadro `i`, o render gera), loop
  NETSCAPE infinito por omissão, paleta **local por quadro** (robusta a
  mudanças de cor; determinística porque os quadros são determinísticos).
  Composição sobre fundo: default branco, opção `--background` (cor ou
  `transparent` → transparência GIF de 1 bit para pixels totalmente
  transparentes).
- Novos `render` de configuração: `AnimationExportSettings { fps, duration,
  width, height, background, loop }` com validação e limites
  (duração máx. 60 s, quadros máx. 1800, dimensão máx. de saída 2048 px —
  valores finais podem ser ajustados pelo builder, mas precisam de constante
  nomeada + teste de limite).
- **CLI**: `ichnos-cli animate <input.svg> -o <out.gif> [--fps N] [--duration S]
  [--width/--height N] [--background COR|transparent] [--no-loop] [--json]`
  — relatório JSON com `{frames, duration, bytes, elapsed_ms}` (padrão
  `--json` do trace). Progresso cooperativo com cancelamento (padrão do trace).

### Fase D — Ferramentas MCP (agentes)

- Novas tools (mesmo estilo de handler/schemas existentes; atualizar
  `docs/MCP.md` e a contagem no README):
  - `add_animation` — `object_id` + `preset` (`fade_in|slide_in|rotate|pulse`)
    ou keyframes explícitos; cria/substitui a animação do objeto.
  - `set_animation` — editar trilha/keyframes existente (add/remove/set).
  - `remove_animation` — limpar animação do objeto.
  - `get_animation` — estado atual (trilhas, duração, fps) para o agente
    inspecionar.
  - `export_animation` — `{path?, fps?, duration?, width?, height?,
    background?}` → grava o GIF no caminho sandboxado (`ICHNOS_MCP_ROOT`) e
    devolve `{path, frames, duration_s, bytes}` (convenção do `export_svg`;
    sem base64 — GIF pode ser grande).
- Fluxo e2e de agente (teste de protocolo): `new_document`/`trace_image` →
  `add_animation` → `export_animation` → validar bytes do GIF.

### Fase E — GUI (painel de animação)

- Novo painel "Animação" (dock lateral, irmão do `trace_panel`):
  - Lista de animações do documento (objeto + preset/trilhas).
  - Seleção de objeto → botões de preset (Fade in, Slide in, Rotate, Pulse),
    campos de duração/fps, adicionar/remover keyframes (tempo + valor).
  - **Play/Stop**: `QTimer` a `animation_fps` (clamp 30) avançando `t`; o
    canvas pinta via `render_to_painter` com tempo (mesma avaliação das fases
    A/C — um único caminho de código). Scrub de tempo (slider) para inspeção.
  - **Exportar GIF…**: diálogo com fps/duração/escala/fundo, progresso
    não-bloqueante + cancelamento (mesmo padrão do trace em background),
    arquivo salvo atomicamente (padrão `file_io` atual).
- `CanvasWidget`: estado `playback_time_` opcional; `paintEvent` usa o overload
  com tempo quando setado (static path inalterado quando vazio).
- Autosave/crash recovery: a animação vive dentro do SVG → vem de graça no
  `.ichnos-autosave.svg` existente (sem trabalho extra).
- i18n das strings novas (en/pt-BR) + icones no design system existente
  (`icons.cpp`, painter-rendered, sem assets novos).

### Fase F — Docs, catálogo e gates

- README (seção nova + contagem de tools MCP), `docs/MCP.md`,
  `THIRD_PARTY_LICENSES.md` (giflib MIT), novo **ADR 0013** (modelo de
  animação + escolha do encoder GIF-first, no formato dos ADRs existentes).
- Catálogo: 1 template de exemplo "produto animado" (CC0) em
  `resources/catalog/templates/` + menção no guia.
- Gates de CI no espírito do projeto (métricas, não adjetivos):
  - Determinismo: export 2× → bytes idênticos (teste automatizado).
  - Performance: 512×512, 24 fps, 5 s (120 quadros) export em < 5 s (Release,
    máquina de referência do bench existente); memória constante (pico não
    cresce com duração).
  - Regressão: todos os testes atuais verdes sem modificação (exceto contagens
    de tools MCP, se testadas).

## Decisões já tomadas (não revisitar)

- Rota **GIF primeiro**, MP4 depois (usuário aprovou).
- GUI v1 = painel simples + playback + presets; timeline completa fica futura.
- Encoder = giflib vendorizado (MIT), stream de quadros, paleta local por
  quadro, fundo default branco.
- Animação por objeto no `SceneObject`; avaliação = função pura de `t`.
- SMIL como formato de interchange (não CSS animation — SMIL mapeia 1:1 para
  keyframes escalares e é mais simples de manter determinístico).

## Deixado para o builder (decisões de implementação)

- Constantes exatas das curvas de easing e dos presets (com teste por
  amostragem).
- Comportamento fora do intervalo de keyframes (hold vs. freeze) — escolher um,
  documentar no ADR, fixar em teste.
- Mecânica fina do vendoring do giflib (quais arquivos, alvo CMake, flags).
- Detalhes de schema JSON das tools novas (seguindo o padrão existente).
- Otimização do paint durante playback (repintar doc todo por tick é aceitável
  na v1 para documentos pequenos; LOD/cache só se o bench exigir).
- Nomes finais das chaves i18n e placement fino do dock na janela.

## Tamanho do trabalho

Projeto grande, entregue em 6 fases independentes (A→F), cada uma com build
limpo, testes verdes e critério mensurável — no formato de `docs/PLAN.md`.
Fases A–C já entregam valor ponta-a-ponta via CLI; D libera os agentes;
E completa a experiência humana; F fecha docs/packaging.