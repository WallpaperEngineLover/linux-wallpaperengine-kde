#include "EditorWindow.h"
#include "PropertyForm.h"

#include <functional>
#include <iostream>
#include <map>
#include <set>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QToolButton>

namespace Editor {
namespace {
    using json = nlohmann::json;

    // entries that start other programs, end the editor or take the project away from the check
    const QRegularExpression LEFT_OUT (
	"publish|apply wallpaper|quit|exit|^close|^new|^open|recent|image editor|external|workshop|delete project|"
	"steam|update editor|^undo|^redo",
	QRegularExpression::CaseInsensitiveOption
    );

    struct Entry {
	QString path;
	std::vector<int> way;
    };

    void entriesOf (const QMenu* menu, const QString& path, std::vector<int> way, std::vector<Entry>& entries) {
	const auto actions = menu->actions ();

	for (int i = 0; i < actions.size (); i++) {
	    const QAction* action = actions[i];
	    const QString text = path + "/" + action->text ().remove ('&');

	    way.push_back (i);

	    if (action->menu () != nullptr) {
		emit action->menu ()->aboutToShow ();
		entriesOf (action->menu (), text, way, entries);
	    } else if (
		!action->isSeparator () && action->isEnabled () && action->isVisible ()
		&& !action->text ().contains (LEFT_OUT)
	    ) {
		entries.push_back ({ text, way });
	    }

	    way.pop_back ();
	}
    }

    void take (QMenu* menu, const std::vector<int>& way) {
	emit menu->aboutToShow ();

	for (const int i : way) {
	    if (i >= menu->actions ().size ()) {
		return;
	    }

	    const QPointer<QAction> action = menu->actions ()[i];

	    if (action->menu () != nullptr) {
		menu = action->menu ();
		emit menu->aboutToShow ();

		continue;
	    }

	    action->trigger ();

	    // a switch goes back, unless taking it has built the menu anew
	    if (action && action->isCheckable () && action->actionGroup () == nullptr) {
		action->trigger ();
	    }
	}
    }

    class MenuWalker : public QObject {
    public:
	explicit MenuWalker (EditorWindow& window) : m_window (window) {
	    m_timer.setInterval (0);
	    connect (&m_timer, &QTimer::timeout, this, [this] { look (); });
	    m_timer.start ();
	}

	size_t taken = 0;
	std::map<QString, int> dialogs;
	std::set<QString> texts;
	QStringList broken;

	void walk (const QString& where, const std::function<void ()>& open) {
	    m_entries.clear ();
	    m_wanted.reset ();
	    open ();

	    const auto entries = m_entries;

	    for (const Entry& entry : entries) {
		m_wanted = entry;
		attempt (where + entry.path, open);
		m_wanted.reset ();
	    }
	}

	void attempt (const QString& name, const std::function<void ()>& act) {
	    auto& scene = m_window.project ()->scene ();
	    const std::string before = scene.root ().dump ();
	    const size_t depth = scene.undoDepth ();
	    const int selected = m_window.selectedObject ();

	    trace (name);

	    act ();
	    QCoreApplication::processEvents ();
	    taken++;
	    texts.insert (name);

	    for (int i = 0; i < 40 && scene.undoDepth () > depth; i++) {
		m_window.undo ();
	    }

	    if (scene.root ().dump () != before) {
		broken << name + ": "
			+ QString::fromStdString (json::diff (json::parse (before), scene.root ()).dump ()).left (300);

		while (scene.undoDepth () > 0 && scene.root ().dump () != before) {
		    m_window.undo ();
		}
	    }

	    if (m_window.selectedObject () != selected) {
		m_window.selectObject (selected);
	    }
	}

    private:
	static void trace (const QString& name) {
	    if (qEnvironmentVariableIsSet ("LWE_EDITOR_SMOKE_TRACE")) {
		std::cerr << name.toStdString () << std::endl;
	    }
	}

