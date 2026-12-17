#include "ichnos/gui/batch_trace.hpp"
#include "ichnos/gui/main_window.hpp"

#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QDockWidget>
#include <QStandardPaths>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSignalBlocker>
#include <QThread>
#include <QMimeData>
#include <QPainterPath>
#include <QStatusBar>
#include <QUrl>

#include "icons.hpp"
#include "ichnos/gui/preferences_dialog.hpp"
#include "ichnos/gui/settings.hpp"
#include "ichnos/render/render.hpp"
#include "ichnos/svg/svg_io.hpp"
#include "ichnos/trace/analyze.hpp"
#include "ichnos/trace/trace.hpp"

namespace ichnos::gui {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setAcceptDrops(true);
    resize(1280, 820);
    setup_ui();
    setup_actions();
    apply_preferences(load_preferences());
    update_title();

    autosave_timer_ = new QTimer(this);
    autosave_timer_->setInterval(30000);
    connect(autosave_timer_, &QTimer::timeout, this, [this]() {
        // Autosave named documents next to the file and unsaved work to the
        // per-user draft slot, so a crash never loses the current edit.
        const std::filesystem::path target = current_path_.empty() ? draft_path() : current_path_;
        if (dirty_) {
            (void)svg::write_autosave(doc_, target);
        }
    });
    autosave_timer_->start();

    offer_draft_recovery();
}

std::filesystem::path MainWindow::draft_path() const {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (base.isEmpty()) {
        return std::filesystem::temp_directory_path() / "ichnos-draft.svg";
    }
    const std::filesystem::path dir = std::filesystem::path(base.toStdString()) / "drafts";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir / "unsaved.svg";
}

void MainWindow::offer_draft_recovery() {
    const auto draft = draft_path();
    if (!svg::has_autosave(draft)) {
        return;
    }
    const auto choice = QMessageBox::question(
        this, tr("Recover Unsaved Work"),
        tr("An unsaved draft from a previous session was found. Recover it?"));
    if (choice != QMessageBox::Yes) {
        (void)svg::clear_autosave(draft);
        return;
    }
    auto res = svg::load_svg_file(svg::autosave_path_for(draft));
    if (!res) {
        QMessageBox::warning(this, tr("Recovery Failed"),
                             QString::fromStdString(res.error().message));
        return;
    }
    doc_ = std::move(res->document);
    history_.clear();
    current_path_.clear();
    dirty_ = true;
    show_editor();
    hint_label_->setText(tr("Recovered unsaved draft"));
}

void MainWindow::on_copy_svg() {
    auto svg_res = svg::write_svg(doc_);
    if (!svg_res) {
        QMessageBox::warning(this, tr("Copy Failed"), QString::fromStdString(svg_res.error().message));
        return;
    }
    QGuiApplication::clipboard()->setText(QString::fromStdString(*svg_res));
    hint_label_->setText(tr("SVG copied to the clipboard (%1 bytes)").arg(svg_res->size()));
}

void MainWindow::on_paste_svg() {
    const QString text = QGuiApplication::clipboard()->text();
    if (text.isEmpty()) {
        hint_label_->setText(tr("The clipboard has no SVG text"));
        return;
    }
    auto res = svg::parse_svg(text.toStdString());
    if (!res) {
        QMessageBox::warning(this, tr("Paste Failed"), QString::fromStdString(res.error().message));
        return;
    }
    doc_ = std::move(res->document);
    history_.clear();
    current_path_.clear();
    dirty_ = true;
    show_editor();
    sync_after_edit();
    hint_label_->setText(tr("SVG pasted from the clipboard"));
}

void MainWindow::on_paste_image() {
    const QImage image = QGuiApplication::clipboard()->image();
    if (image.isNull()) {
        hint_label_->setText(tr("The clipboard has no image"));
        return;
    }
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    const int iw = rgba.width();
    const int ih = rgba.height();
    const auto w = static_cast<std::uint32_t>(iw);
    const auto h = static_cast<std::uint32_t>(ih);
    std::vector<std::uint8_t> buffer(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4U);
    for (std::uint32_t y = 0; y < h; ++y) {
        std::memcpy(buffer.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4U,
                    rgba.constScanLine(static_cast<int>(y)), static_cast<std::size_t>(w) * 4U);
    }
    auto buf_res = trace::ImageBuffer::from_rgba(w, h, std::move(buffer));
    if (!buf_res) {
        QMessageBox::warning(this, tr("Paste Failed"), QString::fromStdString(buf_res.error().message));
        return;
    }
    right_tabs_->setCurrentWidget(trace_panel_);
    trace_panel_->set_source_image(std::move(*buf_res));
    hint_label_->setText(tr("Image pasted from the clipboard"));
}


