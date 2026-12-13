# Ichnos (*ἴχνος* — "rastro, traço, pegada")

**Ichnos** é um aplicativo desktop open source (GPL-3.0), **100% offline**, em C++20 e Qt 6, para **criar, editar e vetorizar SVG**, com GUI, CLI e servidor MCP para agentes de IA.

> *Vetorizar é traçar o rastro de uma imagem.*

---

## O que é e para quem é
- **Logos gerados por IA** (PNG/JPG com bordas borradas ou degradês) convertidos em SVG limpo, agrupado por cor e com detecção automática de primitivas (círculos, elipses e retângulos).
- **Desenvolvedores de jogos** com sprites e pixel art: detecção automática da grade real, fusão de retângulos com `shape-rendering="crispEdges"`, separação de spritesheets em quadros e Scale2x (EPX) opcional.
- **Agentes de IA** via servidor MCP (`ichnos-mcp`) com 23 ferramentas JSON-RPC 2.0 e `render_preview` em PNG.
- **Uso geral** como editor vetorial leve, gratuito, determinístico e sem telemetria ou acesso à rede.

## Benchmark (Comparativo de Desempenho — Release)
Executado em `./build/release/bench/ichnos_bench`:
- `logo_1024_mono` (1024×1024 P&B): **22.66 ms** | `nodes=1047` | `svg_bytes=13981`
- `logo_1024_color` (1024×1024 colorido): **68.41 ms** | `nodes=2083` | `colors=3` | `svg_bytes=28213`
- `sprite_64_pixelart` (64×64 pixel art): **0.064 ms** | `nodes=20` | `colors=2` | `svg_bytes=697`

---

## Instalação e Build

### Dependências (Ubuntu / Xubuntu)
```bash
sudo apt-get install cmake ninja-build g++ qt6-base-dev
```

### Compilar e Testar
```bash
cmake --preset asan-ubsan
cmake --build --preset asan-ubsan
ctest --preset asan-ubsan
```

### Empacotamento (`.deb` e `AppImage`)
```bash
cmake --preset release
cmake --build --preset release
cpack --config build/release/CPackConfig.cmake -G DEB
./packaging/build_appimage.sh
```

---

## Uso

### GUI (`ichnos-gui`)
```bash
./build/release/gui/ichnos-gui
```
- **Ferramentas:** Seleção (`V`), Retângulo (`R`), Elipse (`E`), Linha (`L`), Caneta (`P`), Edição de Nós (`N`), Conta-gotas (`I`).
- **Booleanas:** Clique no primeiro objeto, `Shift+Click` no segundo e use **Object → Boolean Union / Subtract / Intersect / Exclude**.
- **Vetorização ao vivo:** Arraste qualquer PNG/JPG para a janela ou use `Ctrl+T` para ajustar cores/suavização com preview comparativo antes/depois.
- **Paleta de Comandos:** `Ctrl+K`.

### CLI (`ichnos-cli`)
```bash
# Vetorização colorida com relatório JSON e SSIM
./build/release/cli/ichnos-cli trace logo.png -o logo.svg --mode color --preset logo --json

# Sprite / Pixel Art com detecção automática de grade
./build/release/cli/ichnos-cli trace sprite.png -o sprite.svg --mode sprite

# Spritesheet em lote (um SVG por quadro)
./build/release/cli/ichnos-cli trace sheet.png -o frame.svg --mode sprite --spritesheet

# Lote em diretório
./build/release/cli/ichnos-cli batch ./input_pngs -o ./output_svgs --mode color
```

### Servidor MCP (`ichnos-mcp`)
Veja a documentação completa das 23 ferramentas e schemas JSON em [docs/MCP.md](docs/MCP.md).

---

## Arquitetura
- `core/` (`ichnos-core`): Modelo de documento, caminhos Bézier, estilos, gradientes, transformações e `CommandHistory` (sem dependência de UI).
- `svg/` (`ichnos-svg`): Parser seguro (anti-XXE, remoção de `<script>`/`on*`/`foreignObject`/`href` externo), writer determinístico e I/O atômico + autosave.
- `geom/` (`ichnos-geom`): Ramer-Douglas-Peucker, ajuste de Bézier Schneider, detecção de primitivas e alinhamento de cantos.
- `trace/` (`ichnos-trace`): Vetorização P&B, colorida e Pixel Art / Spritesheets.
- `render/` (`ichnos-render`): Rasterização headless (`Qt6Gui`), PNG I/O e métrica SSIM.
- `ai/` (`ichnos-ai`): Módulo opcional de IA com carregamento dinâmico de ONNX Runtime e validação SHA-256 (desligado por padrão).
- `cli/` (`ichnos-cli`), `mcp/` (`ichnos-mcp`), `gui/` (`ichnos-gui`).

## Contribuição
Consulte [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) e [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md). Licença: **GPL-3.0**.