	void look () {
	    if (auto* menu = qobject_cast<QMenu*> (QApplication::activePopupWidget ())) {
		QMenu* root = menu;

		if (!m_wanted) {
		    if (m_entries.empty ()) {
			entriesOf (root, {}, {}, m_entries);
		    }

		    root->close ();

		    return;
		}

		const auto way = m_wanted->way;
		QMenu* at = root;

		m_wanted.reset ();

		for (size_t i = 0; i < way.size (); i++) {
		    const auto actions = at->actions ();

		    if (way[i] >= actions.size ()) {
			root->close ();

			return;
		    }

		    QAction* action = actions[way[i]];

		    if (action->menu () != nullptr) {
			at = action->menu ();
			emit at->aboutToShow ();
		    } else if (at == root) {
			root->setActiveAction (action);
			// posted: a dialog the entry opens needs the timer this runs in
			QCoreApplication::postEvent (
			    root, new QKeyEvent (QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier)
			);
		    } else {
			root->close ();
			QMetaObject::invokeMethod (action, &QAction::trigger, Qt::QueuedConnection);
		    }
		}

		return;
	    }

	    if (auto* dialog = qobject_cast<QDialog*> (QApplication::activeModalWidget ())) {
		const QString name = QString (dialog->metaObject ()->className ()) + " " + dialog->windowTitle ();

		if (!m_inside.contains (name)) {
		    std::vector<QAction*>& rest = m_inside[name];

		    for (const QMenu* menu : dialog->findChildren<QMenu*> ()) {
			for (QAction* action : menu->actions ()) {
			    if (action->menu () == nullptr && !action->isSeparator ()
				&& !action->text ().contains (LEFT_OUT)) {
				rest.push_back (action);
			    }
			}
		    }

		    m_open = dialog;
		}

		if (auto& rest = m_inside[name]; m_open == dialog && !rest.empty ()) {
		    QAction* action = rest.back ();

		    rest.pop_back ();
		    texts.insert (name + "/" + action->text ());
		    trace (name + "/" + action->text ());
		    taken++;
		    QMetaObject::invokeMethod (action, &QAction::trigger, Qt::QueuedConnection);

		    return;
		}

		dialogs[name]++;
		dialog->reject ();
	    }
	}

	EditorWindow& m_window;
	QTimer m_timer;
	std::map<QString, std::vector<QAction*>> m_inside;
	const QDialog* m_open = nullptr;
	std::vector<Entry> m_entries;
	std::optional<Entry> m_wanted;
    };

    // the lists with a menu of their own; some are made anew by every change, so they are looked for each time
    QList<QAbstractItemView*> lists (const EditorWindow& window) {
	QList<QAbstractItemView*> found;

	for (auto* view : window.findChildren<QAbstractItemView*> ()) {
	    if (view->contextMenuPolicy () == Qt::CustomContextMenu && view->model () != nullptr
		&& view->model ()->rowCount () > 0) {
		found << view;
	    }
	}

	return found;
    }

