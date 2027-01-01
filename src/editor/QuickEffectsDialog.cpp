#include "QuickEffectsDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "WallpaperEngine/Editor/AssetJson.h"

namespace Editor {
QuickEffectsDialog::QuickEffectsDialog (
    const std::vector<WallpaperEngine::Editor::QuickEffects::Effect>& effects, const nlohmann::json& strings,
    bool automatic, QWidget* parent
) : QDialog (parent), m_effects (effects), m_automatic (automatic) {
    auto* layout = new QVBoxLayout (this);
    auto* form = new QFormLayout;
    auto* buttons = okCancelBox (this);

    setWindowTitle ("Quick Effects");
    setMinimumWidth (520);
    m_picture = addFileRow (form, "Picture", "The wallpaper's background");
    m_depth = addFileRow (
	form, "Depth map",
	"A grey picture of how near things are: white is near, black is the sky. Rain and snow land on it"
    );
    m_water = addFileRow (form, "Water mask", "A grey picture that is white where there is water");
    layout->addLayout (form);

    if (m_automatic) {
	for (QLineEdit* edit : { m_depth, m_water }) {
	    edit->setPlaceholderText ("Made from the picture");
	}
    } else {
	auto* note = new QLabel (
	    "With ONNX Runtime installed (libonnxruntime) the maps are made from the picture with the models of "
	    "Wallpaper Engine's assets."
	);

	note->setWordWrap (true);
	layout->addWidget (note);
    }

    layout->addWidget (formHeading ("Effects"));

    for (const auto& effect : m_effects) {
	auto* box = new QCheckBox (
	    QString::fromStdString (WallpaperEngine::Editor::stringField (strings, effect.text.c_str (), effect.id))
	);

	box->setObjectName (QString::fromStdString (effect.id));
	m_boxes.push_back (box);
	layout->addWidget (box);
	connect (box, &QCheckBox::toggled, this, [this] { refresh (); });
    }

    layout->addStretch (1);
    layout->addWidget (buttons);
    m_ok = buttons->button (QDialogButtonBox::Ok);
    refresh ();
}

QLineEdit* QuickEffectsDialog::addFileRow (QFormLayout* form, const QString& label, const QString& tip) {
    auto* holder = new QWidget;
    auto* row = new QHBoxLayout (holder);
    auto* edit = new QLineEdit;
    auto* browse = new QPushButton ("Browse...");

    row->setContentsMargins (0, 0, 0, 0);
    row->addWidget (edit, 1);
    row->addWidget (browse);
    edit->setToolTip (tip);
    form->addRow (label, holder);
    connect (edit, &QLineEdit::textChanged, this, [this] { refresh (); });
    connect (browse, &QPushButton::clicked, this, [this, edit, label] {
	const QString path
	    = QFileDialog::getOpenFileName (this, label, {}, "Pictures (*.png *.jpg *.jpeg *.bmp *.webp)");

	if (!path.isEmpty ()) {
	    edit->setText (path);
	}
    });

    return edit;
}

void QuickEffectsDialog::setMaps (const QString& depth, const QString& water) {
    m_depth->setText (depth);
    m_water->setText (water);
}

void QuickEffectsDialog::refresh () {
    const auto given = [this] (const QLineEdit* edit) {
	return edit->text ().isEmpty () ? m_automatic : QFileInfo (edit->text ()).isFile ();
    };
    const bool depth = given (m_depth);
    const bool water = given (m_water);

    for (size_t i = 0; i < m_boxes.size (); i++) {
	const bool usable = (depth || !m_effects[i].needsDepth) && (water || !m_effects[i].needsWater)
	    && (m_automatic || !m_effects[i].needsSky);

	m_boxes[i]->setEnabled (usable);
	m_boxes[i]->setToolTip (
	    usable                        ? QString ()
		: m_effects[i].needsSky   ? "Needs ONNX Runtime to cut out the sky"
		: m_effects[i].needsWater ? "Needs a water mask"
					  : "Needs a depth map"
	);
    }

    if (m_ok != nullptr) {
	m_ok->setEnabled (QFileInfo (m_picture->text ()).isFile () && !choice ().effects.empty ());
    }
}

QuickEffectsDialog::Choice QuickEffectsDialog::choice () const {
    Choice made { m_picture->text (), m_depth->text (), m_water->text (), {} };

    for (size_t i = 0; i < m_boxes.size (); i++) {
	if (m_boxes[i]->isEnabled () && m_boxes[i]->isChecked ()) {
	    made.effects.push_back (m_effects[i].id);
	}
    }

    return made;
}
}