void MainWindow::on_batch_trace() {
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Vectorize Folder"));
    if (dir.isEmpty()) {
        return;
    }
    const QDir base(dir);
    QStringList files;
    const QStringList filters = {"*.png", "*.jpg", "*.jpeg", "*.bmp", "*.webp",
                                 "*.PNG", "*.JPG", "*.JPEG", "*.BMP", "*.WEBP"};
    for (const auto& info : base.entryInfoList(filters, QDir::Files, QDir::Name)) {
        files.append(info.absoluteFilePath());
    }
    if (files.isEmpty()) {
        QMessageBox::information(this, tr("Vectorize Folder"),
                                 tr("No PNG, JPG, BMP or WebP images in that folder."));
        return;
    }

    const int file_count = static_cast<int>(files.size());
    auto* progress = new QProgressDialog(tr("Vectorizing %1 of %2...").arg(0).arg(file_count),
                                         tr("Cancel"), 0, file_count, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setValue(0);

    std::vector<std::string> paths;
    paths.reserve(static_cast<std::size_t>(files.size()));
    for (const QString& f : files) {
        paths.push_back(f.toStdString());
    }
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    auto rows = std::make_shared<std::vector<BatchRow>>();
    auto worker = std::make_shared<std::thread>([this, paths, rows, cancel]() {
        *rows = run_batch_trace(paths, *cancel, nullptr);
        QMetaObject::invokeMethod(this, [this, rows]() { show_batch_report(*rows); },
                                  Qt::QueuedConnection);
    });
    connect(progress, &QProgressDialog::canceled, this, [cancel]() {
        cancel->store(true, std::memory_order_relaxed);
    });
    QTimer::singleShot(50, this, [this, progress, cancel, worker, files]() {
        // Drive the dialog from the GUI thread while the worker runs.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::hours(2);
        while (std::chrono::steady_clock::now() < deadline) {
            QCoreApplication::processEvents();
            if (progress->wasCanceled()) {
                break;
            }
            if (progress->maximum() <= static_cast<int>(files.size()) &&
                progress->value() >= progress->maximum()) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (worker->joinable()) {
            worker->join();
        }
        progress->deleteLater();
    });
}

void MainWindow::show_batch_report(const std::vector<BatchRow>& rows) {
    QString report = tr("File | Type | Nodes | Colours | Bytes | IoU | SSIM") + "\n";
    std::size_t ok_count = 0;
    for (const auto& row : rows) {
        if (!row.ok) {
            report += QString::fromStdString(row.file) + " | FAILED | " +
                       QString::fromStdString(row.error) + "\n";
            continue;
        }
        ++ok_count;
        report += QString("%1 | %2 | %3 | %4 | %5 | %6 | %7\n")
                       .arg(QString::fromStdString(row.file))
                       .arg(QString::fromStdString(row.type))
                       .arg(static_cast<int>(row.nodes))
                       .arg(static_cast<int>(row.colors))
                       .arg(static_cast<int>(row.bytes))
                       .arg(row.iou, 0, 'f', 3)
                       .arg(row.ssim, 0, 'f', 3);
    }
    auto* box = new QMessageBox(this);
    box->setWindowTitle(tr("Vectorize Folder"));
    box->setText(tr("Vectorized %1 of %2 images.")
                            .arg(static_cast<int>(ok_count))
                            .arg(static_cast<int>(rows.size())));
    box->setDetailedText(report);
    box->exec();
    hint_label_->setText(tr("Batch vectorization finished: %1 SVGs written next to the sources.")
                                     .arg(static_cast<int>(ok_count)));
}

void MainWindow::setup_ui() {
    central_stack_ = new QStackedWidget(this);
    welcome_ = new WelcomeWidget(central_stack_);
    canvas_ = new CanvasWidget(central_stack_);
    central_stack_->addWidget(welcome_);
    central_stack_->addWidget(canvas_);
    central_stack_->setCurrentWidget(welcome_);
    setCentralWidget(central_stack_);

    tool_bar_ = new QToolBar(tr("Tools"), this);
    tool_bar_->setMovable(false);
    tool_bar_->setIconSize(QSize(20, 20));
    // Icon-only buttons (tooltips/status tips explain each tool); text-under-icon
    // overflowed the vertical toolbar with 12+ tools.
    addToolBar(Qt::LeftToolBarArea, tool_bar_);

    auto* right_dock = new QDockWidget(tr("Inspector"), this);
    right_dock->setFeatures(QDockWidget::DockWidgetMovable);
    right_dock->setMinimumWidth(std::max(tokens_.panel_width, 340));
    right_tabs_ = new QTabWidget(right_dock);
    right_tabs_->setElideMode(Qt::ElideRight);
    right_tabs_->setIconSize(QSize(18, 18));

    layers_panel_ = new LayersPanel(right_tabs_);
    props_panel_ = new PropertiesPanel(right_tabs_);
    trace_panel_ = new TracePanel(right_tabs_);
    right_tabs_->addTab(layers_panel_, make_tool_icon(ToolIcon::Layers, tokens_.text_primary),
                        tr("Layers"));
    right_tabs_->addTab(props_panel_, make_tool_icon(ToolIcon::Sliders, tokens_.text_primary),
                        tr("Properties"));
    right_tabs_->addTab(trace_panel_, make_tool_icon(ToolIcon::Trace, tokens_.text_primary),
                        tr("Vectorize"));
    right_tabs_->tabBar()->setTabData(0, static_cast<int>(ToolIcon::Layers));
    right_tabs_->tabBar()->setTabData(1, static_cast<int>(ToolIcon::Sliders));
    right_tabs_->tabBar()->setTabData(2, static_cast<int>(ToolIcon::Trace));
    right_tabs_->setTabToolTip(
        0, tr("Layers: every object in the document, topmost first. Click to select on the canvas, "
              "double-click a name to rename, checkbox toggles visibility, right-click for lock, "
              "duplicate or delete."));
    right_tabs_->setTabToolTip(
        1, tr("Properties: name, fill, stroke, opacity, position, size and rotation of the selected object."));
    right_tabs_->setTabToolTip(
        2, tr("Vectorize: turn a raster image (PNG/JPG) into layered SVG paths. "
              "Drop an image into the preview or use File > Trace Image."));
    right_dock->setWidget(right_tabs_);
    addDockWidget(Qt::RightDockWidgetArea, right_dock);

    hint_label_ = new QLabel(tr("Ready"), this);
    zoom_label_ = new QLabel("100%", this);
    statusBar()->addWidget(hint_label_, 1);
    statusBar()->addPermanentWidget(zoom_label_);

    connect(welcome_, &WelcomeWidget::new_document_requested, this, &MainWindow::new_document);
    connect(welcome_, &WelcomeWidget::open_file_requested, this, &MainWindow::on_open_dialog);
    connect(welcome_, &WelcomeWidget::trace_image_requested, this, &MainWindow::on_trace_dialog);

    connect(canvas_, &CanvasWidget::selection_changed, this, [this](core::ObjectId id) {
        layers_panel_->select_object(id);
        props_panel_->set_selected_id(id);
    });
    connect(canvas_, &CanvasWidget::document_modified, this, &MainWindow::sync_after_edit);
    connect(canvas_, &CanvasWidget::text_place_requested, this,
            [this](QPointF doc_point) { insert_text_at(doc_point); });
    connect(canvas_, &CanvasWidget::zoom_changed, this, [this](double z) {
        zoom_label_->setText(QString::number(static_cast<int>(z * 100.0 + 0.5)) + "%");
    });
    connect(canvas_, &CanvasWidget::status_hint, hint_label_, &QLabel::setText);
    connect(canvas_, &CanvasWidget::color_picked, this, [this](core::Color c) {
        hint_label_->setText(tr("Picked color: %1").arg(QString::fromStdString(c.to_hex())));
    });

    connect(layers_panel_, &LayersPanel::object_selected, this, [this](core::ObjectId id) {
        canvas_->set_selected_id(id);
        props_panel_->set_selected_id(id);
    });
    // Layers-panel edits (eye/lock toggles, rename, context-menu actions) must
    // refresh the rows and repaint the canvas like every other edit source:
    // without this the eye/lock icons kept their stale pixmap and a hidden
    // object stayed on screen until the next unrelated paint.
    connect(layers_panel_, &LayersPanel::document_modified, this, &MainWindow::sync_after_edit);
    connect(props_panel_, &PropertiesPanel::document_modified, this, &MainWindow::sync_after_edit);
    connect(props_panel_, &PropertiesPanel::active_fill_changed, canvas_,
            &CanvasWidget::set_active_fill);

    connect(trace_panel_, &TracePanel::trace_finished, this,
            [this](std::size_t nodes, std::size_t colors, std::size_t svg_bytes) {
                hint_label_->setText(tr("Preview ready: %1 nodes, %2 colors, %3 bytes")
                                         .arg(nodes)
                                         .arg(colors)
                                         .arg(svg_bytes));
            });
    connect(trace_panel_, &TracePanel::trace_error, this, [this](const QString& msg) {
        QMessageBox::warning(this, tr("Trace Failed"), msg);
    });
    connect(trace_panel_, &TracePanel::trace_applied, this,
            [this](const core::Document& traced_doc) {
                doc_ = traced_doc;
                history_.clear();
                current_path_.clear();
                dirty_ = true;
                show_editor();
                right_tabs_->setCurrentWidget(layers_panel_);
                hint_label_->setText(tr("Vectorization applied to editor (grouped by color)"));
            });
}

void MainWindow::setup_actions() {
    auto register_action = [this](QAction* act) {
        palette_actions_.push_back(act);
        return act;
    };
    // Attaches a drawn icon plus an explanation (tooltip + status-bar tip).
    auto with_icon = [this](QAction* act, ToolIcon icon, const QString& tip) {
        act->setProperty("toolIcon", static_cast<int>(icon));
        act->setIcon(make_tool_icon(icon, tokens_.text_primary));
        act->setToolTip(tip);
        act->setStatusTip(tip);
        return act;
    };

    // File Menu
    QMenu* file_menu = menuBar()->addMenu(tr("&File"));
    auto* act_new = register_action(with_icon(file_menu->addAction(tr("&New Document"), QKeySequence::New,
                                                         this, &MainWindow::new_document),
                                              ToolIcon::NewDoc, tr("Create a new blank SVG document.")));
    (void)act_new;
    register_action(with_icon(file_menu->addAction(tr("&Open SVG..."), QKeySequence::Open, this,
                                         &MainWindow::on_open_dialog),
                              ToolIcon::Folder, tr("Open an existing SVG file from disk.")));
    register_action(with_icon(file_menu->addAction(tr("&Trace Image..."), QKeySequence(Qt::CTRL | Qt::Key_T),
                                         this, &MainWindow::on_trace_dialog),
                              ToolIcon::Image,
                              tr("Load a raster image (PNG/JPG) and vectorize it in the Vectorize panel.")));
    file_menu->addSeparator();
    register_action(with_icon(
        file_menu->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::on_save),
        ToolIcon::Save, tr("Save the document to its current SVG file.")));
    register_action(with_icon(file_menu->addAction(tr("Save &As..."), QKeySequence::SaveAs, this,
                                         &MainWindow::on_save_as),
                              ToolIcon::SaveAs, tr("Save the document to a new SVG file.")));
    register_action(with_icon(file_menu->addAction(tr("Vectorize &Folder..."), this,
                                         &MainWindow::on_batch_trace),
                              ToolIcon::Folder,
                              tr("Vectorize every image in a folder, one SVG per image.")));
    register_action(with_icon(file_menu->addAction(tr("&Export PNG..."),
                                         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), this,
                                         &MainWindow::on_export_png),
                              ToolIcon::Export,
                              tr("Render the document and save it as a PNG raster image.")));
    file_menu->addSeparator();
    register_action(with_icon(
        file_menu->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close),
        ToolIcon::Quit, tr("Quit Ichnos (unsaved changes prompt first).")));

    // Edit Menu
    QMenu* edit_menu = menuBar()->addMenu(tr("&Edit"));
    act_undo_ = register_action(with_icon(
        edit_menu->addAction(tr("&Undo"), QKeySequence::Undo, this, &MainWindow::on_undo),
        ToolIcon::Undo, tr("Undo the last edit.")));
    act_redo_ = register_action(with_icon(
        edit_menu->addAction(tr("&Redo"), QKeySequence::Redo, this, &MainWindow::on_redo),
        ToolIcon::Redo, tr("Redo the last undone edit.")));
    act_undo_->setEnabled(false);
    act_redo_->setEnabled(false);
    edit_menu->addSeparator();
    register_action(with_icon(edit_menu->addAction(tr("&Copy"), QKeySequence::Copy, this, &MainWindow::on_copy),
                              ToolIcon::Copy, tr("Copy the selected object to the clipboard.")));
    register_action(with_icon(edit_menu->addAction(tr("&Paste"), QKeySequence::Paste, this, &MainWindow::on_paste),
                              ToolIcon::Paste, tr("Paste the clipboard object into the document.")));
    register_action(with_icon(edit_menu->addAction(tr("D&uplicate"), QKeySequence(Qt::CTRL | Qt::Key_D), this,
                                         &MainWindow::on_duplicate),
                              ToolIcon::Duplicate, tr("Duplicate the selected object.")));
    edit_menu->addSeparator();
    register_action(with_icon(edit_menu->addAction(tr("Copy &SVG"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C),
                                         this, &MainWindow::on_copy_svg),
                              ToolIcon::Copy, tr("Copy the selected object as SVG markup.")));
    register_action(with_icon(edit_menu->addAction(tr("&Paste SVG"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V),
                                         this, &MainWindow::on_paste_svg),
                              ToolIcon::Paste, tr("Paste SVG markup from the clipboard as a new object.")));
    register_action(with_icon(edit_menu->addAction(tr("Paste &Image to Vectorize"),
                                         QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I),
                                         this, &MainWindow::on_paste_image),
                              ToolIcon::Image,
                              tr("Send a clipboard image straight to the Vectorize panel.")));
    edit_menu->addSeparator();
    act_delete_ = register_action(with_icon(edit_menu->addAction(tr("&Delete Selected"),
                                                       QKeySequence::Delete, this,
                                                       &MainWindow::on_delete_selected),
                              ToolIcon::Trash, tr("Delete the selected object (undoable).")));
    edit_menu->addSeparator();
    register_action(with_icon(edit_menu->addAction(tr("Command &Palette..."),
                                         QKeySequence(Qt::CTRL | Qt::Key_K), this,
                                         &MainWindow::on_command_palette),
                              ToolIcon::Terminal,
                              tr("Search and run any command by typing its name.")));
    edit_menu->addSeparator();
    register_action(with_icon(edit_menu->addAction(tr("&Preferences..."),
                                         QKeySequence(Qt::CTRL | Qt::Key_Comma), this,
                                         &MainWindow::on_preferences),
                              ToolIcon::Sliders,
                              tr("Snap, appearance and language settings.")));

    // View Menu
    QMenu* view_menu = menuBar()->addMenu(tr("&View"));
    act_zoom_fit_ = register_action(with_icon(
        view_menu->addAction(tr("Zoom to &Fit"), QKeySequence(Qt::CTRL | Qt::Key_0), this,
                             [this]() { canvas_->zoom_to_fit(); }),
        ToolIcon::ZoomFit, tr("Fit the whole document in the canvas window.")));
    auto* act_snap = register_action(with_icon(
        view_menu->addAction(tr("Snap to &Grid"), QKeySequence(Qt::CTRL | Qt::Key_G)),
        ToolIcon::Grid,
        tr("Snap drawing and dragging to the grid (within a few pixels).")));
    act_snap_grid_ = act_snap;
    act_snap->setCheckable(true);
    connect(act_snap, &QAction::toggled, this, [this](bool on) {
        canvas_->set_snap_to_grid(on);
        Preferences prefs = load_preferences();
        prefs.grid_enabled = on;
        save_preferences(prefs);
    });
    auto* act_snap_objects = register_action(with_icon(
        view_menu->addAction(tr("Snap to &Objects"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G)),
        ToolIcon::Crosshair,
        tr("While dragging an object, snap its edges and center to other objects and show smart guides.")));
    act_snap_objects_ = act_snap_objects;
    act_snap_objects->setCheckable(true);
    connect(act_snap_objects, &QAction::toggled, this, [this](bool on) {
        canvas_->set_snap_objects(on);
        Preferences prefs = load_preferences();
        prefs.objects_enabled = on;
        save_preferences(prefs);
    });

    act_toggle_theme_ = register_action(with_icon(
        view_menu->addAction(tr("Toggle Dark/Light &Theme"), this, [this]() {
            const ThemeMode next = theme_mode_ == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::Dark;
            Preferences prefs = load_preferences();
            prefs.theme = next == ThemeMode::Light ? QStringLiteral("light") : QStringLiteral("dark");
            save_preferences(prefs);
            apply_theme(next);
        }),
        ToolIcon::Theme, tr("Switch between the dark and light interface themes.")));

    // AI Menu (optional, disabled by default)
    QMenu* ai_menu = menuBar()->addMenu(tr("&AI"));
    register_action(with_icon(ai_menu->addAction(tr("&Manage Offline Models..."), this, [this]() {
        ManageModelsDialog dlg(this);
        dlg.exec();
    }),
                              ToolIcon::Sparkles,
                              tr("Optional offline AI models (ONNX Runtime). The editor and tracer work "
                                 "fully without them; this only manages downloads and checksums.")));

    // Object Menu (Booleans, Align, Mirror)
    QMenu* obj_menu = menuBar()->addMenu(tr("&Object"));
    register_action(with_icon(obj_menu->addAction(tr("Boolean &Union"), this,
                                        [this]() { on_boolean_op("union"); }),
                              ToolIcon::Union,
                              tr("Select an object, Shift-click a second one, then merge both into one shape.")));
    register_action(with_icon(obj_menu->addAction(tr("Boolean &Subtract"), this,
                                        [this]() { on_boolean_op("subtract"); }),
                              ToolIcon::Subtract,
                              tr("Cut the Shift-clicked shape out of the selected one.")));
    register_action(with_icon(obj_menu->addAction(tr("Boolean &Intersect"), this,
                                        [this]() { on_boolean_op("intersect"); }),
                              ToolIcon::Intersect,
                              tr("Keep only where the two selected shapes overlap.")));
    register_action(with_icon(obj_menu->addAction(tr("Boolean E&xclude (XOR)"), this,
                                        [this]() { on_boolean_op("xor"); }),
                              ToolIcon::Xor,
                              tr("Keep the parts covered by exactly one of the two shapes.")));
    obj_menu->addSeparator();
    register_action(with_icon(obj_menu->addAction(tr("Align &Center on Canvas"), this,
                                        &MainWindow::on_align_center),
                              ToolIcon::AlignCenter,
                              tr("Center the selected object on the artboard.")));
    register_action(with_icon(obj_menu->addAction(tr("Mirror &Horizontal"), this,
                                        [this]() { on_mirror(true); }),
                              ToolIcon::MirrorH,
                              tr("Flip the selected object left-right around its own center.")));
    register_action(with_icon(obj_menu->addAction(tr("Mirror &Vertical"), this,
                                        [this]() { on_mirror(false); }),
                              ToolIcon::MirrorV,
                              tr("Flip the selected object top-bottom around its own center.")));
    obj_menu->addSeparator();
    register_action(with_icon(obj_menu->addAction(tr("&Group Selected"), this,
                                        &MainWindow::on_group_selected),
                              ToolIcon::Group,
                              tr("Group the selected object and the Shift-clicked second object.")));
    register_action(with_icon(obj_menu->addAction(tr("&Ungroup"), this,
                                        &MainWindow::on_ungroup_selected),
                              ToolIcon::Ungroup,
                              tr("Dissolve the selected group into its members.")));
    obj_menu->addSeparator();
    register_action(with_icon(obj_menu->addAction(tr("Bring to &Front"), this,
                                        [this]() { on_reorder(true); }),
                              ToolIcon::Front,
                              tr("Draw the selected object above all others.")));
    register_action(with_icon(obj_menu->addAction(tr("Send to &Back"), this,
                                        [this]() { on_reorder(false); }),
                              ToolIcon::Back,
                              tr("Draw the selected object below all others.")));
    obj_menu->addSeparator();
    register_action(with_icon(obj_menu->addAction(tr("Insert &Text (as Curves)..."), this,
                                        &MainWindow::on_insert_text),
                              ToolIcon::Text,
                              tr("Type text and insert it as outlined curve paths (no font needed later).")));

    // Tools
    tool_group_ = new QActionGroup(this);
    auto make_tool = [&](const QString& text, const QKeySequence& key, ToolMode mode) {
        QAction* act = new QAction(text, this);
        act->setCheckable(true);
        act->setShortcut(key);
        switch (mode) {
            case ToolMode::Select:
                act->setToolTip(tr("Select (V): click objects to select; drag to move, corners/edges to resize, top circle to rotate."));
                break;
            case ToolMode::Rect:
                act->setToolTip(tr("Rectangle (R): drag to draw; hold Shift for a square."));
                break;
            case ToolMode::Ellipse:
                act->setToolTip(tr("Ellipse (E): drag to draw; hold Shift for a circle."));
                break;
            case ToolMode::Line:
                act->setToolTip(tr("Line (L): drag to draw a straight segment; hold Shift to snap to 45° steps."));
                break;
            case ToolMode::Pen:
                act->setToolTip(tr("Pen (P): click for corner points, drag for curves; double-click or Enter to finish."));
                break;
            case ToolMode::NodeEdit:
                act->setToolTip(tr("Node Edit (N): drag anchor points and Bezier handles of the selected path."));
                break;
            case ToolMode::Eyedropper:
                act->setToolTip(tr("Eyedropper (I): click anywhere to pick that color for new shapes."));
                break;
            case ToolMode::Hand:
                act->setToolTip(tr("Hand (H): drag to pan the canvas (Space works with any tool)."));
                break;
            case ToolMode::Zoom:
                act->setToolTip(tr("Zoom (Z): click to zoom in, Alt+click to zoom out."));
                break;
            case ToolMode::Text:
                act->setToolTip(tr("Text (T): click on the canvas, then type — inserted as curves."));
                break;
            case ToolMode::Freehand:
                act->setToolTip(tr("Freehand (B): drag to draw a freehand stroke."));
                break;
            case ToolMode::Polygon:
                act->setToolTip(tr("Polygon (Y): drag to draw a hexagon (Shift keeps it regular)."));
                break;
        }
        act->setStatusTip(act->toolTip());
        tool_group_->addAction(act);
        tool_bar_->addAction(act);
        register_action(act);
        connect(act, &QAction::triggered, this, [this, mode]() { canvas_->set_tool(mode); });
        return act;
    };

    act_select_ = make_tool(tr("Select (V)"), QKeySequence(Qt::Key_V), ToolMode::Select);
    act_hand_ = make_tool(tr("Hand (H)"), QKeySequence(Qt::Key_H), ToolMode::Hand);
    act_zoom_tool_ = make_tool(tr("Zoom (Z)"), QKeySequence(Qt::Key_Z), ToolMode::Zoom);
    tool_bar_->addSeparator();
    act_rect_ = make_tool(tr("Rectangle (R)"), QKeySequence(Qt::Key_R), ToolMode::Rect);
    act_ellipse_ = make_tool(tr("Ellipse (E)"), QKeySequence(Qt::Key_E), ToolMode::Ellipse);
    act_polygon_ = make_tool(tr("Polygon (Y)"), QKeySequence(Qt::Key_Y), ToolMode::Polygon);
    act_line_ = make_tool(tr("Line (L)"), QKeySequence(Qt::Key_L), ToolMode::Line);
    act_freehand_ = make_tool(tr("Freehand (B)"), QKeySequence(Qt::Key_B), ToolMode::Freehand);
    tool_bar_->addSeparator();
    act_pen_ = make_tool(tr("Pen (P)"), QKeySequence(Qt::Key_P), ToolMode::Pen);
    act_node_ = make_tool(tr("Node Edit (N)"), QKeySequence(Qt::Key_N), ToolMode::NodeEdit);
    act_text_ = make_tool(tr("Text (T)"), QKeySequence(Qt::Key_T), ToolMode::Text);
    tool_bar_->addSeparator();
    act_eyedropper_ =
        make_tool(tr("Eyedropper (I)"), QKeySequence(Qt::Key_I), ToolMode::Eyedropper);

    act_select_->setChecked(true);
    tool_bar_->addSeparator();
    tool_bar_->addAction(act_zoom_fit_);
    tool_bar_->addAction(act_toggle_theme_);
}