    void walkLists (MenuWalker& walker, EditorWindow& window, const QString& kind, int id) {
	for (qsizetype i = 0; i < lists (window).size (); i++) {
	    const auto at = [&window, i] () -> QAbstractItemView* {
		const auto now = lists (window);

		return i < now.size () ? now[i] : nullptr;
	    };
	    const int rows = std::min (at ()->model ()->rowCount (), 60);
	    const QString head = at ()->model ()->headerData (0, Qt::Horizontal).toString ();

	    for (int row = 0; row < rows && at () != nullptr; row++) {
		const QString text = at ()->model ()->index (row, 0).data ().toString ();

		walker.walk (kind + " " + head + "[" + text + "]", [&at, row] {
		    auto* view = at ();

		    if (view == nullptr || row >= view->model ()->rowCount ()) { //-V560
			return;
		    }

		    const QModelIndex index = view->model ()->index (row, 0);

		    view->setCurrentIndex (index);
		    view->scrollTo (index);
		    emit view->customContextMenuRequested (view->visualRect (index).center ());
		});
	    }

	    window.selectObject (id);
	}
    }
}

// every entry of every menu of the window, of the rows of its lists and of the buttons of the property panel is taken
// once for each kind of layer: nothing may crash, and undoing has to bring the scene back
bool runMenuCheck (EditorWindow& window) {
    if (window.project () == nullptr) {
	window.newProject (1920, 1080);
    }

    window.resize (1600, 1000);
    window.show ();
    QCoreApplication::processEvents ();

    std::map<QString, int> layers;

    layers["solid"] = window.addSolid ("menus", 300, 200);
    layers["light"] = window.addLight ("lpoint");
    layers["text"] = window.addText ("words");
    layers["group"] = window.addComposition ("composelayer");
    layers["camera"] = window.addCamera ();
    layers["path"] = window.addPath ();

    QString ignored;

    window.selectObject (layers["solid"]);
    window.addEffect ("tint", &ignored);
    window.project ()->setProjectValue (
	"general",
	{ { "properties",
	    { { "menus", { { "type", "slider" }, { "text", "Menus" }, { "value", 0.5 }, { "min", 0 }, { "max", 1 } } },
	      { "colour", { { "type", "color" }, { "text", "Colour" }, { "value", "1 0 0" } } },
	      { "shown", { { "type", "bool" }, { "text", "Shown" }, { "value", true } } } } } }
    );
    window.project ()->scene ().setValue (
	layers["text"], "alpha",
	{ { "value", 1.0 }, { "script", "export function update(value) {\n\treturn value;\n}\n" } }
    );

    MenuWalker walker (window);
    size_t failures = 0;

    for (QAction* top : window.menuBar ()->actions ()) {
	if (top->menu () == nullptr) {
	    continue;
	}

	std::vector<Entry> entries;

	window.selectObject (layers["solid"]);
	emit top->menu ()->aboutToShow ();
	entriesOf (top->menu (), top->text ().remove ('&'), {}, entries);

	for (const Entry& entry : entries) {
	    walker.attempt (entry.path, [&entry, top] { take (top->menu (), entry.way); });
	}
    }

    for (const auto& [kind, id] : layers) {
	if (id < 0) { //-V503
	    std::cerr << "menus: no " << kind.toStdString () << " layer" << std::endl;
	    failures++;

	    continue;
	}

	window.selectObject (id);
	QCoreApplication::processEvents ();

	walkLists (walker, window, kind, id);

	// the menus behind the cogs of the panel's rows, which only show while the pointer is over the row
	const auto cogs = [&window] {
	    QList<QToolButton*> found;

	    for (const auto* form : window.findChildren<PropertyForm*> ()) {
		for (auto* button : form->findChildren<QToolButton*> ()) {
		    if (button->menu () != nullptr) {
			found << button;
		    }
		}
	    }

	    return found;
	};

	for (qsizetype i = 0; i < cogs ().size (); i++) {
	    std::vector<Entry> entries;
	    QMenu* menu = cogs ()[i]->menu ();

	    emit menu->aboutToShow ();
	    entriesOf (menu, kind + " cog " + QString::number (i), {}, entries);

	    for (const Entry& entry : entries) {
		walker.attempt (entry.path, [&cogs, &entry, i] {
		    const auto now = cogs ();

		    if (i < now.size ()) {
			take (now[i]->menu (), entry.way);
		    }
		});
	    }

	    window.selectObject (id);
	}

	// the buttons of the panel are made anew by every change
	const auto buttons = [&window] {
	    QList<QAbstractButton*> found;

	    for (const auto* form : window.findChildren<PropertyForm*> ()) {
		for (auto* button : form->findChildren<QAbstractButton*> ()) {
		    if (button->isVisibleTo (form) && button->isEnabled () && !button->text ().contains (LEFT_OUT)) {
			found << button;
		    }
		}
	    }

	    return found;
	};
	const qsizetype count = buttons ().size ();

	for (qsizetype i = 0; i < count; i++) {
	    const auto shown = buttons ();

	    if (i >= shown.size ()) {
		break;
	    }

	    const QString name
		= kind + " button " + QString::number (i) + " " + shown[i]->text () + shown[i]->toolTip ().left (40);

	    walker.walk (name, [&buttons, i] {
		const auto now = buttons ();

		if (i < now.size ()) {
		    now[i]->click ();
		}
	    });
	    window.selectObject (id);
	}
    }

    for (const QString& what : walker.broken) {
	std::cerr << "menus: undo leaves " << what.toStdString () << std::endl;
    }

    std::cout << "menus: " << walker.taken << " entries taken, " << walker.texts.size () << " different ones, "
	      << walker.dialogs.size () << " different dialogs, " << walker.broken.size () << " not undone"
	      << std::endl;

    for (const auto& [name, times] : walker.dialogs) {
	std::cout << "  " << times << " x " << name.toStdString () << std::endl;
    }

    return failures == 0 && walker.broken.isEmpty () && walker.taken > 300;
}
}
