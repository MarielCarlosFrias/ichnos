#pragma once

#include <QColor>
#include <QIcon>
#include <cstdint>

namespace ichnos::gui {

enum class ToolIcon : std::uint8_t {
    Select,
    Rect,
    Ellipse,
    Line,
    Pen,
    NodeEdit,
    Eyedropper,
    Undo,
    Redo,
    Trace,
    ZoomFit,
    Theme,
    Layers,
    Sliders,
    NewDoc,
    Folder,
    Save,
    SaveAs,
    Image,
    Export,
    Quit,
    Copy,
    Paste,
    Duplicate,
    Trash,
    Terminal,
    Grid,
    Sparkles,
    Union,
    Subtract,
    Intersect,
    Xor,
    AlignCenter,
    MirrorH,
    MirrorV,
    Group,
    Ungroup,
    Front,
    Back,
    Text,
    Hand,
    Zoom,
    Freehand,
    Polygon,
    Tag,
    Bucket,
    StrokePen,
    Ruler,
    Droplet,
    Crosshair,
    Expand,
    RotateArrow,
    Palette,
    Wave,
    BlurDots,
    Speckle,
    Contrast,
    Columns,
};

/// Renders a crisp, theme-aware vector tool icon using QPainter (no system icon theme).
[[nodiscard]] QIcon make_tool_icon(ToolIcon icon, const QColor& stroke_color, int size = 20);

}  // namespace ichnos::gui
