# Ichnos tools and buttons guide

This guide explains every tool, menu, panel and button in the editor. Ichnos
is 100% offline: nothing is uploaded anywhere.

## Welcome screen

When Ichnos opens with no document, the start screen offers:

- **New SVG Document** — creates a blank 512 × 512 page.
- **Open SVG...** — opens an `.svg` file from disk.
- **Trace Image...** — loads a PNG/JPG and opens the **Vectorize** panel to turn
  it into vectors.
- **Catalog & Training...** — opens the free catalog with ready-to-use
  templates, starter exercises and these guides (also on **Help**, shortcut
  **F1**).
- **Tip:** drag and drop any `.svg`, `.png`, `.jpg`, `.jpeg`, `.bmp` or `.webp`
  file anywhere in the window.

## Toolbar (left side)

Each button selects a drawing/editing tool. Hover for a tooltip; the status bar
explains the active tool.

- **Select (V)** — click an object to select it. Drag the body to move, drag the
  8 square handles (corners/edges) to resize, drag the top circle to rotate
  (**Shift** snaps rotation to 15° steps). **Shift+click** a second object to
  mark two objects for booleans and grouping.
- **Hand (H)** — drag to pan the view. Hold **Space** and drag with any tool;
  the middle mouse button also pans.
- **Zoom (Z)** — click to zoom in; **Alt+click** or right-click to zoom out.
  The mouse wheel zooms with any tool.
- **Rectangle (R)** — drag to draw; hold **Shift** for a square.
- **Ellipse (E)** — drag to draw; hold **Shift** for a circle.
- **Polygon (Y)** — drag to draw a hexagon; **Shift** keeps it regular.
- **Line (L)** — drag to draw a straight segment; **Shift** snaps to 45° steps.
- **Freehand (B)** — drag to draw a freehand stroke.
- **Pen (P)** — click to add corner points; click and drag for Bézier curves.
  **Double-click** or **Enter** finishes the path; **Esc** cancels; clicking the
  first point closes the path.
- **Node Edit (N)** — with a path selected, drag anchors and Bézier handles.
  **Esc** cancels the drag in progress.
- **Text (T)** — click on the canvas and type; text is inserted as outlined
  curves, so no font is needed later. Also available on **Object → Insert Text
  (as Curves)...**.
- **Eyedropper (I)** — click any color on the canvas to use it as the fill color
  for new shapes.
- **Zoom to Fit** (corner glyph button) — fit the whole document on screen
  (**Ctrl+0**).
- **Toggle Dark/Light Theme** — switches between dark and light themes
  immediately.

## Menus

### File

- **New Document (Ctrl+N)** — new blank SVG (prompts if there are unsaved
  changes).
- **Open SVG... (Ctrl+O)** — open an SVG from disk.
- **Trace Image... (Ctrl+T)** — load a raster image into the Vectorize panel.
- **Save (Ctrl+S)** — save to the current file (opens Save As when none).
- **Save As... (Ctrl+Shift+S)** — save to a new SVG file.
- **Vectorize Folder...** — batch-convert every PNG/JPG/BMP/WebP image in a
  folder, writing one `.svg` next to each source, with a report and cancel
  support.
- **Export PNG... (Ctrl+Shift+E)** — render the document and save a PNG image.
- **Quit (Ctrl+Q)** — quit Ichnos (prompts if there are unsaved changes).

### Edit

- **Undo (Ctrl+Z)** and **Redo (Ctrl+Shift+Z; Ctrl+Y on Windows)** — full edit
  history.
- **Copy (Ctrl+C)** and **Paste (Ctrl+V)** — copy/paste selected objects (whole
  groups are preserved).
- **Duplicate (Ctrl+D)** — duplicate the selected object with an offset.
- **Copy SVG (Ctrl+Shift+C)** — copy the whole document as SVG markup.
- **Paste SVG (Ctrl+Shift+V)** — replace the document with clipboard SVG.
- **Paste Image to Vectorize (Ctrl+Shift+I)** — send a clipboard image straight
  to the Vectorize panel.
- **Delete Selected (Delete)** — delete the selected object (undoable).
- **Command Palette... (Ctrl+K)** — search and run any command by typing its
  name (fuzzy subsequence matching supported).
- **Preferences... (Ctrl+,)** — snap settings (Snap to grid / Snap to objects),
  grid size, magnet tolerance, theme (Dark/Light) and interface language (System
  default / English / Português BR — language changes apply after restart).

### View

- **Zoom to Fit (Ctrl+0)** — fit the document in the window.
- **Snap to Grid (Ctrl+G)** — snap drawing and dragging to the grid.
- **Snap to Objects (Ctrl+Shift+G)** — while dragging, snap edges and centers to
  other objects and show smart guides.
- **Toggle Dark/Light Theme** — switch the interface theme.

### Object

Boolean and grouping operations use **two objects**: click the first to select
it and **Shift+click** the second (the status bar shows "2 objects selected").
They use flattened shapes (rectangle, ellipse, path).

- **Boolean Union** — merge both objects into one shape.
- **Boolean Subtract** — cut the second (Shift-clicked) object out of the first.
- **Boolean Intersect** — keep only where both objects overlap.
- **Boolean Exclude (XOR)** — keep parts covered by exactly one object.
- **Align Center on Canvas** — center the selected object on the page.
- **Mirror Horizontal** / **Mirror Vertical** — flip the object around its own
  center.