void MainWindow::apply_theme(ThemeMode mode) {
    theme_mode_ = mode;
    tokens_ = DesignTokens::for_theme(mode);
    qApp->setStyleSheet(build_stylesheet(tokens_));
    canvas_->set_tokens(tokens_);

    const QColor ic = tokens_.text_primary;
    act_select_->setIcon(make_tool_icon(ToolIcon::Select, ic));
    act_rect_->setIcon(make_tool_icon(ToolIcon::Rect, ic));
    act_ellipse_->setIcon(make_tool_icon(ToolIcon::Ellipse, ic));
    act_line_->setIcon(make_tool_icon(ToolIcon::Line, ic));
    act_pen_->setIcon(make_tool_icon(ToolIcon::Pen, ic));
    act_node_->setIcon(make_tool_icon(ToolIcon::NodeEdit, ic));
    act_eyedropper_->setIcon(make_tool_icon(ToolIcon::Eyedropper, ic));
    act_hand_->setIcon(make_tool_icon(ToolIcon::Hand, ic));
    act_zoom_tool_->setIcon(make_tool_icon(ToolIcon::Zoom, ic));
    act_text_->setIcon(make_tool_icon(ToolIcon::Text, ic));
    act_freehand_->setIcon(make_tool_icon(ToolIcon::Freehand, ic));
    act_polygon_->setIcon(make_tool_icon(ToolIcon::Polygon, ic));
    act_zoom_fit_->setIcon(make_tool_icon(ToolIcon::ZoomFit, ic));
    act_toggle_theme_->setIcon(make_tool_icon(ToolIcon::Theme, ic));
    for (QAction* act : findChildren<QAction*>()) {
        const QVariant icon_kind = act->property("toolIcon");
        if (icon_kind.isValid()) {
            act->setIcon(make_tool_icon(static_cast<ToolIcon>(icon_kind.toInt()), ic));
        }
    }
    if (right_tabs_ != nullptr) {
        for (int i = 0; i < right_tabs_->count(); ++i) {
            const QVariant icon_kind = right_tabs_->tabBar()->tabData(i);
            if (icon_kind.isValid()) {
                right_tabs_->setTabIcon(i, make_tool_icon(static_cast<ToolIcon>(icon_kind.toInt()), ic));
            }
        }
    }
}

