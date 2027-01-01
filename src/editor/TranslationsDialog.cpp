#include "TranslationsDialog.h"

#include <algorithm>

#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QVBoxLayout>

#include "WallpaperEngine/Editor/StyledJsonWriter.h"

using nlohmann::json;

namespace Editor {
namespace {
    constexpr const char* INVALID = "border: 1px solid #e5575a;";

    // those of the installation, and what the wallpaper has texts for already (all there is without an installation)
    std::vector<std::string> languagesIn (const QString& locales, const json& localization) {
	std::vector<std::string> out { "en-us" };

	for (const QString& file : QDir (locales).entryList ({ "ui_*.json" }, QDir::Files, QDir::Name)) {
	    const std::string language = file.mid (3).chopped (5).toStdString ();

	    if (language != out.front ()) {
		out.push_back (language);
	    }
	}

	if (localization.is_object ()) {
	    for (const auto& [language, texts] : localization.items ()) {
		if (texts.is_object () && std::ranges::find (out, language) == out.end ()) {
		    out.push_back (language);
		}
	    }
	}

	return out;
    }

    QString labelOf (const QString& language) {
	if (language == "zh-chs" || language == "zh-cht") {
	    return language == "zh-chs" ? "简体中文" : "繁體中文";
	}

	const QLocale locale (QString (language).replace ('-', '_'));
	const QString name = locale.language () == QLocale::C ? QString () : locale.nativeLanguageName ();

	return name.isEmpty () ? language : name + " (" + language + ")";
    }
}

TranslationsDialog::TranslationsDialog (
    const json& properties, const json& localization, const QString& locales, QWidget* parent
) :
    QDialog (parent), m_texts (properties, localization, languagesIn (locales, localization)),
    m_builtIn (builtInTexts (QDir (locales).filePath ("ui_en-us.json"))) {
    auto* layout = new QVBoxLayout (this);
    auto* top = new QHBoxLayout;
    auto* copy = new QPushButton ("Copy all languages");
    auto* paste = new QPushButton ("Paste all languages");
    auto* list = new QWidget;
    auto* grid = new QGridLayout (list);
    auto* scroll = new QScrollArea;
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    setWindowTitle ("User Property Translations");
    resize (860, 600);
    m_language = new QComboBox;
    m_language->setObjectName ("language");

    for (const auto& language : languagesIn (locales, localization)) {
	const QString code = QString::fromStdString (language);

	m_language->addItem (labelOf (code), code);
    }

    copy->setToolTip (
	"Every text with every language as JSON, to be translated elsewhere and pasted back. Empty texts are ignored, "
	"English has to be there."
    );
    top->addWidget (new QLabel ("Language"));
    top->addWidget (m_language, 1);
    top->addWidget (copy);
    top->addWidget (paste);
    layout->addLayout (top);
    m_state = new QLabel;
    m_state->setWordWrap (true);
    layout->addWidget (m_state);

    for (size_t i = 0; i < m_texts.rows ().size (); i++) {
	addRow (grid, i);
    }

    if (m_rows.empty ()) {
	grid->addWidget (new QLabel ("There are no visible user property texts to translate."), 0, 0);
    }

    grid->setRowStretch (grid->rowCount (), 1);
    scroll->setWidgetResizable (true);
    scroll->setWidget (list);
    layout->addWidget (scroll, 1);
    layout->addWidget (buttons);
    m_ok = buttons->button (QDialogButtonBox::Ok);

    connect (buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect (m_language, &QComboBox::currentIndexChanged, this, [this] { fill (); });
    connect (copy, &QPushButton::clicked, this, [this] {
	QGuiApplication::clipboard ()->setText (
	    QString::fromStdString (WallpaperEngine::Editor::writeStyled (m_texts.exported ()))
	);
    });
    connect (paste, &QPushButton::clicked, this, [this] {
	const json read = json::parse (QGuiApplication::clipboard ()->text ().toStdString (), nullptr, false);

	if (read.is_discarded () || !m_texts.import (read)) {
	    QMessageBox::warning (
		this, windowTitle (), "The clipboard does not contain a valid user property translation object."
	    );
	}

	fill ();
    });
    fill ();
}

std::map<QString, QString> TranslationsDialog::builtInTexts (const QString& file) {
    QFile source (file);
    std::map<QString, QString> out;

    if (!source.open (QIODevice::ReadOnly)) {
	return out;
    }

    const QJsonObject texts = QJsonDocument::fromJson (source.readAll ()).object ();

    for (auto text = texts.begin (); text != texts.end (); ++text) {
	// the ones with markup are sentences of the interface
	if (text.key ().startsWith ("ui_editor_properties_") && !text.value ().toString ().contains ('<')) {
	    out[text.key ()] = text.value ().toString ();
	}
    }

    return out;
}

QString TranslationsDialog::language () const { return m_language->currentData ().toString (); }

void TranslationsDialog::selectLanguage (const QString& language) {
    m_language->setCurrentIndex (std::max (0, m_language->findData (language)));
}

void TranslationsDialog::addRow (QGridLayout* grid, size_t slot) {
    const auto& shown = m_texts.rows ()[slot];
    const int line = static_cast<int> (slot);
    auto* name = new QLineEdit;
    Row row;

    row.mode = new QComboBox;
    row.mode->addItems ({ "Custom translation", "Built-in translation" });
    row.builtIn = new QComboBox;

    std::vector<std::pair<QString, QString>> sorted;

    sorted.reserve (m_builtIn.size ());
    for (const auto& [key, text] : m_builtIn) {
	sorted.emplace_back (text, key);
    }

    std::sort (sorted.begin (), sorted.end (), [] (const auto& a, const auto& b) {
	return a.first.localeAwareCompare (b.first) < 0;
    });

    for (const auto& [text, key] : sorted) {
	row.builtIn->addItem (text, key);
    }

    if (const QString key = QString::fromStdString (shown.builtIn);
	!key.isEmpty () && row.builtIn->findData (key) < 0) {
	row.builtIn->addItem (key, key);
    }

    row.mode->setEnabled (row.builtIn->count () > 0);
    name->setValidator (new QRegularExpressionValidator (QRegularExpression ("[a-zA-Z0-9_]*"), name));
    name->setToolTip ("The name of the text in project.json, after user_");
    row.name = name;

    const QString what = QString::fromStdString (shown.property)
	+ (shown.option ? QString (" - option %1").arg (*shown.option + 1) : QString ());

    if (shown.multiline) {
	auto* text = new QPlainTextEdit;

	text->setFixedHeight (72);
	row.text = text;
	connect (text, &QPlainTextEdit::textChanged, this, [this, slot, text] {
	    if (!m_filling) {
		m_texts.setText (language ().toStdString (), slot, text->toPlainText ().toStdString ());
		check ();
	    }
	});
    } else {
	auto* text = new QLineEdit;

	row.text = text;
	connect (text, &QLineEdit::textEdited, this, [this, slot] (const QString& value) {
	    m_texts.setText (language ().toStdString (), slot, value.toStdString ());
	    check ();
	});
    }

    row.text->setObjectName (QString ("text%1").arg (slot));
    connect (name, &QLineEdit::textEdited, this, [this, slot] (const QString& value) {
	m_texts.setName (slot, value.toStdString ());
	fill ();
    });
    connect (row.mode, &QComboBox::activated, this, [this, slot] (int mode) {
	if (mode == 0) {
	    m_texts.setCustom (slot);
	} else {
	    m_texts.setBuiltIn (slot, m_rows[slot].builtIn->currentData ().toString ().toStdString ());
	}

	fill ();
    });
    connect (row.builtIn, &QComboBox::activated, this, [this, slot] {
	m_texts.setBuiltIn (slot, m_rows[slot].builtIn->currentData ().toString ().toStdString ());
	fill ();
    });

    grid->addWidget (new QLabel (what), line, 0);
    grid->addWidget (row.mode, line, 1);
    grid->addWidget (row.name, line, 2);
    grid->addWidget (row.text, line, 3);
    grid->addWidget (row.builtIn, line, 3);
    grid->setColumnStretch (3, 1);
    m_rows.push_back (row);
}

void TranslationsDialog::fill () {
    m_filling = true;

    for (size_t i = 0; i < m_rows.size (); i++) {
	const auto& slot = m_texts.rows ()[i];
	const auto& row = m_rows[i];
	const bool builtIn = !slot.builtIn.empty ();
	const QString text = QString::fromStdString (m_texts.text (language ().toStdString (), i));

	row.mode->setCurrentIndex (builtIn ? 1 : 0);
	row.builtIn->setVisible (builtIn);
	row.name->setVisible (!builtIn);
	row.text->setVisible (!builtIn);

	if (builtIn) {
	    row.builtIn->setCurrentIndex (row.builtIn->findData (QString::fromStdString (slot.builtIn)));
	}

	auto* name = qobject_cast<QLineEdit*> (row.name);

	if (const QString shown = QString::fromStdString (slot.token).mid (5); name->text () != shown) {
	    name->setText (shown);
	}

	if (auto* lines = qobject_cast<QPlainTextEdit*> (row.text)) {
	    lines->setPlainText (text);
	    lines->setPlaceholderText (QString::fromStdString (m_texts.text ("en-us", i)));
	} else if (auto* line = qobject_cast<QLineEdit*> (row.text)) {
	    line->setText (text);
	    line->setPlaceholderText (QString::fromStdString (m_texts.text ("en-us", i)));
	}
    }

    m_filling = false;
    check ();
}

void TranslationsDialog::check () {
    const auto state = m_texts.check ();

    m_state->setText (
	"Configured languages: " + QString::number (state.languages)
	+ (state.englishMissing
	       ? "\nEnglish is required as the fallback for every translated property when multiple languages are "
		 "configured. Add an English translation to each highlighted row."
	       : "")
    );
    m_ok->setEnabled (state.valid);

    for (size_t i = 0; i < m_rows.size (); i++) {
	m_rows[i].text->setStyleSheet (m_texts.rows ()[i].invalid ? INVALID : "");
    }
}
}
