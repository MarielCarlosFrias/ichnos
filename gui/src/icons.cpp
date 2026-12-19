#include "icons.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>

namespace ichnos::gui {

namespace {

// Generated icon set (docs/icon-generation-prompt.md): white glyphs on a
// transparent background, tinted at runtime to the theme's icon color.
const char* icon_file_name(ToolIcon icon) {
    switch (icon) {
        case ToolIcon::Select: return "select.png";
        case ToolIcon::Rect: return "rect.png";
        case ToolIcon::Ellipse: return "ellipse.png";
        case ToolIcon::Line: return "line.png";
        case ToolIcon::Pen: return "pen.png";
        case ToolIcon::NodeEdit: return "node_edit.png";
        case ToolIcon::Eyedropper: return "eyedropper.png";
        case ToolIcon::Undo: return "undo.png";
        case ToolIcon::Redo: return "redo.png";
        case ToolIcon::Trace: return "trace.png";
        case ToolIcon::ZoomFit: return "zoom_fit.png";
        case ToolIcon::Theme: return "theme.png";
        case ToolIcon::Layers: return "layers.png";
        case ToolIcon::Sliders: return "sliders.png";
        case ToolIcon::NewDoc: return "new_doc.png";
        case ToolIcon::Folder: return "folder.png";
        case ToolIcon::Save: return "save.png";
        case ToolIcon::SaveAs: return "save_as.png";
        case ToolIcon::Image: return "image.png";
        case ToolIcon::Export: return "export.png";
        case ToolIcon::Quit: return "quit.png";
        case ToolIcon::Copy: return "copy.png";
        case ToolIcon::Paste: return "paste.png";
        case ToolIcon::Duplicate: return "duplicate.png";
        case ToolIcon::Trash: return "trash.png";
        case ToolIcon::Terminal: return "terminal.png";
        case ToolIcon::Grid: return "grid.png";
        case ToolIcon::Sparkles: return "sparkles.png";
        case ToolIcon::Union: return "union.png";
        case ToolIcon::Subtract: return "subtract.png";
        case ToolIcon::Intersect: return "intersect.png";
        case ToolIcon::Xor: return "xor.png";
        case ToolIcon::AlignCenter: return "align_center.png";
        case ToolIcon::MirrorH: return "mirror_h.png";
        case ToolIcon::MirrorV: return "mirror_v.png";
        case ToolIcon::Group: return "group.png";
        case ToolIcon::Ungroup: return "ungroup.png";
        case ToolIcon::Front: return "front.png";
        case ToolIcon::Back: return "back.png";
        case ToolIcon::Text: return "text.png";
        case ToolIcon::Hand: return "hand.png";
        case ToolIcon::Zoom: return "zoom.png";
        case ToolIcon::Freehand: return "freehand.png";
        case ToolIcon::Polygon: return "polygon.png";
        case ToolIcon::Tag: return "tag.png";
        case ToolIcon::Bucket: return "bucket.png";
        case ToolIcon::StrokePen: return "stroke_pen.png";
        case ToolIcon::Ruler: return "ruler.png";
        case ToolIcon::Droplet: return "droplet.png";
        case ToolIcon::Crosshair: return "crosshair.png";
        case ToolIcon::Expand: return "expand.png";
        case ToolIcon::RotateArrow: return "rotate_arrow.png";
        case ToolIcon::Palette: return "palette.png";
        case ToolIcon::Wave: return "wave.png";
        case ToolIcon::BlurDots: return "blur_dots.png";
        case ToolIcon::Speckle: return "speckle.png";
        case ToolIcon::Contrast: return "contrast.png";
        case ToolIcon::Columns: return "columns.png";
    }
    return nullptr;
}

QString icon_search_path(const QString& file) {
    const QString app_dir = QCoreApplication::applicationDirPath();
    // Build tree, relocatable install (prefix/bin + prefix/share/ichnos),
    // macOS app bundle (Contents/MacOS + Contents/Resources), then system path.
    const QStringList candidates{
        app_dir + QStringLiteral("/icons/") + file,
        app_dir + QStringLiteral("/../share/ichnos/icons/") + file,
        app_dir + QStringLiteral("/../Resources/icons/") + file,
        QStringLiteral("/usr/share/ichnos/icons/") + file,
    };
    for (const QString& candidate : candidates) {
        if (QFileInfo::exists(candidate)) {
            return candidate;
        }
    }
    return {};
}

/// Loads the white-on-transparent glyph and re-tints it with `color`, keeping
/// the alpha channel. Returns a null pixmap when the file is missing/invalid.
QPixmap tinted_icon(const QString& path, const QColor& color, int size) {
    const QImage src(path);
    if (src.isNull()) {
        return {};
    }
    QImage tinted(size * 2, size * 2, QImage::Format_ARGB32_Premultiplied);
    tinted.fill(Qt::transparent);
    QPainter p(&tinted);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(QRect(0, 0, size * 2, size * 2), src);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(tinted.rect(), color);
    p.end();
    QPixmap pm = QPixmap::fromImage(tinted);
    pm.setDevicePixelRatio(2.0);
    return pm;
}

}  // namespace

QIcon make_tool_icon(ToolIcon icon, const QColor& stroke_color, int size) {
    static QHash<QString, QPixmap> icon_cache;

    if (const char* file = icon_file_name(icon)) {
        const QString path = icon_search_path(QString::fromLatin1(file));
        if (!path.isEmpty()) {
            const QString cache_key = path + QLatin1Char('|') + stroke_color.name(QColor::HexArgb) +
                                      QLatin1Char('|') + QString::number(size);
            auto it = icon_cache.find(cache_key);
            if (it == icon_cache.end()) {
                const QPixmap pm = tinted_icon(path, stroke_color, size);
                if (pm.isNull()) {
                    it = icon_cache.insert(cache_key, QPixmap());
                } else {
                    it = icon_cache.insert(cache_key, pm);
                }
            }
            if (!it.value().isNull()) {
                return QIcon(it.value());
            }
        }
    }

    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(stroke_color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const double s = static_cast<double>(size);
    const double m = s * 0.2;
    const double w = s - 2.0 * m;

    switch (icon) {
        case ToolIcon::Select: {
            QPainterPath path;
            path.moveTo(m + 1.0, m);
            path.lineTo(m + 1.0, s - m);
            path.lineTo(m + w * 0.35, s - m - w * 0.25);
            path.lineTo(m + w * 0.65, s - m * 0.6);
            path.lineTo(m + w * 0.85, s - m - w * 0.35);
            path.lineTo(m + w * 0.5, s - m - w * 0.45);
            path.lineTo(s - m, m + w * 0.45);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case ToolIcon::Rect:
            p.drawRoundedRect(QRectF(m, m + 1.0, w, w - 2.0), 2.0, 2.0);
            break;
        case ToolIcon::Ellipse:
            p.drawEllipse(QRectF(m, m + 1.0, w, w - 2.0));
            break;
        case ToolIcon::Line:
            p.drawLine(QPointF(m, s - m), QPointF(s - m, m));
            break;
        case ToolIcon::Pen: {
            QPainterPath path;
            path.moveTo(m, s - m);
            path.cubicTo(m + w * 0.2, m, s - m - w * 0.2, s - m, s - m, m);
            p.drawPath(path);
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(m, s - m), 2.0, 2.0);
            p.drawEllipse(QPointF(s - m, m), 2.0, 2.0);
            break;
        }
        case ToolIcon::NodeEdit: {
            p.drawLine(QPointF(m, s - m), QPointF(s - m, m));
            p.setBrush(stroke_color);
            p.drawRect(QRectF(m - 2.0, s - m - 2.0, 4.0, 4.0));
            p.drawRect(QRectF(s - m - 2.0, m - 2.0, 4.0, 4.0));
            break;
        }
        case ToolIcon::Eyedropper: {
            p.drawLine(QPointF(m + 2.0, s - m - 2.0), QPointF(s - m - 2.0, m + 2.0));
            p.drawEllipse(QPointF(s - m - 2.0, m + 2.0), 2.5, 2.5);
            break;
        }
        case ToolIcon::Undo: {
            QPainterPath path;
            path.moveTo(m + 3.0, m + 2.0);
            path.lineTo(m, m + 5.0);
            path.lineTo(m + 3.0, m + 8.0);
            p.drawPath(path);
            p.drawArc(QRectF(m, m + 5.0, w, w * 0.7), 90 * 16, -180 * 16);
            break;
        }
        case ToolIcon::Redo: {
            QPainterPath path;
            path.moveTo(s - m - 3.0, m + 2.0);
            path.lineTo(s - m, m + 5.0);
            path.lineTo(s - m - 3.0, m + 8.0);
            p.drawPath(path);
            p.drawArc(QRectF(m, m + 5.0, w, w * 0.7), 90 * 16, 180 * 16);
            break;
        }
        case ToolIcon::Trace: {
            p.drawRect(QRectF(m, m, w * 0.45, w));
            QPainterPath curve;
            curve.moveTo(m + w * 0.6, s - m);
            curve.cubicTo(m + w * 0.6, m + w * 0.3, s - m, s - m - w * 0.3, s - m, m);
            p.drawPath(curve);
            break;
        }
        case ToolIcon::ZoomFit: {
            p.drawRect(QRectF(m + 2.0, m + 2.0, w - 4.0, w - 4.0));
            p.drawLine(QPointF(m, m), QPointF(m + 3.0, m));
            p.drawLine(QPointF(m, m), QPointF(m, m + 3.0));
            p.drawLine(QPointF(s - m, s - m), QPointF(s - m - 3.0, s - m));
            p.drawLine(QPointF(s - m, s - m), QPointF(s - m, s - m - 3.0));
            break;
        }
        case ToolIcon::Theme: {
            p.drawEllipse(QPointF(s * 0.5, s * 0.5), w * 0.38, w * 0.38);
            break;
        }
        case ToolIcon::Layers: {
            const auto diamond = [&](double cy) {
                QPainterPath d;
                d.moveTo(s * 0.5, cy - w * 0.22);
                d.lineTo(s - m, cy);
                d.lineTo(s * 0.5, cy + w * 0.22);
                d.lineTo(m, cy);
                d.closeSubpath();
                return d;
            };
            p.drawPath(diamond(s * 0.38));
            p.drawPath(diamond(s * 0.62));
            break;
        }
        case ToolIcon::Sliders: {
            for (int i = 0; i < 3; ++i) {
                const double y = m + (s - 2.0 * m) * (0.25 + 0.25 * i);
                p.drawLine(QPointF(m, y), QPointF(s - m, y));
                const double kx = m + w * (i == 0 ? 0.65 : (i == 1 ? 0.35 : 0.55));
                p.setBrush(stroke_color);
                p.drawEllipse(QPointF(kx, y), 2.5, 2.5);
                p.setBrush(Qt::NoBrush);
            }
            break;
        }
        case ToolIcon::NewDoc: {
            p.drawRoundedRect(QRectF(m + 2.0, m, w - 4.0, s - 2.0 * m), 2.0, 2.0);
            p.drawLine(QPointF(s * 0.5, s * 0.35), QPointF(s * 0.5, s * 0.65));
            p.drawLine(QPointF(s * 0.35, s * 0.5), QPointF(s * 0.65, s * 0.5));
            break;
        }
        case ToolIcon::Folder: {
            QPainterPath path;
            path.moveTo(m, s * 0.35);
            path.lineTo(s * 0.45, s * 0.35);
            path.lineTo(s * 0.55, s * 0.5);
            path.lineTo(s - m, s * 0.5);
            path.lineTo(s - m, s - m);
            path.lineTo(m, s - m);
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case ToolIcon::Save: {
            p.drawRect(QRectF(m + 1.0, m, w - 2.0, s - 2.0 * m));
            p.drawRect(QRectF(s * 0.35, m, w * 0.3, w * 0.3));
            p.drawRect(QRectF(s * 0.35, s - m - w * 0.35, w * 0.3, w * 0.35));
            break;
        }
        case ToolIcon::SaveAs: {
            p.drawRect(QRectF(m + 1.0, m, w - 2.0, s - 2.0 * m));
            p.drawLine(QPointF(s * 0.68, s - m - 1.0), QPointF(s - m + 1.0, m + 2.0));
            p.drawLine(QPointF(s - m - w * 0.25, m + 2.0), QPointF(s - m + 1.0, m + 2.0));
            p.drawLine(QPointF(s - m + 1.0, m + 2.0), QPointF(s - m + 1.0, m + w * 0.25));
            break;
        }
        case ToolIcon::Image: {
            p.drawRoundedRect(QRectF(m, m, w, s - 2.0 * m), 2.0, 2.0);
            p.drawEllipse(QPointF(s * 0.68, s * 0.38), 2.5, 2.5);
            QPainterPath path;
            path.moveTo(m + 1.0, s - m - 1.0);
            path.lineTo(s * 0.45, s * 0.55);
            path.lineTo(s * 0.62, s * 0.75);
            path.lineTo(s * 0.75, s * 0.62);
            path.lineTo(s - m - 1.0, s - m - 1.0);
            p.drawPath(path);
            break;
        }
        case ToolIcon::Export: {
            p.drawLine(QPointF(s * 0.5, m), QPointF(s * 0.5, s * 0.62));
            p.drawLine(QPointF(s * 0.35, s * 0.5), QPointF(s * 0.5, s * 0.65));
            p.drawLine(QPointF(s * 0.65, s * 0.5), QPointF(s * 0.5, s * 0.65));
            p.drawLine(QPointF(m + 2.0, s * 0.68), QPointF(m + 2.0, s - m));
            p.drawLine(QPointF(m + 2.0, s - m), QPointF(s - m - 2.0, s - m));
            p.drawLine(QPointF(s - m - 2.0, s - m), QPointF(s - m - 2.0, s * 0.68));
            break;
        }
        case ToolIcon::Quit: {
            p.drawArc(QRectF(s * 0.28, s * 0.28, w * 0.44, w * 0.44), 60 * 16, -300 * 16);
            p.drawLine(QPointF(s * 0.5, m), QPointF(s * 0.5, s * 0.5));
            break;
        }
        case ToolIcon::Copy: {
            p.drawRoundedRect(QRectF(m + w * 0.22, m, w * 0.78, s - 2.0 * m - 2.0), 2.0, 2.0);
            p.drawLine(QPointF(m + 2.0, s * 0.4), QPointF(m + 2.0, s - m));
            p.drawLine(QPointF(m + 2.0, s - m), QPointF(s * 0.72, s - m));
            break;
        }
        case ToolIcon::Paste: {
            p.drawRoundedRect(QRectF(m + 2.0, m + 2.0, w - 4.0, s - 2.0 * m - 2.0), 2.0, 2.0);
            p.drawRoundedRect(QRectF(s * 0.38, m, w * 0.24, w * 0.2), 1.5, 1.5);
            p.drawLine(QPointF(s * 0.38, s * 0.55), QPointF(s * 0.62, s * 0.55));
            p.drawLine(QPointF(s * 0.38, s * 0.68), QPointF(s * 0.62, s * 0.68));
            break;
        }
        case ToolIcon::Duplicate: {
            p.drawRoundedRect(QRectF(m + w * 0.22, m, w * 0.78, s - 2.0 * m - 2.0), 2.0, 2.0);
            p.drawLine(QPointF(s * 0.5, s * 0.45), QPointF(s * 0.5, s * 0.7));
            p.drawLine(QPointF(s * 0.38, s * 0.58), QPointF(s * 0.62, s * 0.58));
            break;
        }
        case ToolIcon::Trash: {
            p.drawLine(QPointF(m + 1.0, s * 0.32), QPointF(s - m - 1.0, s * 0.32));
            p.drawLine(QPointF(s * 0.42, s * 0.32), QPointF(s * 0.42, m + 2.0));
            p.drawLine(QPointF(s * 0.42, m + 2.0), QPointF(s * 0.58, m + 2.0));
            p.drawLine(QPointF(s * 0.58, m + 2.0), QPointF(s * 0.58, s * 0.32));
            p.drawLine(QPointF(m + 3.0, s * 0.32), QPointF(m + w * 0.18, s - m));
            p.drawLine(QPointF(m + w * 0.18, s - m), QPointF(s - m - w * 0.18, s - m));
            p.drawLine(QPointF(s - m - w * 0.18, s - m), QPointF(s - m - 3.0, s * 0.32));
            p.drawLine(QPointF(s * 0.5, s * 0.45), QPointF(s * 0.5, s * 0.75));
            break;
        }
        case ToolIcon::Terminal: {
            p.drawRoundedRect(QRectF(m, m, w, s - 2.0 * m), 2.0, 2.0);
            p.drawLine(QPointF(m + 3.0, s * 0.42), QPointF(s * 0.45, s * 0.55));
            p.drawLine(QPointF(s * 0.45, s * 0.55), QPointF(m + 3.0, s * 0.68));
            p.drawLine(QPointF(s * 0.55, s * 0.72), QPointF(s * 0.75, s * 0.72));
            break;
        }
        case ToolIcon::Grid: {
            for (int i = 0; i <= 2; ++i) {
                const double t = m + w * (0.5 * i);
                p.drawLine(QPointF(t, m), QPointF(t, s - m));
                p.drawLine(QPointF(m, t), QPointF(s - m, t));
            }
            break;
        }
        case ToolIcon::Sparkles: {
            p.drawLine(QPointF(s * 0.42, m + 1.0), QPointF(s * 0.42, s * 0.62));
            p.drawLine(QPointF(m + 2.0, s * 0.32), QPointF(s * 0.58, s * 0.32));
            p.drawLine(QPointF(s * 0.66, s * 0.52), QPointF(s * 0.66, s * 0.8));
            p.drawLine(QPointF(s * 0.52, s * 0.66), QPointF(s * 0.8, s * 0.66));
            break;
        }
        case ToolIcon::Union:
        case ToolIcon::Subtract:
        case ToolIcon::Intersect:
        case ToolIcon::Xor: {
            const double r = w * 0.3;
            const double y = s * 0.5;
            p.drawEllipse(QPointF(s * 0.38, y), r, r);
            p.drawEllipse(QPointF(s * 0.62, y), r, r);
            const double a = (icon == ToolIcon::Union) ? 1.5 : (icon == ToolIcon::Subtract ? 2.5 : 4.5);
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(s * (icon == ToolIcon::Intersect ? 0.62 : 0.38), y), r * a * 0.22, r);
            p.setBrush(Qt::NoBrush);
            break;
        }
        case ToolIcon::AlignCenter: {
            p.drawRect(QRectF(s * 0.35, s * 0.3, w * 0.3, s * 0.4));
            p.drawLine(QPointF(s * 0.5, m), QPointF(s * 0.5, s - m));
            break;
        }
        case ToolIcon::MirrorH: {
            p.drawLine(QPointF(s * 0.5, m), QPointF(s * 0.5, s - m));
            p.drawLine(QPointF(s * 0.5, s * 0.35), QPointF(m + 2.0, s * 0.5));
            p.drawLine(QPointF(m + 2.0, s * 0.5), QPointF(s * 0.5, s * 0.65));
            p.drawLine(QPointF(s * 0.5, s * 0.35), QPointF(s - m - 2.0, s * 0.5));
            p.drawLine(QPointF(s - m - 2.0, s * 0.5), QPointF(s * 0.5, s * 0.65));
            break;
        }
        case ToolIcon::MirrorV: {
            p.drawLine(QPointF(m, s * 0.5), QPointF(s - m, s * 0.5));
            p.drawLine(QPointF(s * 0.35, s * 0.5), QPointF(s * 0.5, m + 2.0));
            p.drawLine(QPointF(s * 0.5, m + 2.0), QPointF(s * 0.65, s * 0.5));
            p.drawLine(QPointF(s * 0.35, s * 0.5), QPointF(s * 0.5, s - m - 2.0));
            p.drawLine(QPointF(s * 0.5, s - m - 2.0), QPointF(s * 0.65, s * 0.5));
            break;
        }
        case ToolIcon::Group: {
            p.setPen(QPen(stroke_color, 1.5, Qt::DashLine));
            p.drawRoundedRect(QRectF(m, m, w, s - 2.0 * m), 2.0, 2.0);
            p.setPen(pen);
            p.drawRect(QRectF(s * 0.38, s * 0.38, w * 0.24, w * 0.24));
            break;
        }
        case ToolIcon::Ungroup: {
            p.setPen(QPen(stroke_color, 1.5, Qt::DashLine));
            p.drawRoundedRect(QRectF(m, m, w * 0.45, w * 0.45), 2.0, 2.0);
            p.drawRoundedRect(QRectF(s * 0.55, s - m - w * 0.45, w * 0.45, w * 0.45), 2.0, 2.0);
            p.setPen(pen);
            break;
        }
        case ToolIcon::Front: {
            p.drawRect(QRectF(m + 2.0, s * 0.42, w * 0.55, w * 0.55));
            p.setBrush(stroke_color);
            p.drawRect(QRectF(s * 0.38, m, w * 0.55, w * 0.55));
            p.setBrush(Qt::NoBrush);
            break;
        }
        case ToolIcon::Back: {
            p.setBrush(stroke_color);
            p.drawRect(QRectF(m + 2.0, s * 0.42, w * 0.55, w * 0.55));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(s * 0.38, m, w * 0.55, w * 0.55));
            break;
        }
        case ToolIcon::Hand: {
            // Simplified open hand: palm block with three finger strokes.
            const double fx1 = m + w * 0.18;
            const double fx2 = m + w * 0.38;
            const double fx3 = m + w * 0.58;
            p.drawLine(QPointF(fx1, m + 2.0), QPointF(fx1, s * 0.55));
            p.drawLine(QPointF(fx2, m), QPointF(fx2, s * 0.52));
            p.drawLine(QPointF(fx3, m + 1.0), QPointF(fx3, s * 0.58));
            p.drawLine(QPointF(fx1, s * 0.55), QPointF(m + 2.0, s - m - 2.0));
            p.drawLine(QPointF(m + 2.0, s - m - 2.0), QPointF(s - m - 2.0, s - m - 2.0));
            p.drawLine(QPointF(s - m - 2.0, s - m - 2.0), QPointF(fx3, s * 0.58));
            p.drawArc(QRectF(fx1 - 2.0, m + 1.0, 4.0, 4.0), 0 * 16, 180 * 16);
            break;
        }
        case ToolIcon::Zoom: {
            p.drawEllipse(QPointF(s * 0.42, s * 0.42), w * 0.3, w * 0.3);
            p.drawLine(QPointF(s * 0.42, s * 0.3), QPointF(s * 0.42, s * 0.54));
            p.drawLine(QPointF(s * 0.3, s * 0.42), QPointF(s * 0.54, s * 0.42));
            p.drawLine(QPointF(s * 0.64, s * 0.64), QPointF(s - m, s - m));
            break;
        }
        case ToolIcon::Freehand: {
            QPainterPath path;
            path.moveTo(m, s * 0.62);
            path.cubicTo(m + w * 0.25, m + 2.0, m + w * 0.35, s - m - 2.0, s * 0.55, s * 0.5);
            path.cubicTo(s * 0.7, s * 0.42, s * 0.75, m + 4.0, s - m, s * 0.35);
            p.drawPath(path);
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(m, s * 0.62), 2.0, 2.0);
            p.drawEllipse(QPointF(s - m, s * 0.35), 2.0, 2.0);
            break;
        }
        case ToolIcon::Polygon: {
            QPainterPath path;
            for (int i = 0; i < 6; ++i) {
                const double a = (-90.0 + 60.0 * i) * 3.141592653589793 / 180.0;
                const QPointF pt(s * 0.5 + std::cos(a) * w * 0.42, s * 0.5 + std::sin(a) * w * 0.42);
                if (i == 0) path.moveTo(pt); else path.lineTo(pt);
            }
            path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case ToolIcon::Tag: {
            p.drawRoundedRect(QRectF(m + 2.0, m + 3.0, w * 0.62, w * 0.62), 2.0, 2.0);
            p.drawLine(QPointF(m + w * 0.64, m + 3.0), QPointF(s - m - 1.0, s * 0.42));
            p.drawLine(QPointF(s - m - 1.0, s * 0.42), QPointF(s - m - 1.0, s * 0.62));
            p.drawLine(QPointF(s - m - 1.0, s * 0.62), QPointF(m + w * 0.64, s - m - 3.0));
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(m + w * 0.3, m + w * 0.3), 2.0, 2.0);
            break;
        }
        case ToolIcon::Bucket: {
            QPainterPath path;
            path.moveTo(m + 3.0, s * 0.42);
            path.lineTo(s - m - 3.0, s * 0.42);
            path.lineTo(s * 0.62, s - m - 1.0);
            path.lineTo(s * 0.42, s - m - 1.0);
            path.closeSubpath();
            p.drawPath(path);
            p.drawLine(QPointF(m + 2.0, s * 0.42), QPointF(s * 0.32, s * 0.24));
            p.drawLine(QPointF(s * 0.32, s * 0.24), QPointF(s * 0.48, s * 0.3));
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(s * 0.72, s * 0.72), 2.5, 3.5);
            break;
        }
        case ToolIcon::StrokePen: {
            p.drawLine(QPointF(m + 2.0, s - m - 2.0), QPointF(s * 0.62, s * 0.38));
            p.drawLine(QPointF(s * 0.62, s * 0.38), QPointF(s * 0.72, s * 0.28));
            p.drawLine(QPointF(s * 0.72, s * 0.28), QPointF(s - m - 1.0, m + 3.0));
            p.drawLine(QPointF(s - m - 1.0, m + 3.0), QPointF(s * 0.58, s - m - 3.0));
            p.drawLine(QPointF(s * 0.58, s - m - 3.0), QPointF(m + 2.0, s - m - 2.0));
            break;
        }
        case ToolIcon::Ruler: {
            p.drawRoundedRect(QRectF(m, s * 0.42, w, w * 0.28), 2.0, 2.0);
            for (int i = 0; i < 4; ++i) {
                const double x = m + w * (0.2 + 0.2 * i);
                p.drawLine(QPointF(x, s * 0.42), QPointF(x, s * 0.42 + w * (i % 2 == 0 ? 0.16 : 0.1)));
            }
            break;
        }
        case ToolIcon::Droplet: {
            QPainterPath path;
            path.moveTo(s * 0.5, m + 1.0);
            path.cubicTo(s * 0.66, s * 0.42, s * 0.74, s * 0.58, s * 0.74, s * 0.68);
            path.cubicTo(s * 0.74, s * 0.84, s * 0.62, s - m - 1.0, s * 0.5, s - m - 1.0);
            path.cubicTo(s * 0.38, s - m - 1.0, s * 0.26, s * 0.84, s * 0.26, s * 0.68);
            path.cubicTo(s * 0.26, s * 0.58, s * 0.34, s * 0.42, s * 0.5, m + 1.0);
            p.drawPath(path);
            break;
        }
        case ToolIcon::Crosshair: {
            p.drawEllipse(QPointF(s * 0.5, s * 0.5), w * 0.28, w * 0.28);
            p.drawLine(QPointF(s * 0.5, m), QPointF(s * 0.5, s * 0.34));
            p.drawLine(QPointF(s * 0.5, s * 0.66), QPointF(s * 0.5, s - m));
            p.drawLine(QPointF(m, s * 0.5), QPointF(s * 0.34, s * 0.5));
            p.drawLine(QPointF(s * 0.66, s * 0.5), QPointF(s - m, s * 0.5));
            break;
        }
        case ToolIcon::Expand: {
            p.drawLine(QPointF(m + 2.0, s * 0.42), QPointF(s - m - 2.0, s * 0.42));
            p.drawLine(QPointF(s - m - 6.0, s * 0.3), QPointF(s - m - 2.0, s * 0.42));
            p.drawLine(QPointF(s - m - 6.0, s * 0.54), QPointF(s - m - 2.0, s * 0.42));
            p.drawLine(QPointF(m + 6.0, s * 0.3), QPointF(m + 2.0, s * 0.42));
            p.drawLine(QPointF(m + 6.0, s * 0.54), QPointF(m + 2.0, s * 0.42));
            p.drawLine(QPointF(s * 0.42, m + 2.0), QPointF(s * 0.42, s - m - 2.0));
            p.drawLine(QPointF(s - m - 2.0, s * 0.42), QPointF(s - m - 2.0, s * 0.42));
            break;
        }
        case ToolIcon::RotateArrow: {
            p.drawArc(QRectF(m + 2.0, m + 2.0, w - 4.0, w - 4.0), 40 * 16, 290 * 16);
            p.drawLine(QPointF(s - m - 2.0, m + 2.0), QPointF(s - m - 8.0, m + 2.0));
            p.drawLine(QPointF(s - m - 2.0, m + 2.0), QPointF(s - m - 2.0, m + 8.0));
            break;
        }
        case ToolIcon::Palette: {
            p.drawEllipse(QPointF(s * 0.5, s * 0.5), w * 0.42, w * 0.36);
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(s * 0.36, s * 0.38), 2.2, 2.2);
            p.drawEllipse(QPointF(s * 0.52, s * 0.32), 2.2, 2.2);
            p.drawEllipse(QPointF(s * 0.64, s * 0.44), 2.2, 2.2);
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(s * 0.46, s * 0.62), 3.0, 3.0);
            break;
        }
        case ToolIcon::Wave: {
            QPainterPath path;
            path.moveTo(m, s * 0.55);
            path.cubicTo(m + w * 0.25, s * 0.3, m + w * 0.45, s * 0.8, m + w * 0.62, s * 0.5);
            path.cubicTo(m + w * 0.75, s * 0.3, m + w * 0.85, s * 0.45, s - m, s * 0.5);
            p.drawPath(path);
            break;
        }
        case ToolIcon::BlurDots: {
            const double pts[5][2] = {{0.3, 0.4}, {0.5, 0.32}, {0.7, 0.42}, {0.4, 0.6}, {0.62, 0.62}};
            p.setBrush(stroke_color);
            for (const auto& pt : pts) {
                p.drawEllipse(QPointF(s * pt[0], s * pt[1]), 2.4, 2.4);
            }
            break;
        }
        case ToolIcon::Speckle: {
            p.setBrush(stroke_color);
            p.drawEllipse(QPointF(s * 0.34, s * 0.36), 3.2, 3.2);
            p.drawEllipse(QPointF(s * 0.62, s * 0.3), 2.2, 2.2);
            p.drawEllipse(QPointF(s * 0.5, s * 0.58), 2.6, 2.6);
            p.drawEllipse(QPointF(s * 0.72, s * 0.66), 1.8, 1.8);
            p.drawEllipse(QPointF(s * 0.3, s * 0.72), 1.8, 1.8);
            break;
        }
        case ToolIcon::Contrast: {
            p.drawEllipse(QPointF(s * 0.5, s * 0.5), w * 0.34, w * 0.34);
            p.setBrush(stroke_color);
            p.drawPie(QRectF(s * 0.5 - w * 0.34, s * 0.5 - w * 0.34, w * 0.68, w * 0.68), 90 * 16, 180 * 16);
            break;
        }
        case ToolIcon::Columns: {
            p.drawRect(QRectF(m + 1.0, m + 2.0, w * 0.42, s - 2.0 * m - 4.0));
            p.setBrush(stroke_color);
            p.drawRect(QRectF(s * 0.56, m + 2.0, w * 0.42, s - 2.0 * m - 4.0));
            break;
        }
        case ToolIcon::Text: {
            p.drawLine(QPointF(m + 1.0, m + 2.0), QPointF(s - m - 1.0, m + 2.0));
            p.drawLine(QPointF(s * 0.5, m + 2.0), QPointF(s * 0.5, s - m));
            break;
        }
    }

    p.end();
    return QIcon(pm);
}

}  // namespace ichnos::gui