void MainWindow::apply_preferences(const Preferences& prefs) {
    canvas_->set_snap_to_grid(prefs.grid_enabled);
    canvas_->set_grid_step(prefs.grid_size);
    canvas_->set_snap_objects(prefs.objects_enabled);
    canvas_->set_snap_tolerance_px(prefs.object_tolerance_px);
    if (act_snap_grid_ != nullptr && act_snap_objects_ != nullptr) {
        const QSignalBlocker block_grid(act_snap_grid_);
        const QSignalBlocker block_objects(act_snap_objects_);
        act_snap_grid_->setChecked(prefs.grid_enabled);
        act_snap_objects_->setChecked(prefs.objects_enabled);
    }
    apply_theme(prefs.theme == QStringLiteral("light") ? ThemeMode::Light : ThemeMode::Dark);
}

void MainWindow::on_preferences() {
    PreferencesDialog dialog(this);
    connect(&dialog, &PreferencesDialog::settings_changed, this,
            [this]() { apply_preferences(load_preferences()); });
    dialog.exec();
}

void MainWindow::show_editor() {
    central_stack_->setCurrentWidget(canvas_);
    canvas_->set_document(&doc_, &history_);
    layers_panel_->set_document(&doc_, &history_);
    props_panel_->set_document(&doc_, &history_);
    act_undo_->setEnabled(history_.can_undo());
    act_redo_->setEnabled(history_.can_redo());
    update_title();
}

