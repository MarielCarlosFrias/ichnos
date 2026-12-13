#include "ichnos/render/render.hpp"

#include <QBrush>
#include <QColor>
#include <QImage>
#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRadialGradient>
#include <QString>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <system_error>
#include <variant>

namespace ichnos::render {

namespace {

constexpr std::uintmax_t kMaxRasterFileBytes = 64ULL * 1024ULL * 1024ULL;

[[nodiscard]] QColor to_qcolor(core::Color c, double extra_opacity = 1.0) noexcept {
    const int alpha = static_cast<int>(
        std::clamp(static_cast<double>(c.a) * std::clamp(extra_opacity, 0.0, 1.0), 0.0, 255.0));
    return QColor(c.r, c.g, c.b, alpha);
}

[[nodiscard]] QBrush make_brush(const core::Paint& paint, const core::Document& doc,
                                const core::Rect& local_bounds, double opacity) {
    if (std::holds_alternative<core::NoPaint>(paint)) {
        return Qt::NoBrush;
    }
    if (const auto* color = std::get_if<core::Color>(&paint)) {
        return QBrush(to_qcolor(*color, opacity));
    }
    if (const auto* gref = std::get_if<core::GradientRef>(&paint)) {
        const auto* grad_var = doc.find_gradient(gref->gradient_id);
        if (grad_var == nullptr) {
            return Qt::NoBrush;
        }
        if (const auto* lg = std::get_if<core::LinearGradient>(grad_var)) {
            const double x1 = lg->user_space_on_use ? lg->x1
                                                    : (local_bounds.x + lg->x1 * local_bounds.width);
            const double y1 = lg->user_space_on_use
                                  ? lg->y1
                                  : (local_bounds.y + lg->y1 * local_bounds.height);
            const double x2 = lg->user_space_on_use ? lg->x2
                                                    : (local_bounds.x + lg->x2 * local_bounds.width);
            const double y2 = lg->user_space_on_use
                                  ? lg->y2
                                  : (local_bounds.y + lg->y2 * local_bounds.height);
            QLinearGradient qg(x1, y1, x2, y2);
            for (const auto& stop : lg->stops) {
                qg.setColorAt(std::clamp(stop.offset, 0.0, 1.0),
                              to_qcolor(stop.color, stop.opacity * opacity));
            }
            return QBrush(qg);
        }
        if (const auto* rg = std::get_if<core::RadialGradient>(grad_var)) {
            const double cx = rg->user_space_on_use ? rg->cx
                                                    : (local_bounds.x + rg->cx * local_bounds.width);
            const double cy = rg->user_space_on_use
                                  ? rg->cy
                                  : (local_bounds.y + rg->cy * local_bounds.height);
            const double fx = rg->user_space_on_use ? rg->fx
                                                    : (local_bounds.x + rg->fx * local_bounds.width);
            const double fy = rg->user_space_on_use
                                  ? rg->fy
                                  : (local_bounds.y + rg->fy * local_bounds.height);
            const double r =
                rg->user_space_on_use
                    ? rg->r
                    : (rg->r * std::max(local_bounds.width, local_bounds.height));
            QRadialGradient qg(cx, cy, std::max(r, 1e-3), fx, fy);
            for (const auto& stop : rg->stops) {
                qg.setColorAt(std::clamp(stop.offset, 0.0, 1.0),
                              to_qcolor(stop.color, stop.opacity * opacity));
            }
            return QBrush(qg);
        }
    }
    return Qt::NoBrush;
}

[[nodiscard]] QPen make_pen(const core::Style& style, const core::Document& doc,
                            const core::Rect& local_bounds) {
    if (std::holds_alternative<core::NoPaint>(style.stroke) || style.stroke_width <= 0.0) {
        return Qt::NoPen;
    }
    QPen pen;
    pen.setBrush(make_brush(style.stroke, doc, local_bounds, style.stroke_opacity));
    pen.setWidthF(style.stroke_width);
    switch (style.stroke_linecap) {
        case core::LineCap::Butt:
            pen.setCapStyle(Qt::FlatCap);
            break;
        case core::LineCap::Round:
            pen.setCapStyle(Qt::RoundCap);
            break;
        case core::LineCap::Square:
            pen.setCapStyle(Qt::SquareCap);
            break;
    }
    switch (style.stroke_linejoin) {
        case core::LineJoin::Miter:
            pen.setJoinStyle(Qt::MiterJoin);
            break;
        case core::LineJoin::Round:
            pen.setJoinStyle(Qt::RoundJoin);
            break;
        case core::LineJoin::Bevel:
            pen.setJoinStyle(Qt::BevelJoin);
            break;
    }
    pen.setMiterLimit(style.stroke_miterlimit);
    return pen;
}

[[nodiscard]] QPainterPath build_qpainter_path(const core::PathData& path,
                                               core::FillRule fill_rule) {
    QPainterPath qp;
    qp.setFillRule(fill_rule == core::FillRule::EvenOdd ? Qt::OddEvenFill : Qt::WindingFill);
    for (const auto& seg : path.segments()) {
        switch (seg.command) {
            case core::PathCommand::MoveTo:
                qp.moveTo(seg.p1.x, seg.p1.y);
                break;
            case core::PathCommand::LineTo:
                qp.lineTo(seg.p1.x, seg.p1.y);
                break;
            case core::PathCommand::QuadTo:
                qp.quadTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y);
                break;
            case core::PathCommand::CubicTo:
                qp.cubicTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y, seg.p3.x, seg.p3.y);
                break;
            case core::PathCommand::Close:
                qp.closeSubpath();
                break;
        }
    }
    return qp;
}

