#include "icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>

namespace ichnos::gui {

QIcon make_tool_icon(ToolIcon icon, const QColor& stroke_color, int size) {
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
    }

    p.end();
    return QIcon(pm);
}

}  // namespace ichnos::gui
