#include "ShaderDialog.h"
#include "EditorHelpers.h"

#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "WallpaperEngine/Editor/ShaderSnippets.h"

namespace Snippets = WallpaperEngine::Editor::ShaderSnippets;

namespace Editor {
ShaderDialog::ShaderDialog (const QString& effect, Files files, const QString& snippets, QWidget* parent) :
    QDialog (parent), m_files (std::move (files)) {
    auto* layout = new QVBoxLayout (this);
    auto* buttons = new QHBoxLayout;
    auto* close = new QPushButton ("Close");

    setWindowTitle ("Shader Editor - " + effect);
    resize (980, 680);
    m_file = new QComboBox;
    m_edit = new QPlainTextEdit;
    m_edit->setStyleSheet ("QPlainTextEdit { font-family: monospace; font-size: 13px; background-color: #1e1e1e; }");
    m_edit->setTabStopDistance (28);
    m_edit->setLineWrapMode (QPlainTextEdit::NoWrap);
    m_apply = new QPushButton ("Apply");
    m_apply->setProperty ("primary", true);
    m_snippets = new QPushButton ("Snippets");

    for (const auto& path : m_files.paths) {
	m_file->addItem (QString::fromStdString (path));
    }

    addSnippetMenu (snippets);
    buttons->addWidget (m_snippets);
    buttons->addStretch (1);
    buttons->addWidget (m_apply);
    buttons->addWidget (close);
    layout->addWidget (m_file);
    layout->addWidget (m_edit, 1);
    layout->addLayout (buttons);

    connect (m_file, &QComboBox::currentIndexChanged, this, [this] (int index) {
	if (index == m_shown) {
	    return;
	}

	if (!keepOrDrop ()) {
	    const QSignalBlocker blocker (m_file);

	    m_file->setCurrentIndex (m_shown);

	    return;
	}

	show (index);
    });
    connect (m_edit, &QPlainTextEdit::textChanged, this, [this] { m_apply->setEnabled (changed ()); });
    connect (m_apply, &QPushButton::clicked, this, &ShaderDialog::apply);
    connect (close, &QPushButton::clicked, this, &ShaderDialog::reject);
    show (0);
}

void ShaderDialog::show (int index) {
    if (index < 0 || index >= static_cast<int> (m_files.paths.size ())) {
	return;
    }

    m_shown = index;
    m_edit->setPlainText (
	QString::fromStdString (m_files.read (m_files.paths[static_cast<size_t> (index)])).remove ('\r')
    );
    // the field gives some characters back as others, that is no change yet
    m_saved = m_edit->toPlainText ();
    m_apply->setEnabled (false);
}

bool ShaderDialog::changed () const { return m_edit->toPlainText () != m_saved; }

void ShaderDialog::apply () {
    if (m_shown < 0) {
	return;
    }

    m_saved = m_edit->toPlainText ();
    m_files.write (m_files.paths[static_cast<size_t> (m_shown)], m_saved.toStdString ());
    m_apply->setEnabled (false);
}

bool ShaderDialog::keepOrDrop () {
    if (!changed ()) {
	return true;
    }

    const auto answer = QMessageBox::question (
	this, "Unsaved Changes", "There are unsaved changes. Do you want to keep them?",
	QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel
    );

    if (answer == QMessageBox::Yes) {
	apply ();
    }

    return answer != QMessageBox::Cancel;
}

void ShaderDialog::reject () {
    if (keepOrDrop ()) {
	QDialog::reject ();
    }
}

void ShaderDialog::addSnippetMenu (const QString& folder) {
    auto* menu = new QMenu (m_snippets);
    const auto change = [this] (const std::string& text) { replaceText (m_edit, text); };
    const auto text = [this] { return m_edit->toPlainText ().toStdString (); };
    const auto addUniforms = [&] (QMenu* to, const std::vector<Snippets::Entry>& entries) {
	for (const auto& entry : entries) {
	    to->addAction (QString::fromStdString (entry.label), this, [change, text, uniform = entry.uniform] {
		change (Snippets::addUniform (text (), uniform));
	    });
	}
    };
    auto* replace = menu->addMenu ("Replace Shader");

    for (const auto& [label, name] :
	 { std::pair { "Basic Effect Vertex Shader", "shader_vert_passthrough" },
	   std::pair { "Masked Effect Vertex Shader", "shader_vert_passthrough_masked" },
	   std::pair { "Basic Effect Fragment Shader", "shader_frag_passthrough" },
	   std::pair { "Masked Effect Fragment Shader", "shader_frag_passthrough_masked" } }) {
	const QString shader = snippetFile (QDir (folder).filePath (QString (name) + ".js"));

	replace->addAction (
		   label, this, [change, shader] { change (shader.toStdString ()); }
	)->setEnabled (!shader.isEmpty ());
    }

    auto* includes = menu->addMenu ("Add Include");

    for (const char* file : { "common.h", "common_blending.h", "common_fragment.h", "common_vertex.h" }) {
	includes->addAction (file, this, [change, text, file] { change (Snippets::addInclude (text (), file)); });
    }

    auto* constants = menu->addMenu ("Add Constant");

    for (const auto& group : Snippets::constants ()) {
	addUniforms (constants->addMenu (QString::fromStdString (group.label)), group.entries);
    }

    auto* samplers = constants->addMenu ("Texture Sampler");

    for (const auto& entry : Snippets::samplers ()) {
	samplers->addAction (
	    QString::fromStdString (entry.label), this, [this, change, text, annotation = entry.uniform.annotation] {
		if (const auto added = Snippets::addSampler (text (), annotation)) {
		    change (*added);
		} else {
		    QMessageBox::warning (
			this, windowTitle (), QString ("Cannot add more than %1 samplers.").arg (Snippets::SAMPLERS)
		    );
		}
	    }
	);
    }

    auto* variables = menu->addMenu ("Add Variable");

    addUniforms (variables, Snippets::variables ());

    for (const auto& [label, annotation] : Snippets::combos ()) {
	variables->addAction (QString::fromStdString (label), this, [change, text, annotation = annotation] {
	    change (Snippets::addCombo (text (), annotation));
	});
    }

    m_snippets->setMenu (menu);
}
}