void render_object(QPainter& painter, const core::Document& doc, core::ObjectId id) {
    const core::SceneObject* obj = doc.find_object(id);
    if (obj == nullptr || !obj->visible) {
        return;
    }

    painter.save();
    if (!obj->transform.is_identity()) {
        const auto& t = obj->transform;
        painter.setTransform(QTransform(t.a, t.b, t.c, t.d, t.e, t.f), true);
    }
    if (obj->style.opacity < 1.0) {
        painter.setOpacity(painter.opacity() * std::clamp(obj->style.opacity, 0.0, 1.0));
    }

    if (const auto* grp = std::get_if<core::GroupGeometry>(&obj->geometry)) {
        for (const core::ObjectId child_id : grp->children) {
            render_object(painter, doc, child_id);
        }
        painter.restore();
        return;
    }

    painter.setRenderHint(QPainter::Antialiasing, !obj->style.shape_rendering_crisp);

    const core::Rect bounds = obj->local_bounds();
    painter.setBrush(make_brush(obj->style.fill, doc, bounds, obj->style.fill_opacity));
    painter.setPen(make_pen(obj->style, doc, bounds));

    if (const auto* rect = std::get_if<core::RectGeometry>(&obj->geometry)) {
        if (rect->rx > 0.0 || rect->ry > 0.0) {
            painter.drawRoundedRect(QRectF(rect->x, rect->y, rect->width, rect->height), rect->rx,
                                    rect->ry);
        } else {
            painter.drawRect(QRectF(rect->x, rect->y, rect->width, rect->height));
        }
    } else if (const auto* ell = std::get_if<core::EllipseGeometry>(&obj->geometry)) {
        painter.drawEllipse(QPointF(ell->cx, ell->cy), ell->rx, ell->ry);
    } else if (const auto* path = std::get_if<core::PathData>(&obj->geometry)) {
        painter.drawPath(build_qpainter_path(*path, obj->style.fill_rule));
    }

    painter.restore();
}

}  // namespace

