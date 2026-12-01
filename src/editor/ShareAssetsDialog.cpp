#include "ShareAssetsDialog.h"
#include "EditorHelpers.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace Editor {
ShareAssetsDialog::ShareAssetsDialog (
    const std::vector<Layer>& layers, const std::vector<Effect>& effects, const QString& suggestedTitle, QWidget* parent
) : QDialog (parent), m_effects (effects) {
    setWindowTitle ("Publish Assets to Workshop");
    setMinimumWidth (480);

    auto* column = new QVBoxLayout (this);
    auto* alert = new QPushButton (
	"You are about to publish an Asset, not a wallpaper. Please do not publish whole wallpapers with this menu. If "
	"you want to publish a wallpaper, click this message."
    );

    alert->setFlat (true);
    alert->setCursor (Qt::PointingHandCursor);
    alert->setStyleSheet (
	"QPushButton { text-align: left; padding: 10px; background: #5a4a1d; border: 1px solid #94792c; color: "
	"#f3e3b0; }"
    );
    alert->setProperty ("wrap", true);
    column->addWidget (alert);
    connect (alert, &QPushButton::clicked, this, [this] {
	m_wallpaper = true;
	accept ();
    });

    column->addWidget (new QLabel ("Please choose what kind of assets you would like to share on the Workshop:"));
    m_type = new QComboBox;
    m_type->addItem ("Layers", "layers");
    m_type->addItem ("Effects", "effects");
    column->addWidget (m_type);

    m_layersBox = new QWidget;

    auto* layersColumn = new QVBoxLayout (m_layersBox);

    layersColumn->setContentsMargins (0, 0, 0, 0);

    if (layers.empty ()) {
	layersColumn->addWidget (new QLabel ("There are no eligible layers to choose for sharing."));
    } else {
	layersColumn->addWidget (new QLabel ("Select the layers that you would like to share:"));

	auto* scroll = new QScrollArea;
	auto* inner = new QWidget;
	auto* innerColumn = new QVBoxLayout (inner);

	for (const Layer& layer : layers) {
	    auto* check = new QCheckBox (layer.label.isEmpty () ? QString ("(%1)").arg (layer.kind) : layer.label);

	    check->setToolTip (layer.kind);
	    innerColumn->addWidget (check);
	    m_checks.emplace_back (layer.id, check);
	    connect (check, &QCheckBox::toggled, this, [this] { update (); });
	}

	innerColumn->addStretch (1);
	scroll->setWidget (inner);
	scroll->setWidgetResizable (true);
	scroll->setMinimumHeight (160);
	layersColumn->addWidget (scroll);

	m_variants = new QCheckBox ("Publish as asset pack. Users will be able to import each layer separately.");
	layersColumn->addWidget (m_variants);
    }

    column->addWidget (m_layersBox);

    m_effectsBox = new QWidget;

    auto* effectsColumn = new QVBoxLayout (m_effectsBox);

    effectsColumn->setContentsMargins (0, 0, 0, 0);
    m_effect = new QComboBox;

    if (effects.empty ()) {
	effectsColumn->addWidget (new QLabel ("There are no eligible effects to choose for sharing."));
    } else {
	effectsColumn->addWidget (new QLabel ("Select the effect that you would like to share:"));

	for (const Effect& effect : effects) {
	    m_effect->addItem (effect.name, effect.path);
	}

	effectsColumn->addWidget (m_effect);
    }

    column->addWidget (m_effectsBox);

    column->addWidget (new QLabel ("Title"));
    m_title = new QLineEdit (suggestedTitle);
    column->addWidget (m_title);
    column->addWidget (new QLabel ("Description"));
    m_description = new QPlainTextEdit;
    m_description->setMaximumHeight (80);
    column->addWidget (m_description);

    auto* buttons = okCancelBox (this);

    m_ok = buttons->button (QDialogButtonBox::Ok);
    column->addWidget (buttons);
    connect (m_type, &QComboBox::currentIndexChanged, this, [this] { update (); });
    connect (m_title, &QLineEdit::textChanged, this, [this] { update (); });
    update ();
}

void ShareAssetsDialog::update () {
    const bool layers = m_type->currentData ().toString () == "layers";
    int picked = 0;

    for (const auto& [id, check] : m_checks) {
	picked += check->isChecked () ? 1 : 0;
    }

    m_layersBox->setVisible (layers);
    m_effectsBox->setVisible (!layers);

    if (m_variants != nullptr) {
	m_variants->setVisible (picked >= 2);
    }

    m_ok->setEnabled (okEnabled ());
}

bool ShareAssetsDialog::okEnabled () const {
    if (m_title->text ().trimmed ().isEmpty ()) {
	return false;
    }

    if (m_type->currentData ().toString () == "layers") {
	return std::any_of (m_checks.begin (), m_checks.end (), [] (const auto& entry) {
	    return entry.second->isChecked ();
	});
    }

    return !m_effects.empty ();
}

ShareAssetsDialog::Choice ShareAssetsDialog::choice () const {
    Choice choice;

    choice.type = m_type->currentData ().toString ();
    choice.title = m_title->text ().trimmed ();
    choice.description = m_description->toPlainText ().trimmed ();
    choice.wallpaper = m_wallpaper;

    if (choice.type == "layers") {
	for (const auto& [id, check] : m_checks) {
	    if (check->isChecked ()) {
		choice.layers.push_back (id);
	    }
	}

	choice.variants = m_variants != nullptr && m_variants->isChecked () && choice.layers.size () > 1;
    } else {
	choice.effect = m_effect->currentData ().toString ();
    }

    return choice;
}

std::optional<ShareAssetsDialog::Choice> ShareAssetsDialog::ask (
    QWidget* parent, const std::vector<Layer>& layers, const std::vector<Effect>& effects, const QString& suggestedTitle
) {
    ShareAssetsDialog dialog (layers, effects, suggestedTitle, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.choice ();
}
}