void MainWindow::new_document() {
    doc_ = core::Document{};
    doc_.set_dimensions(512.0, 512.0, {0.0, 0.0, 512.0, 512.0});
    history_.clear();
    current_path_.clear();
    dirty_ = false;
    show_editor();
}

void MainWindow::open_svg_file(const std::filesystem::path& path) {
    std::filesystem::path load_target = path;
    if (svg::has_autosave(path)) {
        const auto choice = QMessageBox::question(
            this, tr("Recover Autosave"),
            tr("An autosave recovery file was found for this document. Recover it?"));
        if (choice == QMessageBox::Yes) {
            load_target = svg::autosave_path_for(path);
        }
    }

    auto res = svg::load_svg_file(load_target);
    if (!res) {
        QMessageBox::warning(this, tr("Open Failed"),
                             QString::fromStdString(res.error().message));
        return;
    }
    doc_ = std::move(res->document);
    history_.clear();
    current_path_ = path;
    dirty_ = false;
    show_editor();
    if (!res->warnings.empty()) {
        hint_label_->setText(
            tr("Opened with %1 security sanitization warning(s)").arg(res->warnings.size()));
    }
}

void MainWindow::open_raster_for_trace(const std::filesystem::path& path) {
    auto img_res = render::load_raster_image(path);
    if (!img_res) {
        QMessageBox::warning(this, tr("Load Image Failed"),
                             QString::fromStdString(img_res.error().message));
        return;
    }
    right_tabs_->setCurrentWidget(trace_panel_);
    trace_panel_->set_source_image(std::move(*img_res));
    hint_label_->setText(tr("Tracing %1...").arg(QString::fromStdString(path.filename().string())));
}