core::Expected<trace::ImageBuffer> load_raster_image(const std::filesystem::path& path,
                                                     std::uint32_t max_dimension) {
    if (path.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Image path is empty"});
    }
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec) {
        return core::Unexpected(
            core::Error{core::ErrorCode::NotFound, "Image file not found: " + path.string()});
    }
    const std::uintmax_t file_size = std::filesystem::file_size(path, ec);
    if (ec || file_size > kMaxRasterFileBytes) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "Raster image file exceeds size limit"});
    }

    QImageReader reader(QString::fromStdString(path.string()));
    const QSize sz = reader.size();
    if (sz.isValid()) {
        if (sz.width() <= 0 || sz.height() <= 0 ||
            static_cast<std::uint32_t>(sz.width()) > max_dimension ||
            static_cast<std::uint32_t>(sz.height()) > max_dimension) {
            return core::Unexpected(core::Error{core::ErrorCode::LimitExceeded,
                                                "Raster image dimensions exceed limit"});
        }
    }

    QImage img = reader.read();
    if (img.isNull()) {
        return core::Unexpected(core::Error{
            core::ErrorCode::ParseError,
            "Failed to decode raster image: " + reader.errorString().toStdString()});
    }

    if (static_cast<std::uint32_t>(img.width()) > max_dimension ||
        static_cast<std::uint32_t>(img.height()) > max_dimension) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "Raster image dimensions exceed limit"});
    }

    QImage rgba_img = img.convertToFormat(QImage::Format_RGBA8888);
    const auto w = static_cast<std::uint32_t>(rgba_img.width());
    const auto h = static_cast<std::uint32_t>(rgba_img.height());
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(w) * h * 4U);
    for (std::uint32_t y = 0; y < h; ++y) {
        const uchar* scan = rgba_img.constScanLine(static_cast<int>(y));
        std::memcpy(buf.data() + static_cast<std::size_t>(y) * w * 4U, scan,
                    static_cast<std::size_t>(w) * 4U);
    }

    return trace::ImageBuffer::from_rgba(w, h, std::move(buf));
}

void render_to_painter(QPainter& painter, const core::Document& doc) {
    render_object(painter, doc, doc.root_id());
}

core::Expected<void> save_png(const trace::ImageBuffer& image, const std::filesystem::path& path) {
    if (image.empty() || path.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Invalid image or output path"});
    }

    std::error_code ec;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return core::Unexpected(
                core::Error{core::ErrorCode::IoError, "Cannot create output directory"});
        }
    }

    QImage qimg(image.data().data(), static_cast<int>(image.width()),
                static_cast<int>(image.height()), static_cast<qsizetype>(image.width() * 4U),
                QImage::Format_RGBA8888);

    std::filesystem::path tmp = path;
    tmp += ".tmp.png";
    if (!qimg.save(QString::fromStdString(tmp.string()), "PNG")) {
        std::filesystem::remove(tmp, ec);
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to encode PNG file"});
    }

    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return core::Unexpected(
            core::Error{core::ErrorCode::IoError, "Failed to atomically write PNG file"});
    }
    return {};
}

core::Expected<trace::ImageBuffer> render_document(const core::Document& doc, std::uint32_t width,
                                                   std::uint32_t height,
                                                   core::Color background) {
    const std::uint32_t target_w =
        (width > 0U) ? width : static_cast<std::uint32_t>(std::max(1.0, std::round(doc.width())));
    const std::uint32_t target_h =
        (height > 0U) ? height : static_cast<std::uint32_t>(std::max(1.0, std::round(doc.height())));

    if (target_w > trace::ImageBuffer::kMaxDimension ||
        target_h > trace::ImageBuffer::kMaxDimension) {
        return core::Unexpected(
            core::Error{core::ErrorCode::LimitExceeded, "Render dimensions exceed limit"});
    }

    QImage canvas(static_cast<int>(target_w), static_cast<int>(target_h),
                  QImage::Format_ARGB32_Premultiplied);
    canvas.fill(to_qcolor(background));

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const auto& vb = doc.view_box();
    if (vb.width > 0.0 && vb.height > 0.0) {
        const double sx = static_cast<double>(target_w) / vb.width;
        const double sy = static_cast<double>(target_h) / vb.height;
        painter.scale(sx, sy);
        painter.translate(-vb.min_x, -vb.min_y);
    }

    render_object(painter, doc, doc.root_id());
    painter.end();

    QImage rgba_img = canvas.convertToFormat(QImage::Format_RGBA8888);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(target_w) * target_h * 4U);
    for (std::uint32_t y = 0; y < target_h; ++y) {
        const uchar* scan = rgba_img.constScanLine(static_cast<int>(y));
        std::memcpy(buf.data() + static_cast<std::size_t>(y) * target_w * 4U, scan,
                    static_cast<std::size_t>(target_w) * 4U);
    }
    return trace::ImageBuffer::from_rgba(target_w, target_h, std::move(buf));
}

