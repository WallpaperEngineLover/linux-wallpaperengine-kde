#include "EditorTheme.h"

#include <QLabel>

#include <map>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPolygonF>
#include <QStyleFactory>

namespace Editor {
namespace {
    const char* STYLE_SHEET = R"(
QWidget { color: #e6e8ec; selection-background-color: #7567f0; selection-color: #ffffff; }
QMainWindow, QDialog, QMessageBox, QMenuBar, QToolBar, QStatusBar, QTabBar, QHeaderView { background-color: #1c1e24; }
QMainWindow::separator { background: #1c1e24; width: 6px; height: 6px; }
QToolTip { background-color: #0e0f12; color: #e6e8ec; border: 1px solid #2e323b; border-radius: 4px; padding: 4px 8px; }

QMenuBar { background-color: #1c1e24; padding: 3px 6px; spacing: 2px; }
QMenuBar::item { background: transparent; padding: 5px 10px; border-radius: 5px; }
QMenuBar::item:selected { background-color: #2e323b; }
QMenuBar::item:pressed { background-color: #7567f0; color: #ffffff; }
QMenu { background-color: #20232a; color: #e6e8ec; border: 1px solid #2e323b; padding: 5px; }
QMenu::item { padding: 6px 24px 6px 34px; background: transparent; border-radius: 4px; }
QMenu::item:selected { background-color: #7567f0; color: #ffffff; }
QMenu::item:disabled { color: #6b7079; background: transparent; }
QMenu::icon { padding-left: 8px; }
QMenu::separator { height: 1px; background: #2e323b; margin: 5px 6px; }
QMenu::indicator { width: 14px; height: 14px; left: 10px; }
QMenu::right-arrow { width: 10px; height: 10px; right: 8px; }

QToolBar { background-color: #1c1e24; border: none; spacing: 3px; padding: 4px 8px; }
QToolBar::separator { background: #2e323b; width: 1px; margin: 5px 8px; }
QToolButton { background: transparent; border: none; border-radius: 6px; color: #b4b9c2; padding: 4px; min-width: 24px; min-height: 22px; }
QToolButton:hover { background-color: #2e323b; color: #ffffff; }
QToolButton:checked, QPushButton:checked { background-color: #343062; color: #b9b2ff; }
QToolButton:disabled { color: #565b65; background: transparent; }
QToolButton::menu-indicator { image: none; }
QToolBar#tools { padding: 0 6px; spacing: 4px; }
QToolBar#rail { padding: 8px 4px; spacing: 4px; border-right: 1px solid #14161a; }
QToolBar#viewbar { padding: 4px 8px; spacing: 2px; }
QToolButton#runButton { background-color: #1f3a30; color: #6fe0a6; padding: 4px 12px; }
QToolButton#runButton:hover { background-color: #27483b; }
QToolButton#runButton:checked { background-color: #3fb97f; color: #ffffff; }

QTabWidget::pane { background-color: #14161a; border: none; top: 0px; }
QTabBar { background: transparent; }
QTabBar::tab { background: transparent; color: #8b919c; padding: 6px 12px; margin: 2px 2px 0 0; min-height: 16px; border: none; border-bottom: 2px solid transparent; }
QTabBar::tab:hover { color: #e6e8ec; }
QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #7567f0; }
QTabBar::close-button { subcontrol-position: right; }

QPushButton { background-color: #2e323b; color: #e6e8ec; border: none; border-radius: 6px; padding: 6px 14px; }
QPushButton:hover { background-color: #373c47; }
QPushButton:pressed { background-color: #2a2e37; }
QPushButton:disabled { color: #6b7079; background-color: #252830; }
QPushButton[primary="true"] { background-color: #7567f0; color: #ffffff; }
QPushButton[primary="true"]:hover { background-color: #8a7ff5; }
QPushButton[danger="true"] { background-color: #e5575a; color: #ffffff; }
QPushButton[danger="true"]:hover { background-color: #ea6e71; }
QPushButton[success="true"] { background-color: #3fb97f; color: #ffffff; }
QPushButton[success="true"]:hover { background-color: #52c78d; }
QPushButton[primary="true"]:disabled { background-color: #3a3470; color: #a39fcf; }
QPushButton[flat="true"], QPushButton:flat { background: transparent; border: none; }

QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox { background-color: #1c1e24; color: #d5d8de; border: 1px solid #2e323b; border-radius: 5px; padding: 3px 6px; }
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover { border-color: #3a3f4a; }
QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus { border-color: #7567f0; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { background-color: #252830; color: #6b7079; }
QSpinBox::up-button, QSpinBox::down-button, QDoubleSpinBox::up-button, QDoubleSpinBox::down-button { width: 0; border: none; }

QComboBox { background-color: #2e323b; color: #e6e8ec; border: none; border-radius: 6px; padding: 4px 10px; min-height: 18px; }
QComboBox:hover { background-color: #373c47; }
QComboBox::drop-down { border: none; width: 20px; }
QComboBox QAbstractItemView { background-color: #20232a; color: #e6e8ec; border: 1px solid #2e323b; selection-background-color: #7567f0; outline: 0; padding: 3px; }

QTreeView, QTreeWidget, QListView, QListWidget, QTableView, QTableWidget { background-color: #14161a; color: #e6e8ec; border: none; outline: 0; alternate-background-color: #14161a; gridline-color: #20232a; }
QTreeView::item { padding: 4px 6px; }
QListView::item { padding: 4px 6px; border-radius: 4px; }
QTreeView::item:hover, QListView::item:hover { background-color: #20232a; }
QTreeView::item:selected, QListView::item:selected { background-color: #7567f0; color: #ffffff; }
QHeaderView::section { background-color: #1c1e24; color: #8b919c; border: none; padding: 4px 8px; }
QTableView QTableCornerButton::section { background-color: #1c1e24; border: none; }
QLabel[formHeading="true"] { color: #a39af5; font-weight: 600; padding-top: 10px; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background-color: #343944; min-height: 28px; margin: 2px; border-radius: 3px; }
QScrollBar::handle:vertical:hover { background-color: #4a5060; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle:horizontal { background-color: #343944; min-width: 28px; margin: 2px; border-radius: 3px; }
QScrollBar::handle:horizontal:hover { background-color: #4a5060; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: transparent; width: 0; height: 0; }

QSplitter::handle { background-color: #1c1e24; }
QSplitter::handle:horizontal { width: 6px; }
QSplitter::handle:vertical { height: 6px; }

QCheckBox { spacing: 8px; background: transparent; }
QCheckBox::indicator { width: 14px; height: 14px; border: 1px solid #565b65; border-radius: 4px; background-color: transparent; }
QCheckBox::indicator:hover { border-color: #7567f0; }
QCheckBox::indicator:checked { background-color: #7567f0; border-color: #7567f0; }
QRadioButton::indicator { width: 12px; height: 12px; border: 1px solid #565b65; border-radius: 7px; background-color: transparent; }
QRadioButton::indicator:checked { background-color: #7567f0; border-color: #7567f0; }

QSlider::groove:horizontal { height: 4px; background: #2e323b; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #7567f0; border-radius: 2px; }
QSlider::handle:horizontal { background: #e6e8ec; width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; }

QProgressBar { background-color: #2e323b; border: none; border-radius: 4px; text-align: center; color: #e6e8ec; height: 10px; }
QProgressBar::chunk { background-color: #7567f0; border-radius: 4px; }

QGroupBox { border: 1px solid #2e323b; border-radius: 6px; margin-top: 12px; padding-top: 10px; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #8b919c; }
QLabel { background: transparent; }
QDockWidget { titlebar-close-icon: none; }
QDockWidget::title { background-color: #1c1e24; padding: 5px 8px; }
QStatusBar { background-color: #1c1e24; color: #8b919c; }
QStatusBar::item { border: none; }
QMessageBox { background-color: #1c1e24; }
)";

    QString fontDirectory;
    QString solidFamily;
    QString regularFamily;

    // the codepoints of the glyphs the editor uses (Font Awesome 6 names, with the 5 era aliases the original's
    // templates have)
    const std::map<QString, ushort>& glyphTable () {
	static const std::map<QString, ushort> table = {
	    { "arrows-alt", 0xf0b2 },
	    { "circle", 0xf111 },
	    { "sync-alt", 0xf2f1 },
	    { "expand-arrows-alt", 0xf31e },
	    { "globe", 0xf0ac },
	    { "house", 0xf015 },
	    { "undo", 0xf0e2 },
	    { "redo", 0xf01e },
	    { "th", 0xf00a },
	    { "square", 0xf0c8 },
	    { "chart-line", 0xf201 },
	    { "desktop", 0xf390 },
	    { "mobile", 0xf3cf },
	    { "gauge-circle-minus", 0xe497 },
	    { "copy", 0xf0c5 },
	    { "layer-group", 0xf5fd },
	    { "cog", 0xf013 },
	    { "image", 0xf03e },
	    { "list", 0xf03a },
	    { "terminal", 0xf120 },
	    { "user", 0xf007 },
	    { "paint-brush", 0xf1fc },
	    { "code", 0xf121 },
	    { "code-branch", 0xf126 },
	    { "eye-dropper", 0xf1fb },
	    { "camera", 0xf030 },
	    { "plus", 0x2b },
	    { "save", 0xf0c7 },
	    { "file-export", 0xf56e },
	    { "trash", 0xf1f8 },
	    { "cogs", 0xf085 },
	    { "power-off", 0xf011 },
	    { "cube", 0xf1b2 },
	    { "volume-up", 0xf028 },
	    { "lightbulb", 0xf0eb },
	    { "camera-movie", 0xf8a9 },
	    { "cut", 0xf0c4 },
	    { "magic", 0xf0d0 },
	    { "broom", 0xf51a },
	    { "database", 0xf1c0 },
	    { "folder-open", 0xf07c },
	    { "table", 0xf0ce },
	    { "acorn", 0xf6ae },
	    { "file-plus", 0xf319 },
	    { "file", 0xf15b },
	    { "folder", 0xf07b },
	    { "times", 0xf00d },
	    { "eye", 0xf06e },
	    { "eye-slash", 0xf070 },
	    { "books", 0xf5db },
	    { "star", 0xf005 },
	    { "lock", 0xf023 },
	    { "unlock", 0xf09c },
	    { "sync", 0xf021 },
	    { "caret-down", 0xf0d7 },
	    { "chevron-down", 0xf078 },
	    { "chevron-right", 0xf054 },
	    { "check", 0xf00c },
	    { "paste", 0xf0ea },
	    { "clone", 0xf24d },
	    { "film", 0xf008 },
	    { "font", 0xf031 },
	    { "search", 0xf002 },
	    { "play", 0xf04b },
	    { "stop", 0xf04d },
	    { "bone", 0xf5d7 },
	    { "folder-plus", 0xf65e },
	    { "file-edit", 0xf31c },
	    { "child", 0xf1ae },
	    { "times-circle", 0xf057 },
	    { "link", 0xf0c1 },
	    { "fill-drip", 0xf576 },
	    { "person", 0xf183 },
	    { "tint", 0xf043 },
	    { "images", 0xf302 },
	    { "pencil-alt", 0xf303 },
	    { "upload", 0xf093 },
	    { "download", 0xf019 },
	    { "info-circle", 0xf05a },
	    { "exclamation-triangle", 0xf071 },
	    { "question", 0x3f },
	    { "align-center", 0xf037 },
	    { "recycle", 0xf1b8 },
	    { "arrow-to-top", 0xf341 },
	    { "arrow-to-bottom", 0xf33d },
	    { "list-ol", 0xf0cb },
	    { "link-slash", 0xf127 },
	    { "bullseye", 0xf140 },
	    { "sort-amount-down", 0xf160 },
	};

	return table;
    }

    QString findFontDirectory () {
	const QString named = qEnvironmentVariable ("LWE_FONT_AWESOME_DIR");

	return !named.isEmpty () && QFileInfo::exists (named + "/fa-solid-900.ttf") ? named : QString ();
    }
}

QLabel* formHeading (const QString& text) {
    auto* label = new QLabel (text);

    label->setProperty ("formHeading", true);

    return label;
}

void applyTheme (QApplication& application) {
    QApplication::setStyle (QStyleFactory::create ("Fusion"));

    QPalette palette;

    palette.setColor (QPalette::Window, Colours::window);
    palette.setColor (QPalette::WindowText, Colours::text);
    palette.setColor (QPalette::Base, Colours::panel);
    palette.setColor (QPalette::AlternateBase, Colours::panel);
    palette.setColor (QPalette::Text, Colours::field);
    palette.setColor (QPalette::Button, Colours::line);
    palette.setColor (QPalette::ButtonText, Colours::text);
    palette.setColor (QPalette::Highlight, Colours::accent);
    palette.setColor (QPalette::HighlightedText, Qt::white);
    palette.setColor (QPalette::ToolTipBase, QColor (0x0e, 0x0f, 0x12));
    palette.setColor (QPalette::ToolTipText, Qt::white);
    palette.setColor (QPalette::Disabled, QPalette::Text, QColor (0x6b, 0x70, 0x79));
    palette.setColor (QPalette::Disabled, QPalette::ButtonText, QColor (0x6b, 0x70, 0x79));
    QApplication::setPalette (palette);

    QFont font = QApplication::font ();

    font.setFamilies ({ "Inter", "Noto Sans", "Cantarell", "Segoe UI", "DejaVu Sans" });
    font.setPixelSize (13);
    QApplication::setFont (font);
    application.setStyleSheet (STYLE_SHEET);
}

namespace Icons {
    bool load () {
	if (!solidFamily.isEmpty ()) {
	    return true;
	}

	fontDirectory = findFontDirectory ();

	if (fontDirectory.isEmpty ()) {
	    return false;
	}

	const int solid = QFontDatabase::addApplicationFont (fontDirectory + "/fa-solid-900.ttf");

	if (solid >= 0 && !QFontDatabase::applicationFontFamilies (solid).isEmpty ()) {
	    solidFamily = QFontDatabase::applicationFontFamilies (solid).first ();
	}

	if (QFileInfo::exists (fontDirectory + "/fa-regular-400.ttf")) {
	    const int regular = QFontDatabase::addApplicationFont (fontDirectory + "/fa-regular-400.ttf");

	    if (regular >= 0 && !QFontDatabase::applicationFontFamilies (regular).isEmpty ()) {
		regularFamily = QFontDatabase::applicationFontFamilies (regular).first ();
	    }
	}

	return !solidFamily.isEmpty ();
    }

    bool available () { return !solidFamily.isEmpty (); }

    QString glyph (const QString& name) {
	const auto found = glyphTable ().find (name);

	return found == glyphTable ().end () ? QString () : QString (QChar (found->second));
    }

    namespace {
	const char* const BUILTIN_NAMES[] = { "arrows-alt",
					      "sync-alt",
					      "expand-arrows-alt",
					      "globe",
					      "house",
					      "undo",
					      "redo",
					      "th",
					      "square",
					      "chart-line",
					      "desktop",
					      "mobile",
					      "gauge-circle-minus",
					      "play",
					      "plus",
					      "times",
					      "panel-bottom",
					      "more",
					      "eye",
					      "eye-slash",
					      "lock",
					      "unlock",
					      "trash",
					      "recycle",
					      "sort-amount-down",
					      "file",
					      "copy",
					      "folder-open",
					      "eye-dropper" };

	bool builtinKnown (const QString& name) {
	    for (const char* known : BUILTIN_NAMES) {
		if (name == QLatin1String (known)) {
		    return true;
		}
	    }

	    return false;
	}

	void paintBuiltin (QPainter& painter, const QString& name, const QColor& colour) {
	    QPen pen (colour, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);

	    painter.setPen (pen);
	    painter.setBrush (Qt::NoBrush);

	    const auto line = [&painter] (double x1, double y1, double x2, double y2) {
		painter.drawLine (QPointF (x1, y1), QPointF (x2, y2));
	    };
	    const auto lines = [&painter] (std::initializer_list<QPointF> points) {
		painter.drawPolyline (QPolygonF (QList<QPointF> (points)));
	    };

	    if (name == "arrows-alt") {
		line (12, 3, 12, 21);
		line (3, 12, 21, 12);
		lines ({ { 9, 6 }, { 12, 3 }, { 15, 6 } });
		lines ({ { 9, 18 }, { 12, 21 }, { 15, 18 } });
		lines ({ { 6, 9 }, { 3, 12 }, { 6, 15 } });
		lines ({ { 18, 9 }, { 21, 12 }, { 18, 15 } });
	    } else if (name == "sync-alt" || name == "recycle") {
		QPainterPath arc;

		arc.arcMoveTo (QRectF (5, 5, 14, 14), 30);
		arc.arcTo (QRectF (5, 5, 14, 14), 30, 270);
		painter.drawPath (arc);
		lines ({ { 18, 4 }, { 18, 8.5 }, { 13.5, 8.5 } });
	    } else if (name == "expand-arrows-alt") {
		line (5, 19, 19, 5);
		lines ({ { 13, 5 }, { 19, 5 }, { 19, 11 } });
		lines ({ { 5, 13 }, { 5, 19 }, { 11, 19 } });
	    } else if (name == "globe") {
		painter.drawEllipse (QRectF (3, 3, 18, 18));
		painter.drawEllipse (QRectF (8, 3, 8, 18));
		line (3, 12, 21, 12);
	    } else if (name == "house") {
		lines ({ { 3, 11 }, { 12, 3 }, { 21, 11 } });
		lines ({ { 5, 10 }, { 5, 20 }, { 19, 20 }, { 19, 10 } });
		lines ({ { 10, 20 }, { 10, 14 }, { 14, 14 }, { 14, 20 } });
	    } else if (name == "undo" || name == "redo") {
		if (name == "redo") {
		    painter.translate (24, 0);
		    painter.scale (-1, 1);
		}

		QPainterPath hook;

		hook.moveTo (4, 10);
		hook.lineTo (14, 10);
		hook.arcTo (QRectF (9, 10, 10, 10), 90, -180);
		hook.lineTo (9, 20);
		painter.drawPath (hook);
		lines ({ { 8, 6 }, { 4, 10 }, { 8, 14 } });
	    } else if (name == "th") {
		painter.drawRoundedRect (QRectF (4, 4, 16, 16), 2, 2);
		line (9.3, 4, 9.3, 20);
		line (14.7, 4, 14.7, 20);
		line (4, 9.3, 20, 9.3);
		line (4, 14.7, 20, 14.7);
	    } else if (name == "square") {
		pen.setStyle (Qt::DashLine);
		painter.setPen (pen);
		painter.drawRoundedRect (QRectF (5, 5, 14, 14), 2, 2);
	    } else if (name == "chart-line") {
		lines ({ { 3, 3 }, { 3, 21 }, { 21, 21 } });
		lines ({ { 7, 15 }, { 11, 10 }, { 14, 13 }, { 20, 6 } });
	    } else if (name == "desktop") {
		painter.drawRoundedRect (QRectF (3, 4, 18, 12), 2, 2);
		line (12, 16, 12, 20);
		line (8, 20, 16, 20);
	    } else if (name == "mobile") {
		painter.drawRoundedRect (QRectF (7, 2.5, 10, 19), 2.5, 2.5);
		line (11, 18.5, 13, 18.5);
	    } else if (name == "gauge-circle-minus") {
		QPainterPath dial;

		dial.arcMoveTo (QRectF (3, 5, 18, 18), 0);
		dial.arcTo (QRectF (3, 5, 18, 18), 0, 180);
		painter.drawPath (dial);
		line (3, 14, 21, 14);
		line (12, 14, 16, 9);
	    } else if (name == "play") {
		painter.setBrush (colour);
		painter.drawPolygon (QPolygonF (QList<QPointF> { { 7, 4.5 }, { 19, 12 }, { 7, 19.5 } }));
	    } else if (name == "plus") {
		line (12, 5, 12, 19);
		line (5, 12, 19, 12);
	    } else if (name == "times") {
		line (6, 6, 18, 18);
		line (18, 6, 6, 18);
	    } else if (name == "eye" || name == "eye-slash") {
		QPainterPath lens;

		lens.moveTo (2, 12);
		lens.quadTo (12, 3, 22, 12);
		lens.quadTo (12, 21, 2, 12);
		painter.drawPath (lens);
		painter.drawEllipse (QRectF (9.5, 9.5, 5, 5));

		if (name == "eye-slash") {
		    line (4, 4, 20, 20);
		}
	    } else if (name == "lock" || name == "unlock") {
		QPainterPath shackle;

		painter.drawRoundedRect (QRectF (5, 11, 14, 10), 2, 2);
		shackle.moveTo (8, 11);
		shackle.lineTo (8, 8);
		shackle.arcTo (QRectF (8, 3, 8, 10), 180, -180);
		shackle.lineTo (16, name == "lock" ? 11 : 8);
		painter.drawPath (shackle);
	    } else if (name == "trash") {
		line (4, 7, 20, 7);
		lines ({ { 6, 7 }, { 7, 20 }, { 17, 20 }, { 18, 7 } });
		lines ({ { 9, 7 }, { 9, 4 }, { 15, 4 }, { 15, 7 } });
		line (10, 11, 10, 16);
		line (14, 11, 14, 16);
	    } else if (name == "sort-amount-down") {
		line (6, 4, 6, 20);
		lines ({ { 3, 17 }, { 6, 20 }, { 9, 17 } });
		line (12, 6, 20, 6);
		line (12, 12, 18, 12);
		line (12, 18, 15, 18);
	    } else if (name == "file") {
		painter.drawPolygon (
		    QPolygonF (QList<QPointF> { { 6, 3 }, { 14, 3 }, { 19, 8 }, { 19, 21 }, { 6, 21 } })
		);
		lines ({ { 14, 3 }, { 14, 8 }, { 19, 8 } });
	    } else if (name == "copy") {
		painter.drawRoundedRect (QRectF (9, 9, 11, 11), 2, 2);
		lines ({ { 15, 9 }, { 15, 5 }, { 5, 5 }, { 5, 15 }, { 9, 15 } });
	    } else if (name == "folder-open") {
		lines ({ { 3, 19 }, { 3, 5 }, { 9, 5 }, { 11, 8 }, { 19, 8 }, { 19, 11 } });
		painter.drawPolygon (QPolygonF (QList<QPointF> { { 3, 19 }, { 6, 11 }, { 22, 11 }, { 19, 19 } }));
	    } else if (name == "eye-dropper") {
		line (5, 19, 14, 10);
		line (11, 7, 17, 13);
		line (15, 5, 19, 9);
	    } else if (name == "more") {
		pen.setWidthF (3.2);
		painter.setPen (pen);
		line (5, 12, 5.1, 12);
		line (12, 12, 12.1, 12);
		line (19, 12, 19.1, 12);
	    } else if (name == "panel-bottom") {
		painter.drawRoundedRect (QRectF (3, 4, 18, 16), 2, 2);
		line (3, 14, 21, 14);
	    }
	}
    }

    bool hasBuiltin (const QString& name) { return builtinKnown (name); }

    namespace {
	QPixmap drawBuiltin (const QString& name, const QColor& colour, int size) {
	    QPixmap pixmap (size * 2, size * 2);

	    pixmap.setDevicePixelRatio (2.0);
	    pixmap.fill (Qt::transparent);

	    QPainter painter (&pixmap);

	    painter.setRenderHint (QPainter::Antialiasing);
	    painter.scale (size / 24.0, size / 24.0);
	    paintBuiltin (painter, name, colour);

	    return pixmap;
	}

	QPixmap drawGlyph (const QString& name, const QColor& colour, int size, bool regular) {
	    if (builtinKnown (name)) {
		return drawBuiltin (name, colour, size);
	    }

	    const QString text = glyph (name);
	    const QString family = regular && !regularFamily.isEmpty () ? regularFamily : solidFamily;
	    QPixmap pixmap (size * 2, size * 2);

	    pixmap.setDevicePixelRatio (2.0);
	    pixmap.fill (Qt::transparent);

	    if (text.isEmpty () || family.isEmpty ()) {
		return pixmap;
	    }

	    QPainter painter (&pixmap);
	    QFont font (family);

	    font.setPixelSize (size - 2);
	    painter.setFont (font);
	    painter.setPen (colour);
	    painter.setRenderHint (QPainter::TextAntialiasing);
	    painter.drawText (QRectF (0, 0, size, size), Qt::AlignCenter, text);

	    return pixmap;
	}
    }

    QIcon icon (const QString& name, const QColor& colour, int size, bool regular) {
	if (!available () && !builtinKnown (name)) {
	    return {};
	}

	static QHash<QString, QIcon> cache;
	const QString key = name + '|' + QString::number (colour.rgba (), 16) + '|' + QString::number (size)
	    + (regular ? "|r" : "|s");

	if (const auto found = cache.constFind (key); found != cache.constEnd ()) {
	    return *found;
	}

	QIcon result;
	QColor disabled = colour;

	disabled.setAlphaF (0.45);
	result.addPixmap (drawGlyph (name, colour, size, regular), QIcon::Normal);
	result.addPixmap (drawGlyph (name, disabled, size, regular), QIcon::Disabled);
	result.addPixmap (drawGlyph (name, Qt::white, size, regular), QIcon::Selected);

	return cache.insert (key, result).value ();
    }

    QIcon removeBadge (int size) {
	QPixmap pixmap (size * 2, size * 2);

	pixmap.setDevicePixelRatio (2.0);
	pixmap.fill (Qt::transparent);

	QPainter painter (&pixmap);

	painter.setRenderHint (QPainter::Antialiasing);
	painter.setPen (Qt::NoPen);
	painter.setBrush (Colours::danger);
	painter.drawEllipse (QRectF (0, 0, size, size));
	painter.setPen (QPen (Qt::white, size / 8.0, Qt::SolidLine, Qt::RoundCap));

	const double a = size * 0.32;
	const double b = size * 0.68;

	painter.drawLine (QPointF (a, a), QPointF (b, b));
	painter.drawLine (QPointF (a, b), QPointF (b, a));

	return QIcon (pixmap);
    }

    QIcon toggleIcon (const QString& name, const QColor& normal, const QColor& checked, int size, bool regular) {
	if (!available () && !builtinKnown (name)) {
	    return {};
	}

	QIcon result;
	QColor disabled = normal;

	disabled.setAlphaF (0.45);
	result.addPixmap (drawGlyph (name, normal, size, regular), QIcon::Normal, QIcon::Off);
	result.addPixmap (drawGlyph (name, checked, size, regular), QIcon::Normal, QIcon::On);
	result.addPixmap (drawGlyph (name, disabled, size, regular), QIcon::Disabled, QIcon::Off);
	result.addPixmap (drawGlyph (name, disabled, size, regular), QIcon::Disabled, QIcon::On);

	return result;
    }
}
}