void MainWindow::sync_after_edit() {
    dirty_ = true;
    layers_panel_->refresh();
    layers_panel_->select_object(canvas_->selected_id());
    props_panel_->refresh();
    canvas_->update();
    act_undo_->setEnabled(history_.can_undo());
    act_redo_->setEnabled(history_.can_redo());
    update_title();
}

void MainWindow::update_title() {
    QString name = current_path_.empty() ? tr("Untitled.svg")
                                         : QString::fromStdString(current_path_.filename().string());
    if (dirty_) {
        name += "*";
    }
    setWindowTitle(name + " — Ichnos");
}

void MainWindow::on_open_dialog() {
    const QString file =
        QFileDialog::getOpenFileName(this, tr("Open SVG"), {}, tr("SVG Files (*.svg)"));
    if (!file.isEmpty()) {
        open_svg_file(std::filesystem::path(file.toStdString()));
    }
}

void MainWindow::on_trace_dialog() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Trace Raster Image"), {}, tr("Images (*.png *.jpg *.jpeg *.bmp *.webp)"));
    if (!file.isEmpty()) {
        open_raster_for_trace(std::filesystem::path(file.toStdString()));
    }
}

void MainWindow::on_save() {
    if (current_path_.empty()) {
        on_save_as();
        return;
    }
    auto res = svg::save_svg_file(doc_, current_path_);
    if (!res) {
        QMessageBox::warning(this, tr("Save Failed"), QString::fromStdString(res.error().message));
        return;
    }
    (void)svg::clear_autosave(current_path_);
    dirty_ = false;
    update_title();
    hint_label_->setText(tr("Saved %1").arg(QString::fromStdString(current_path_.string())));
}