core::Expected<double> compute_ssim(const trace::ImageBuffer& reference,
                                    const trace::ImageBuffer& candidate) {
    if (reference.empty() || candidate.empty()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Cannot compute SSIM on empty image"});
    }
    if (reference.width() != candidate.width() || reference.height() != candidate.height()) {
        return core::Unexpected(
            core::Error{core::ErrorCode::InvalidArgument, "Images must have identical dimensions"});
    }

    const std::uint32_t w = reference.width();
    const std::uint32_t h = reference.height();
    const std::vector<std::uint8_t> lum_a = reference.to_luminance();
    const std::vector<std::uint8_t> lum_b = candidate.to_luminance();

    constexpr double kC1 = 6.5025;    // (0.01 * 255)^2
    constexpr double kC2 = 58.5225;   // (0.03 * 255)^2

    const std::uint32_t win = std::min<std::uint32_t>(8U, std::min(w, h));
    const std::uint32_t step = std::max<std::uint32_t>(1U, win / 2U);

    double sum_ssim = 0.0;
    std::size_t blocks = 0;

    for (std::uint32_t y = 0; y + win <= h; y += step) {
        for (std::uint32_t x = 0; x + win <= w; x += step) {
            const double n = static_cast<double>(win * win);
            double sum_a = 0.0;
            double sum_b = 0.0;
            for (std::uint32_t dy = 0; dy < win; ++dy) {
                for (std::uint32_t dx = 0; dx < win; ++dx) {
                    const std::size_t idx = static_cast<std::size_t>(y + dy) * w + (x + dx);
                    sum_a += static_cast<double>(lum_a[idx]);
                    sum_b += static_cast<double>(lum_b[idx]);
                }
            }
            const double mu_a = sum_a / n;
            const double mu_b = sum_b / n;

            double var_a = 0.0;
            double var_b = 0.0;
            double cov_ab = 0.0;
            for (std::uint32_t dy = 0; dy < win; ++dy) {
                for (std::uint32_t dx = 0; dx < win; ++dx) {
                    const std::size_t idx = static_cast<std::size_t>(y + dy) * w + (x + dx);
                    const double da = static_cast<double>(lum_a[idx]) - mu_a;
                    const double db = static_cast<double>(lum_b[idx]) - mu_b;
                    var_a += da * da;
                    var_b += db * db;
                    cov_ab += da * db;
                }
            }
            var_a /= n;
            var_b /= n;
            cov_ab /= n;

            const double num = (2.0 * mu_a * mu_b + kC1) * (2.0 * cov_ab + kC2);
            const double den = (mu_a * mu_a + mu_b * mu_b + kC1) * (var_a + var_b + kC2);
            sum_ssim += (den > 1e-12) ? (num / den) : 1.0;
            ++blocks;
        }
    }

    if (blocks == 0) {
        return 1.0;
    }
    return std::clamp(sum_ssim / static_cast<double>(blocks), 0.0, 1.0);
}

}  // namespace ichnos::render
