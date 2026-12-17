# Prompt para gerar o conjunto de ícones do Ichnos

Gerar **um arquivo por ícone** (58 no total), mesmo estilo em todos. Inglês no
prompt porque modelos de imagem respondem melhor. Os ficheiros devem ser
nomeados exatamente como na tabela (o código liga cada `ToolIcon` ao ficheiro).

---

## Prompt-mestre (cole antes de cada lote, ou repita por ícone)

Design a single flat vector-style UI icon glyph for a professional vector
graphics editor (like Inkscape or Illustrator).

Style requirements (identical for every icon in the set):
- Canvas: 512×512 px, fully transparent background (PNG with alpha).
- Glyph occupies the central ~70% (≈360 px), optically centered, consistent
  12% padding on all sides.
- Grid: 24×24 design grid scaled up; stroke weight of ~28–32 px at 512 px
  (≈1.5–1.75 px at 24 px). Round caps and round joins everywhere.
- Stroke-only (outline) style, NO fills — except icons explicitly marked
  "filled" below — single uniform stroke color: pure white #FFFFFF
  (the app re-tints the glyph at runtime, so it must be one flat color with
  alpha anti-aliasing only).
- No background, no border, no drop shadow, no glow, no gradients (except
  the two gradients explicitly allowed), no texture, no perspective, no 3D,
  no text, no letters, no numbers.
- Pixel-crisp at 16 px: shapes must read cleanly at small sizes; avoid thin
  internal details.
- Output: PNG with transparent background, one glyph per file.

Subjects (file name → drawing):

select.png — classic mouse cursor arrow pointer, outline style
rect.png — rounded-corner rectangle outline
ellipse.png — ellipse outline
line.png — single straight diagonal line (bottom-left to top-right)
pen.png — fountain pen nib, vertical, with the slit and breather hole
node_edit.png — one on-curve anchor point (small square) with two off-curve handles and control lines (bezier editing)
eyedropper.png — eyedropper pipette at 45°
undo.png — curved arrow bending counter-clockwise
redo.png — curved arrow bending clockwise
trace.png — a field of square pixels dissolving into a smooth bezier curve (raster-to-vector)
zoom_fit.png — four corner brackets pointing outward (fit to canvas)
theme.png — circle split vertically, half-filled (filled): dark/light toggle
layers.png — three stacked diamond sheets (stack)
sliders.png — three horizontal slider rows with knobs
new_doc.png — blank page with folded top-right corner
folder.png — file folder outline
save.png — floppy disk (top-down silhouette, outline)
save_as.png — floppy disk with a small pencil in the corner
image.png — picture: mountains + sun inside a frame
export.png — tray with an upward arrow leaving it
quit.png — power symbol (circle with vertical line at top)
copy.png — two overlapping pages
paste.png — clipboard with a page on it
duplicate.png — two rounded rectangles offset diagonally
trash.png — trash can, outline, with lid
terminal.png — square with ">_" replaced by a chevron prompt and underscore, no text — draw a ">" chevron and a short dash
grid.png — 3×3 grid of small rounded squares
sparkles.png — magic wand with three four-point sparkles (AI)
union.png — two overlapping circles merged into one outer outline (boolean union)
subtract.png — square with a circle "bitten" out of the corner, outline
intersect.png — only the lens overlap of two circles, outlined
xor.png — two overlapping circles, only the non-overlap parts drawn (even-odd)
align_center.png — vertical dashed center line with two horizontal bars centered on it
mirror_h.png — triangle above a horizontal axis mirroring a triangle below (mirror across horizontal axis)
mirror_v.png — triangle left of a vertical axis mirroring a triangle right of it
group.png — dotted rectangle enclosing two shapes
ungroup.png — two shapes drifting apart out of a broken dotted rectangle
front.png — three stacked offset rectangles, top one raised, small up arrow
back.png — three stacked offset rectangles, bottom one lowered, small down arrow
text.png — capital letter T (as a pure geometric shape, not a font glyph)
hand.png — open hand (pan tool), palm facing viewer
zoom.png — magnifying glass with a plus inside
freehand.png — a single loose hand-drawn squiggle stroke
polygon.png — regular hexagon outline
tag.png — price tag outline with dot hole
bucket.png — tilted paint bucket pouring a droplet
stroke_pen.png — slim marker pen at 45° (stroke-color tool)
ruler.png — ruler at 45° with tick marks
droplet.png — single droplet outline
crosshair.png — crosshair reticle (circle + cross ticks)
expand.png — two diagonal arrows pointing to opposite corners (scale/expand)
rotate_arrow.png — circular refresh-like arrow around a center dot
palette.png — artist palette (kidney bean shape, outline) with three dabs
wave.png — smooth sine wave line
blur_dots.png — circle of dots that fade in size from large to small
speckle.png — scattered small dots (noise/grain)
contrast.png — circle half filled, half empty (filled)
columns.png — three vertical bars side by side

Negative constraints (never): text, letters, numbers, watermarks, borders,
backgrounds, gradients (except where explicitly marked "filled"), drop
shadows, 3D rendering, photorealism, multiple colors, brand logos,
tiny unreadable details.

Delivery: 58 transparent PNGs, 512×512, one per file, named exactly as listed.
Optionally also the same set as clean 24×24-optimized SVGs.

## Como usar

1. Gerar em lotes de 8–10 ícones (modelos tendem a derivar estilo em lotes
   grandes). Manter o prompt-mestre idêntico entre lotes.
2. Escolher sempre a variação mais "seca" (menos detalhe) — ícones pequenos
   precisam de silhueta forte.
3. Se algum ícone sair preenchido por engano, regerar com a linha:
   "outline only, stroke only, no fill" no fim do prompt.
4. Quando estiverem prontos, mandar na pasta `resources/icons/` com os nomes
   acima — a substituição no código (make_tool_icon) é rápida.

## Mapeamento ficheiro → ação no app

toolbar: select, node_edit, rect, ellipse, line, pen, freehand, polygon, text, hand, zoom | menu/toolbar: undo, redo, new_doc, folder, save, save_as, export, quit, trace, theme, layers, zoom_fit | edição: copy, paste, duplicate, trash, align_center, mirror_h, mirror_v, group, ungroup, front, back, union, subtract, intersect, xor | painéis: sliders, tag, bucket, stroke_pen, ruler, droplet, palette, wave, blur_dots, speckle, contrast, columns, expand, rotate_arrow, crosshair, grid, sparkles, terminal, image, eyedropper