- **Group Selected** — group the two selected objects (repeat to add more).
- **Ungroup** — dissolve the selected group keeping children in place.
- **Bring to Front** / **Send to Back** — change drawing order (who is on top).
- **Insert Text (as Curves)...** — prompt for text and insert its glyphs as
  vector paths.

### AI (optional)

- **Manage Offline Models...** — opens the ONNX Runtime model manager. It shows
  the runtime probe result (checked off the UI thread without blocking the
  window), the recommended catalog with size/RAM/license/URL, **Copy Download
  URL** and **Open Models Folder** buttons, the installed `.onnx` models list
  and **Import .onnx Model...**. The editor and tracer work 100% without this;
  models only enable extra offline AI features.

### Help

- **Catalog & Training... (F1)** — reopen this catalog anytime: free templates,
  training exercises and guides.

## Right-hand panels (Inspector)

### Layers

- Lists every object in the document, topmost (drawn last) first.
- Click a row to select the object on the canvas; **double-click** a name to
  rename it (or **F2** / context menu **Rename...**).
- The **eye** icon shows/hides the object; the **lock** icon prevents selecting
  it on the canvas.
- **Right-click** a row for: Rename..., Duplicate, Hide/Show, Lock/Unlock,
  Delete.

### Properties

Shows and edits the selected object (every change is undoable):

- **Name** — layer name.
- **Fill** — paint type: Solid, None, Linear gradient or Radial gradient;
  **Choose...** opens a color picker with alpha transparency.
- **Gradient** — for gradients: **Start** and **End** pick the stop colors and
  the degrees field sets the direction (0° = left to right).
- **Stroke** — **Choose...** sets the outline color; **None** removes the
  outline; **Stroke Width** sets thickness in px; **Line Cap** (Butt, Round,
  Square) and **Line Join** (Miter, Round, Bevel) control ends and corners.
- **Opacity / Fill Opacity / Stroke Opacity** — whole-object, fill-only and
  stroke-only opacity (0 = transparent, 1 = opaque), with sliders.
- **Position X / Position Y** — bounding-box position in document units.
- **Size W / Size H** — width and height; the **Link** button keeps the aspect
  ratio while resizing.
- **Rotation** — rotation in degrees (clockwise), with slider.
- Quick buttons: **Duplicate**, **Delete**, **To Front**, **To Back**, **Center**.

### Vectorize (Trace)

Turns a raster image (PNG/JPG/BMP/WebP) into SVG:

- **Before/after preview** — drag the divider to compare original and result;
  the preview area accepts dropped images.
- **Mode**: *Color (Logo / Illustration)* for logos and color illustrations;
  *Monochrome (B&W)* for silhouettes/black and white; *Pixel Art / Sprite* for
  pixel art and spritesheets; *Centerline (Thin Strokes)* for thin line art.
- **Preset**: Logo, Icon, Sprite or Sketch — tunes tolerances and speck removal
  for the image type.
- **Auto-detect colors** and **Colors** — detect colors automatically or cap the
  number of flat colors.
- **Ignore white background** — drop the white page layer (white areas inside
  the artwork stay).
- **Smoothness** — how far contours may deviate from the original (lower = more
  faithful to pixels; higher = smoother curves).
- **Denoise** and **Despeckle** — calm noise/JPEG artifacts and remove small
  specks.
- **Auto threshold (Otsu)**, **Threshold** and **Invert B&W mask** — black/white
  cutoff controls for monochrome modes.
- **Scale2x (EPX) smoothing** — smooth pixel-art stairs.
- **Separate shapes into objects** — emit one object per connected shape for
  icons and sprites.
- **Fit page to content** — crop the page to the traced content's bounding box.
- **Metrics** — nodes, colors, size, IoU and SSIM for the result.
- **Palette** — a chip per detected color. Right-click (or click) a chip for
  **Change colour...**, **Merge into...** or **Hide this colour**; edits refresh
  the preview immediately.
- **Show difference (x4)** — show the amplified difference between original and
  trace.
- **Cancel** — stop the current tracing job.
- **Apply to Editor** — replace the current document with the traced result
  (grouped by color), undoable.

## Saving, exporting and recovery

- **Ctrl+S** saves the editable SVG; **File → Export PNG** (Ctrl+Shift+E)
  writes the raster image.
- Ichnos **autosaves** every 30 seconds (next to the document or as a draft in
  the app data folder) and offers recovery on reopen or startup. Unsaved changes
  always prompt with **Save**, **Discard** and **Cancel**.

## Shortcut summary

- Tools: **V** Select, **H** Hand, **Z** Zoom, **R** Rectangle, **E** Ellipse,
  **Y** Polygon, **L** Line, **B** Freehand, **P** Pen, **N** Node Edit,
  **T** Text, **I** Eyedropper.
- File: **Ctrl+N** new, **Ctrl+O** open, **Ctrl+T** trace image, **Ctrl+S**
  save, **Ctrl+Shift+S** save as, **Ctrl+Shift+E** export PNG, **Ctrl+Q** quit.
- Edit: **Ctrl+Z** undo, **Ctrl+Shift+Z** (or **Ctrl+Y**) redo, **Ctrl+C/V**
  copy/paste, **Ctrl+D** duplicate, **Ctrl+K** command palette, **Ctrl+,**
  preferences, **Delete** delete.
- View: **Ctrl+0** zoom to fit, **Ctrl+G** snap to grid, **Ctrl+Shift+G** snap
  to objects, **F1** catalog and training.
- Canvas: **Space+drag** or middle button pans; mouse wheel zooms; **Shift**
  constrains squares/circles/45°/15°.