void MainWindow::on_save_as() {
    const QString file =
        QFileDialog::getSaveFileName(this, tr("Save SVG As"), "drawing.svg", tr("SVG Files (*.svg)"));
    if (file.isEmpty()) {
        return;
    }
    current_path_ = std::filesystem::path(file.toStdString());
    on_save();
    (void)svg::clear_autosave(draft_path());
}

void MainWindow::on_export_png() {
    const QString file =
        QFileDialog::getSaveFileName(this, tr("Export PNG"), "export.png", tr("PNG Images (*.png)"));
    if (file.isEmpty()) {
        return;
    }
    auto img = render::render_document(doc_);
    if (!img) {
        QMessageBox::warning(this, tr("Export Failed"), QString::fromStdString(img.error().message));
        return;
    }
    auto save_res = render::save_png(*img, std::filesystem::path(file.toStdString()));
    if (!save_res) {
        QMessageBox::warning(this, tr("Export Failed"),
                             QString::fromStdString(save_res.error().message));
        return;
    }
    hint_label_->setText(tr("Exported PNG to %1").arg(file));
}

void MainWindow::on_undo() {
    if (history_.undo(doc_)) {
        sync_after_edit();
    }
}

void MainWindow::on_redo() {
    if (history_.redo(doc_)) {
        sync_after_edit();
    }
}

void MainWindow::on_delete_selected() {
    const core::ObjectId sel = canvas_->selected_id();
    if (!sel.is_valid()) {
        return;
    }
    if (history_.execute(doc_, std::make_unique<core::DeleteObjectCommand>(sel))) {
        canvas_->set_selected_id({});
        sync_after_edit();
    }
}

void MainWindow::on_command_palette() {
    CommandPalette dlg(palette_actions_, this);
    dlg.exec();
}

void MainWindow::on_boolean_op(const QString& op) {
    const core::ObjectId a_id = canvas_->selected_id();
    const core::ObjectId b_id = canvas_->secondary_id();
    const auto* obj_a = doc_.find_object(a_id);
    const auto* obj_b = doc_.find_object(b_id);
    if (obj_a == nullptr || obj_b == nullptr) {
        QMessageBox::information(
            this, tr("Boolean Operation"),
            tr("Select two objects first (click the first, then Shift+Click the second)."));
        return;
    }

    auto to_qpath = [](const core::SceneObject& obj) -> QPainterPath {
        QPainterPath qp;
        if (const auto* r = std::get_if<core::RectGeometry>(&obj.geometry)) {
            qp.addRect(QRectF(r->x, r->y, r->width, r->height));
        } else if (const auto* e = std::get_if<core::EllipseGeometry>(&obj.geometry)) {
            qp.addEllipse(QPointF(e->cx, e->cy), e->rx, e->ry);
        } else if (const auto* p = std::get_if<core::PathData>(&obj.geometry)) {
            for (const auto& seg : p->segments()) {
                if (seg.command == core::PathCommand::MoveTo) qp.moveTo(seg.p1.x, seg.p1.y);
                else if (seg.command == core::PathCommand::LineTo) qp.lineTo(seg.p1.x, seg.p1.y);
                else if (seg.command == core::PathCommand::QuadTo)
                    qp.quadTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y);
                else if (seg.command == core::PathCommand::CubicTo)
                    qp.cubicTo(seg.p1.x, seg.p1.y, seg.p2.x, seg.p2.y, seg.p3.x, seg.p3.y);
                else if (seg.command == core::PathCommand::Close) qp.closeSubpath();
            }
        }
        if (!obj.transform.is_identity()) {
            const auto& t = obj.transform;
            qp = QTransform(t.a, t.b, t.c, t.d, t.e, t.f).map(qp);
        }
        return qp;
    };

    const QPainterPath pa = to_qpath(*obj_a);
    const QPainterPath pb = to_qpath(*obj_b);
    QPainterPath out;
    if (op == "union") out = pa.united(pb);
    else if (op == "subtract") out = pa.subtracted(pb);
    else if (op == "intersect") out = pa.intersected(pb);
    else out = pa.united(pb).subtracted(pa.intersected(pb));

    core::PathData pd;
    const int n = out.elementCount();
    int i = 0;
    while (i < n) {
        const auto el = out.elementAt(i);
        if (el.type == QPainterPath::MoveToElement) {
            pd.move_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::LineToElement) {
            pd.line_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::CurveToElement && i + 2 < n) {
            const auto c2 = out.elementAt(i + 1);
            const auto end = out.elementAt(i + 2);
            pd.cubic_to({el.x, el.y}, {c2.x, c2.y}, {end.x, end.y});
            i += 3;
        } else {
            ++i;
        }
    }

    core::SceneObject res_obj;
    res_obj.name = "boolean_" + op.toStdString();
    res_obj.style = obj_a->style;
    res_obj.geometry = std::move(pd);
    if (history_.execute(doc_, std::make_unique<core::AddObjectCommand>(std::move(res_obj)))) {
        sync_after_edit();
    }
}

void MainWindow::on_align_center() {
    const core::ObjectId id = canvas_->selected_id();
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return;
    }
    const core::Rect bb = doc_.object_bounds(id);
    const double dx = (doc_.width() - bb.width) * 0.5 - bb.x;
    const double dy = (doc_.height() - bb.height) * 0.5 - bb.y;
    const core::Transform next =
        core::Transform::translation(dx, dy).multiplied(obj->transform);
    if (history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next))) {
        sync_after_edit();
    }
}

