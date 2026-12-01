#include "UiTranslation.h"
#include "EditorHelpers.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QTabBar>
#include <QToolBar>
#include <QTreeWidget>

namespace Editor {
namespace {
    std::filesystem::path localeFolder (const QString& assets) {
	return QDir (assets).filePath ("../locale").toStdString ();
    }
}

UiTranslation::UiTranslation (WallpaperEngine::Editor::Translator translator) :
    m_translator (std::move (translator)) { }

void UiTranslation::uninstall () {
    for (UiTranslation* filter : qApp->findChildren<UiTranslation*> (Qt::FindDirectChildrenOnly)) {
	qApp->removeEventFilter (filter);
	delete filter;
    }

    qApp->setLayoutDirection (Qt::LeftToRight);
}

QStringList UiTranslation::languages (const QString& assets) {
    QStringList codes;

    if (assets.isEmpty ()) {
	return codes;
    }

    for (const std::string& code : WallpaperEngine::Editor::Translator::languages (localeFolder (assets))) {
	codes << QString::fromStdString (code);
    }

    return codes;
}

QString UiTranslation::saved () { return editorSettings ().value ("language", "en-us").toString (); }

void UiTranslation::save (const QString& code) { editorSettings ().setValue ("language", code); }

bool UiTranslation::install (const QString& assets, const QString& code) {
    WallpaperEngine::Editor::Translator translator;

    if (assets.isEmpty () || code.isEmpty () || code == "en-us"
	|| !translator.load (localeFolder (assets), code.toStdString ())) {
	return false;
    }

    auto* filter = new UiTranslation (std::move (translator));

    filter->setParent (qApp);
    qApp->installEventFilter (filter);

    if (WallpaperEngine::Editor::Translator::rightToLeft (code.toStdString ())) {
	qApp->setLayoutDirection (Qt::RightToLeft);
    }

    for (QWidget* top : QApplication::topLevelWidgets ()) {
	filter->translateWidget (top);

	for (QWidget* child : top->findChildren<QWidget*> ()) {
	    filter->translateWidget (child);
	}
    }

    return true;
}

QString UiTranslation::translate (const QString& text) const {
    if (text.isEmpty ()) {
	return text;
    }

    return QString::fromStdString (m_translator.translate (text.toStdString ()));
}

void UiTranslation::translateAction (QAction* action) const {
    if (action == nullptr) {
	return;
    }

    action->setText (translate (action->text ()));

    if (!action->toolTip ().isEmpty ()) {
	action->setToolTip (translate (action->toolTip ()));
    }
}

bool UiTranslation::eventFilter (QObject* object, QEvent* event) {
    if (event->type () == QEvent::Show && object->isWidgetType ()) {
	translateWidget (static_cast<QWidget*> (object));
    }

    return false;
}

void UiTranslation::translateWidget (QWidget* widget) {
    if (widget->isWindow () && !widget->windowTitle ().isEmpty ()) {
	widget->setWindowTitle (translate (widget->windowTitle ()));
    }

    if (!widget->toolTip ().isEmpty ()) {
	widget->setToolTip (translate (widget->toolTip ()));
    }

    if (auto* menu = qobject_cast<QMenu*> (widget)) {
	for (QAction* action : menu->actions ()) {
	    translateAction (action);
	}

	if (!menu->title ().isEmpty ()) {
	    menu->setTitle (translate (menu->title ()));
	}

	return;
    }

    if (auto* bar = qobject_cast<QMenuBar*> (widget)) {
	for (QAction* action : bar->actions ()) {
	    translateAction (action);
	}

	return;
    }

    if (auto* bar = qobject_cast<QToolBar*> (widget)) {
	for (QAction* action : bar->actions ()) {
	    translateAction (action);
	}

	return;
    }

    if (auto* button = qobject_cast<QAbstractButton*> (widget)) {
	if (button->text ().size () > 1) {
	    button->setText (translate (button->text ()));
	}

	return;
    }

    if (auto* label = qobject_cast<QLabel*> (widget)) {
	if (label->textFormat () != Qt::RichText && !label->text ().contains ('<')) {
	    label->setText (translate (label->text ()));
	}

	return;
    }

    if (auto* group = qobject_cast<QGroupBox*> (widget)) {
	group->setTitle (translate (group->title ()));

	return;
    }

    if (auto* tabs = qobject_cast<QTabBar*> (widget)) {
	for (int i = 0; i < tabs->count (); i++) {
	    tabs->setTabText (i, translate (tabs->tabText (i)));
	}

	return;
    }

    if (auto* edit = qobject_cast<QLineEdit*> (widget)) {
	if (!edit->placeholderText ().isEmpty ()) {
	    edit->setPlaceholderText (translate (edit->placeholderText ()));
	}

	return;
    }

    if (auto* tree = qobject_cast<QTreeWidget*> (widget)) {
	if (QTreeWidgetItem* header = tree->headerItem (); header != nullptr && !tree->isHeaderHidden ()) {
	    for (int i = 0; i < header->columnCount (); i++) {
		header->setText (i, translate (header->text (i)));
	    }
	}
    }
}
}
