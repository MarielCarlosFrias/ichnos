# How to create a figure from scratch

In this tutorial you will draw a **rocket poster** using Ichnos' basic tools.
The finished result is in `../training/06_figura_completa.svg` — open it later
to compare.

Estimated time: 10 to 15 minutes. Everything works offline.

## 1. Create the document

1. Open Ichnos and click **New SVG Document** (or **Ctrl+N**).
2. The page starts at **512 × 512** units. The size is shown in the status bar
   and in the **Properties** panel.

## 2. Space background

1. Pick **Rectangle (R)** and drag a rectangle covering the whole page (or draw
   any rectangle and adjust it in **Properties**: **Position X = 0**, **Position
   Y = 0**, **Size W = 512**, **Size H = 512**).
2. In **Properties → Fill**, click **Choose...** and pick a very dark blue, such
   as `#0f172a`. Under **Stroke**, click **None**.
3. Still under **Fill**, switch the type to **Linear gradient**, choose
   **Start** `#0f172a`, **End** `#1e3a8a`, and set the angle to **90°** (top to
   bottom).
4. In the **Layers** tab, double-click the name and rename it to `fundo`.

> Tip: **Bring to Front / Send to Back** (Object menu) controls drawing order if
> the background covers your other shapes.

## 3. Stars

1. Select **Ellipse (E)** and hold **Shift** to draw a small circle (about 14 px
   across).
2. In **Properties**, use **Fill** light yellow (`#fde68a`) and **Stroke**
   **None**.
3. Press **Ctrl+D** (**Duplicate**) several times and drag each star to a
   different spot in the sky. Resize them with the selection handles or the
   **Size W/H** fields.
4. Optional: for a five-pointed star, pick **Pen (P)** and click 10 points
   alternating tip and valley; click the first point to close it and fill with
   `#fde68a`.

## 4. Rocket flame

1. With **Ellipse (E)**, draw a tall ellipse at the bottom center (about
   **Position X = 208**, **Y = 360**, **W = 96**, **H = 132**).
2. Fill it orange `#f97316`; set **Stroke** to **None**.
3. Draw a smaller ellipse inside (**W = 52**, **H = 78**, centered on the first)
   and fill it yellow `#fde047`.

The flame is ready and should stay **behind** the rocket body — because the body
is drawn next, it naturally covers the top of the flame.

## 5. Fins with the Pen

1. Choose **Pen (P)** and click three points to form a triangle on the left side
   of the rocket: `(204, 304)`, `(144, 384)` and `(204, 358)`.
2. Click the first point (or double-click / press **Enter**) to close the path.
3. In **Properties**: **Fill** blue `#0284c7`, **Stroke** **None**. Rename the
   layer to `aleta_esquerda`.
4. Select it with **Select (V)** and press **Ctrl+D** to duplicate.
5. With the copy selected, use **Object → Mirror Horizontal**. Drag the mirrored
   fin to the right side of the body (smart guides help alignment; toggle object
   snapping with **Ctrl+Shift+G**).

## 6. Rocket body

1. Choose **Ellipse (E)** and draw a tall, centered ellipse: **Position X ≈
   200**, **Y ≈ 70**, **W ≈ 112**, **H ≈ 310**.
2. **Fill** red `#e11d48`; **Stroke** **None**.
3. Rename the layer to `corpo`. (The reference file uses a pointed path drawn
   with **Pen (P)**; the ellipse gives a rounded nose — both work.)

## 7. Stripe and window

1. **Rectangle (R)**: draw a horizontal stripe across the body, about **W =
   112**, **H = 28**, at **Position Y ≈ 286**. **Fill** white `#f8fafc`,
   **Stroke** **None**. Adjust **Position X** to line it up with the body.
2. **Ellipse (E)** with **Shift**: draw a white circle `#f8fafc` near the top of
   the body (**W = 80**, **H = 80**, **Position X ≈ 216**, **Y ≈ 160**).
3. On top, draw a smaller light-blue circle `#38bdf8` (**W = 56**, **H = 56**,
   same center) — the window glass.
4. Optional: a small `#e0f2fe` circle at the glass' upper-left corner becomes a
   highlight.

## 8. Organize and group

1. In the **Layers** tab, rename every part (`fundo`, `estrelas`, `chama`,
   `aleta_esquerda`, `aleta_direita`, `corpo`, `faixa`, `janela`).
2. To group: select one part, **Shift+click** another, then **Object → Group
   Selected**. Repeat to group the rest of the rocket.
3. Drag the group: everything moves together. Use **Object → Ungroup** to split
   it again.
4. Try **Object → Bring to Front / Send to Back** and **Align Center on
   Canvas**. Try **Ctrl+Z** (undo) and **Ctrl+Shift+Z** (redo).
5. Use **Ctrl+0** to fit the page and **Ctrl+G** to test grid snapping.

## 9. Text as curves (optional)

1. Choose **Object → Insert Text (as Curves)...** (or the **Text (T)** tool and
   click the canvas).
2. Type, for example, `ICHNOS`. The text is inserted as outlined curves — it
   does not depend on fonts installed on another computer.
3. Fill it `#fde68a`, resize it and place it under the rocket.

## 10. Save and export

1. **Ctrl+S** (or **File → Save**) writes the editable SVG.
2. **File → Export PNG** (**Ctrl+Shift+E**) renders a PNG image of the document.
3. Open `../training/06_figura_completa.svg` in Ichnos and compare it with your
   drawing. The reference file has 20 objects, 28 nodes and a gradient
   background.

## Next steps

- **Trace an image:** open `../training/05_rastreio.png` (or drag it into the
  window), choose **Color** mode, **Logo** preset and click **Apply to Editor**.
  Compare with `../training/05_rastreio_resultado.svg`.
- **Practice shapes and booleans:** open `../training/01_formas_basicas.svg`,
  `../training/03_booleanas_e_grupos.svg` and `../training/04_texto_e_cores.svg`.
- **Edit a ready-made template:** open a file from `../templates/` and
  customize colors, shapes and layer names.