void MainWindow::on_group_selected() {
    const core::ObjectId a_id = canvas_->selected_id();
    const core::ObjectId b_id = canvas_->secondary_id();
    std::vector<core::SceneObject> copies;
    if (a_id.is_valid()) {
        if (const auto* obj = doc_.find_object(a_id)) {
            copies.push_back(*obj);
        }
    }
    if (b_id.is_valid() && b_id != a_id) {
        if (const auto* obj = doc_.find_object(b_id)) {
            copies.push_back(*obj);
        }
    }
    if (copies.empty()) {
        return;
    }

    std::vector<std::unique_ptr<core::ICommand>> steps;
    for (const auto& c : copies) {
        steps.push_back(std::make_unique<core::DeleteObjectCommand>(c.id));
    }
    if (!history_.execute(doc_, std::make_unique<core::CompoundCommand>("Delete for group",
                                                                      std::move(steps)))) {
        return;
    }
    core::SceneObject new_grp;
    new_grp.name = "group_" + std::to_string(doc_.object_count());
    new_grp.geometry = core::GroupGeometry{};
    auto grp_cmd = std::make_unique<core::AddObjectCommand>(std::move(new_grp));
    const auto* grp_ptr = grp_cmd.get();
    if (!history_.execute(doc_, std::move(grp_cmd))) {
        return;
    }
    const core::ObjectId created_gid = grp_ptr->created_id();
    for (auto c : copies) {
        (void)history_.execute(doc_,
                               std::make_unique<core::AddObjectCommand>(std::move(c), created_gid));
    }
    canvas_->set_selected_id(created_gid);
    sync_after_edit();
}

void MainWindow::on_ungroup_selected() {
    const core::ObjectId gid = canvas_->selected_id();
    const auto* grp_obj = doc_.find_object(gid);
    if (grp_obj == nullptr || !grp_obj->is_group() || gid == doc_.root_id()) {
        return;
    }
    const auto& children_ids = std::get<core::GroupGeometry>(grp_obj->geometry).children;
    std::vector<core::SceneObject> children_copies;
    for (const core::ObjectId cid : children_ids) {
        if (const auto* child = doc_.find_object(cid)) {
            core::SceneObject copy = *child;
            copy.transform = grp_obj->transform.multiplied(copy.transform);
            children_copies.push_back(std::move(copy));
        }
    }
    const core::ObjectId parent_id = grp_obj->parent_id;
    if (!history_.execute(doc_, std::make_unique<core::DeleteObjectCommand>(gid))) {
        return;
    }
    for (auto c : children_copies) {
        (void)history_.execute(doc_,
                               std::make_unique<core::AddObjectCommand>(std::move(c), parent_id));
    }
    canvas_->set_selected_id({});
    sync_after_edit();
}

void MainWindow::on_copy() {
    const core::ObjectId sel = canvas_->selected_id();
    if (const auto* obj = doc_.find_object(sel); obj != nullptr && !obj->is_group()) {
        clipboard_obj_ = *obj;
        hint_label_->setText(tr("Copied object"));
    }
}

void MainWindow::on_paste() {
    if (!clipboard_obj_.has_value()) {
        return;
    }
    core::SceneObject copy = *clipboard_obj_;
    copy.id = {};
    copy.name += "_copy";
    copy.transform = core::Transform::translation(16.0, 16.0).multiplied(copy.transform);
    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(copy));
    const auto* cmd_ptr = cmd.get();
    if (history_.execute(doc_, std::move(cmd))) {
        canvas_->set_selected_id(cmd_ptr->created_id());
        sync_after_edit();
    }
}

void MainWindow::on_duplicate() {
    on_copy();
    on_paste();
}

void MainWindow::on_reorder(bool to_front) {
    const core::ObjectId sel = canvas_->selected_id();
    if (!sel.is_valid()) {
        return;
    }
    if (doc_.reorder_object(sel, to_front)) {
        sync_after_edit();
    }
}

void MainWindow::on_insert_text() {
    insert_text_at(QPointF(40.0, 120.0));
}

void MainWindow::insert_text_at(QPointF doc_point) {
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Insert Text"), tr("Text:"),
                                               QLineEdit::Normal, tr("Ichnos"), &ok);
    if (!ok || text.isEmpty()) {
        return;
    }
    QFont font("Sans");
    font.setPixelSize(48);
    QPainterPath qp;
    qp.addText(doc_point, font, text);

    core::PathData pd;
    const int n = qp.elementCount();
    int i = 0;
    while (i < n) {
        const auto el = qp.elementAt(i);
        if (el.type == QPainterPath::MoveToElement) {
            pd.move_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::LineToElement) {
            pd.line_to({el.x, el.y});
            ++i;
        } else if (el.type == QPainterPath::CurveToElement && i + 2 < n) {
            const auto c2 = qp.elementAt(i + 1);
            const auto end = qp.elementAt(i + 2);
            pd.cubic_to({el.x, el.y}, {c2.x, c2.y}, {end.x, end.y});
            i += 3;
        } else {
            ++i;
        }
    }

    core::SceneObject obj;
    obj.name = "text_" + std::to_string(doc_.object_count());
    obj.style.fill = core::Color{56, 189, 248, 255};
    obj.style.stroke = core::NoPaint{};
    obj.geometry = std::move(pd);
    auto cmd = std::make_unique<core::AddObjectCommand>(std::move(obj));
    const auto* cmd_ptr = cmd.get();
    if (history_.execute(doc_, std::move(cmd))) {
        canvas_->set_selected_id(cmd_ptr->created_id());
        sync_after_edit();
    }
}

void MainWindow::on_mirror(bool horizontal) {
    const core::ObjectId id = canvas_->selected_id();
    const auto* obj = doc_.find_object(id);
    if (obj == nullptr) {
        return;
    }
    const core::Rect bb = doc_.object_bounds(id);
    const double cx = bb.x + bb.width * 0.5;
    const double cy = bb.y + bb.height * 0.5;
    const core::Transform flip =
        core::Transform::translation(cx, cy)
            .multiplied(core::Transform::scaling(horizontal ? -1.0 : 1.0, horizontal ? 1.0 : -1.0))
            .multiplied(core::Transform::translation(-cx, -cy));
    const core::Transform next = flip.multiplied(obj->transform);
    if (history_.execute(doc_, std::make_unique<core::ModifyTransformCommand>(id, next))) {
        sync_after_edit();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (urls.isEmpty()) {
        return;
    }
    const std::filesystem::path p(urls.first().toLocalFile().toStdString());
    const std::string ext = p.extension().string();
    if (ext == ".svg" || ext == ".SVG") {
        open_svg_file(p);
    } else {
        open_raster_for_trace(p);
    }
}

}  // namespace ichnos::gui
