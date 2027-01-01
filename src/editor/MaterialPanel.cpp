#include "MaterialPanel.h"

#include <algorithm>
#include <set>
#include <vector>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "EditorTheme.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/PropertyBinding.h"

using nlohmann::json;
namespace Schema = WallpaperEngine::Editor::MaterialSchema;

namespace Editor {
namespace {
    // the shaders the original's combo offers, by their file name
    const std::pair<const char*, const char*> SHADERS[] = { { "generic2", "generic2 (deprecated)" },
							    { "generic3", "generic3 (deprecated)" },
							    { "generic4", "Generic" },
							    { "foliage4", "Vegetation" },
							    { "fur4", "Fur" },
							    { "chroma4", "Chroma" } };

    QString number (double value) { return QString::number (value, 'g', 6); }

    QColor colourOf (const json& value) {
	return PropertyEditors::colourFromText (
	    value.is_string () ? value.get<std::string> () : std::string (), Qt::white
	);
    }
}

json& MaterialPanel::copied () {
    static json material = json::object ();

    return material;
}

MaterialPanel::MaterialPanel (QWidget* parent) : QScrollArea (parent) {
    setWidgetResizable (true);
    setFrameShape (QFrame::NoFrame);
    setStyleSheet ("QScrollArea { background-color: #14161a; } QLabel { font-size: 11px; }");
}

void MaterialPanel::setAssets (const QString& assets, const json& locale) {
    m_assets = assets;
    m_locale = locale.is_object () ? locale : json::object ();
}

void MaterialPanel::setEmbedded () {
    m_embedded = true;
    setVerticalScrollBarPolicy (Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy (Qt::ScrollBarAlwaysOff);
}

bool MaterialPanel::eventFilter (QObject* watched, QEvent* event) {
    const bool handled = QScrollArea::eventFilter (watched, event);

    if (m_embedded && watched == m_content
	&& (event->type () == QEvent::LayoutRequest || event->type () == QEvent::Resize)) {
	setFixedHeight (
	    m_layout->hasHeightForWidth () ? m_layout->totalHeightForWidth (viewport ()->width ())
					   : m_layout->totalSizeHint ().height ()
	);
    }

    return handled;
}

void MaterialPanel::setMaterial (const QString& name, const json& material) {
    m_name = name;
    m_material = material.is_object () ? material : json::object ();
    build ();
}

json& MaterialPanel::pass () {
    if (!m_material.contains ("passes") || !m_material["passes"].is_array () || m_material["passes"].empty ()) {
	m_material["passes"] = json::array ({ json::object () });
    }

    return m_material["passes"][0];
}

QString MaterialPanel::text (const std::string& key, const QString& fallback) const {
    if (m_locale.contains (key) && m_locale[key].is_string ()) {
	return QString::fromStdString (m_locale[key].get<std::string> ());
    }

    return fallback.isEmpty () ? QString::fromStdString (key) : fallback;
}

std::map<std::string, int> MaterialPanel::comboValues () const {
    std::map<std::string, int> values;
    const json& first
	= m_material.contains ("passes") && m_material["passes"].is_array () && !m_material["passes"].empty ()
	? m_material["passes"][0]
	: json::object ();
    const std::string shader = first.value ("shader", std::string ("generic4"));

    for (const auto& combo : Schema::describe (m_assets.toStdString (), shader).combos) {
	values[combo.name] = combo.defaultValue;
    }

    if (first.contains ("combos") && first["combos"].is_object ()) {
	for (const auto& [name, value] : first["combos"].items ()) {
	    values[name] = value.is_boolean () ? (value.get<bool> () ? 1 : 0)
		: value.is_number ()           ? static_cast<int> (value.get<double> ())
					       : 0;
	}
    }

    return values;
}

void MaterialPanel::edit (bool rebuild) {
    emit changed (m_material);

    if (rebuild) {
	build ();
    }
}

void MaterialPanel::addHeading (const QString& title) {
    auto* heading = new QLabel (title);

    heading->setStyleSheet ("font-size: 20px; padding-top: 10px;");
    m_layout->addWidget (heading);
}

void MaterialPanel::buildShaderRow (const std::string& shader) {
    m_layout->addWidget (new QLabel ("Shader"));

    auto* shaders = new QComboBox;
    int current = -1;

    for (const auto& [file, label] : SHADERS) {
	shaders->addItem (label, QString (file));

	if (shader == file) {
	    current = shaders->count () - 1;
	}
    }

    if (current < 0) {
	shaders->addItem (QString::fromStdString (shader), QString::fromStdString (shader));
	current = shaders->count () - 1;
    }

    shaders->setCurrentIndex (current);
    connect (shaders, &QComboBox::activated, this, [this, shaders] (int index) {
	pass ()["shader"] = shaders->itemData (index).toString ().toStdString ();
	edit (true);
    });
    m_layout->addWidget (shaders);
}

void MaterialPanel::buildOptionRows (const Schema::Schema& schema, const std::map<std::string, int>& values) {
    std::set<std::string> mapCombos;

    for (const auto& texture : schema.textures) {
	if (!texture.combo.empty ()) {
	    mapCombos.insert (texture.combo);
	}
    }

    bool optionsShown = false;

    for (const auto& combo : schema.combos) {
	if (mapCombos.count (combo.name) > 0 || combo.name == "FOG" || !combo.label.starts_with ("ui_")
	    || !Schema::satisfied (combo.require, values)) {
	    continue;
	}

	if (!optionsShown) {
	    addHeading ("Options");
	    optionsShown = true;
	}

	const std::string key = combo.name;
	const int value = values.at (key);

	if (!combo.options.empty ()) {
	    auto* optionLabel = new QLabel (text (combo.label));

	    optionLabel->setToolTip (QString::fromStdString (key));
	    m_layout->addWidget (optionLabel);

	    auto* box = new QComboBox;

	    for (const auto& [label, optionValue] : combo.options) {
		box->addItem (text (label), optionValue);
		box->setCurrentIndex (optionValue == value ? box->count () - 1 : box->currentIndex ());
	    }

	    connect (box, &QComboBox::activated, this, [this, box, key] (int index) {
		pass ()["combos"][key] = box->itemData (index).toInt ();
		edit (true);
	    });
	    m_layout->addWidget (box);

	    continue;
	}

	auto* row = new QWidget;
	auto* line = new QHBoxLayout (row);
	auto* check = new QCheckBox;

	line->setContentsMargins (0, 0, 0, 0);
	auto* checkLabel = new QLabel (text (combo.label));

	checkLabel->setToolTip (QString::fromStdString (key));
	line->addWidget (checkLabel, 1);
	check->setChecked (value != 0);
	line->addWidget (check);
	connect (check, &QCheckBox::toggled, this, [this, key] (bool on) {
	    pass ()["combos"][key] = on ? 1 : 0;
	    edit (true);
	});
	m_layout->addWidget (row);
    }
}

void MaterialPanel::buildTextureRows (const Schema::Schema& schema, const std::map<std::string, int>& values) {
    struct MapRow {
	int slot;
	QString label;
	std::string combo;
	std::string component;
    };
    std::vector<MapRow> maps;

    for (const auto& texture : schema.textures) {
	if (texture.hidden || !Schema::satisfied (texture.require, values)
	    || (texture.label.empty () && texture.components.empty ())) {
	    continue;
	}

	if (!texture.components.empty ()) {
	    for (const auto& [label, combo] : texture.components) {
		maps.push_back ({ texture.slot, text (label), texture.combo, combo });
	    }
	} else {
	    maps.push_back ({ texture.slot, text (texture.label), texture.combo, std::string () });
	}
    }

    if (!maps.empty ()) {
	addHeading ("Textures");
    }

    const json& textures
	= pass ().contains ("textures") && pass ()["textures"].is_array () ? pass ()["textures"] : json::array ();

    for (const MapRow& slot : maps) {
	auto* row = new QWidget;
	auto* line = new QHBoxLayout (row);
	auto* tile = new QLabel;
	auto* column = new QVBoxLayout;
	const bool set = static_cast<size_t> (slot.slot) < textures.size ()
	    && textures[static_cast<size_t> (slot.slot)].is_string ();
	std::string shown = set ? textures[static_cast<size_t> (slot.slot)].get<std::string> () : std::string ();

	for (const auto& texture : schema.textures) {
	    if (!set && texture.slot == slot.slot) {
		shown = texture.defaultTexture;
	    }
	}

	QPixmap picture (72, 72);

	picture.fill (shown == "util/white" ? QColor (Qt::white) : QColor ("#1d2733"));

	const QPixmap made = shown.empty () || shown == "util/white" || !m_provider
	    ? QPixmap ()
	    : m_provider (QString::fromStdString (shown));

	if (const auto known = m_pictures.find (QString::fromStdString (shown));
	    known != m_pictures.end () && !known->second.isNull ()) {
	    picture = known->second.scaled (72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	} else if (!made.isNull ()) {
	    picture = made.scaled (72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	} else if (shown.empty ()) {
	    QPainter painter (&picture);

	    painter.setPen (QPen (QColor (Qt::white), 6));
	    painter.drawLine (20, 20, 52, 52);
	    painter.drawLine (52, 20, 20, 52);
	}

	tile->setPixmap (picture);
	tile->setToolTip (QString::fromStdString (shown));
	line->setContentsMargins (0, 4, 0, 4);
	line->addWidget (tile);
	column->addWidget (new QLabel (slot.label));

	auto* browse = new QPushButton (Icons::icon ("folder-open", Colours::text, 12), " Browse");

	browse->setProperty ("primary", true);
	browse->setMinimumHeight (24);
	connect (browse, &QPushButton::clicked, this, [this, slot] {
	    emit browseTextureRequested (
		slot.slot, QString::fromStdString (slot.component.empty () ? slot.combo : slot.component)
	    );
	});
	column->addWidget (browse);

	const json user
	    = WallpaperEngine::Editor::PropertyBinding::userTexture (pass (), static_cast<size_t> (slot.slot));
	auto* bind = new QPushButton (user.is_null () ? " Bind" : " Bound");
	auto* menu = new QMenu (bind);

	bind->setIcon (Icons::icon ("more", Colours::text, 12));
	bind->setMenu (menu);
	connect (menu, &QMenu::aboutToShow, this, [this, menu, user, slot] {
	    menu->clear ();
	    emit textureMenuRequested (menu, user, [this, slot] (const QString& name) {
		WallpaperEngine::Editor::PropertyBinding::setUserTexture (
		    pass (), static_cast<size_t> (slot.slot), name.toStdString ()
		);
		emit changed (m_material);
		QTimer::singleShot (0, this, [this] { build (); });
	    });
	});
	column->addWidget (bind);

	if (!user.is_null ()) {
	    auto* bound = new QLabel (
		"[" + QString::fromStdString (user.is_string () ? user.get<std::string> () : user.value ("name", ""))
		+ "]"
	    );

	    column->addWidget (bound);
	}

	if (!shown.empty ()) {
	    auto* path = new QLabel (QString::fromStdString (shown));

	    path->setStyleSheet ("font-style: italic; color: #9aa0ab;");
	    column->addWidget (path);
	}

	line->addLayout (column, 1);
	m_layout->addWidget (row);
    }
}

void MaterialPanel::buildConstantRows (
    const Schema::Schema& schema, const std::map<std::string, int>& values, const std::filesystem::path& assets,
    const std::string& shader
) {
    const std::set<std::string> used = Schema::usedUniforms (assets, shader, values);
    std::map<std::string, std::vector<const Schema::Constant*>> groups;

    for (const auto& constant : schema.constants) {
	if (!constant.hidden && used.count (constant.uniform) > 0 && Schema::satisfied (constant.require, values)) {
	    groups[constant.group].push_back (&constant);
	}
    }

    std::vector<std::pair<QString, std::string>> order;

    order.reserve (groups.size ());
    for (const auto& [group, members] : groups) {
	order.emplace_back (group.empty () ? QString () : text (group), group);
    }

    std::sort (order.begin (), order.end (), [] (const auto& a, const auto& b) {
	return a.first.isEmpty () != b.first.isEmpty () ? a.first.isEmpty () : a.first < b.first;
    });

    for (const auto& [title, group] : order) {
	addHeading (title.isEmpty () ? "Shader" : title);

	auto members = groups[group];

	std::sort (members.begin (), members.end (), [this] (const auto* a, const auto* b) {
	    return text (a->label) < text (b->label);
	});

	for (const Schema::Constant* constant : members) {
	    const std::string key = constant->key;
	    const json& stored = pass ().contains ("constantshadervalues")
		    && pass ()["constantshadervalues"].is_object () && pass ()["constantshadervalues"].contains (key)
		? pass ()["constantshadervalues"][key]
		: constant->defaultValue;

	    auto* constantLabel = new QLabel (text (constant->label));

	    constantLabel->setToolTip (QString::fromStdString (key));
	    m_layout->addWidget (constantLabel);

	    if (constant->glslType == "vec3" && stored.is_string ()) {
		auto* button = new QPushButton;
		const QColor colour = colourOf (stored);

		button->setFixedSize (46, 26);
		button->setStyleSheet (
		    QString ("QPushButton { background-color: %1; border: 1px solid #3a3f4a; }").arg (colour.name ())
		);
		connect (button, &QPushButton::clicked, this, [this, key, colour] {
		    const QColor chosen = QColorDialog::getColor (colour, this, "Color");

		    if (chosen.isValid ()) {
			pass ()["constantshadervalues"][key] = PropertyEditors::formatColour (chosen);
			edit (true);
		    }
		});
		m_layout->addWidget (button, 0, Qt::AlignLeft);

		continue;
	    }

	    if (!stored.is_number ()) {
		continue;
	    }

	    auto* holder = new QWidget;
	    auto* line = new QHBoxLayout (holder);
	    auto* field = new QLineEdit (number (stored.get<double> ()));

	    line->setContentsMargins (0, 0, 0, 0);
	    field->setFixedWidth (58);
	    field->setFixedHeight (22);
	    field->setProperty ("shown", field->text ());

	    QSlider* bar = nullptr;
	    const double low = constant->hasRange ? constant->minimum : 0.0;
	    const double high = constant->hasRange ? constant->maximum : 1.0;

	    if (constant->hasRange && high > low) {
		bar = new QSlider (Qt::Horizontal);
		bar->setRange (0, 1000);
		bar->setValue (
		    static_cast<int> ((std::clamp (stored.get<double> (), low, high) - low) / (high - low) * 1000.0)
		);
		line->addWidget (bar, 1);
		connect (bar, &QSlider::valueChanged, this, [this, key, field, low, high] (int position) {
		    const double now = low + position / 1000.0 * (high - low);
		    const QSignalBlocker blocker (field);

		    field->setText (number (now));
		    field->setProperty ("shown", field->text ());
		    pass ()["constantshadervalues"][key] = now;
		    edit (false);
		});
	    }

	    line->addWidget (field, bar == nullptr ? 1 : 0);
	    connect (field, &QLineEdit::editingFinished, this, [this, key, field, bar, low, high] {
		bool ok = false;
		const double typed = field->text ().trimmed ().replace (',', '.').toDouble (&ok);

		// the field shows a rounded number, leaving it again does not write that
		if (!ok || field->text () == field->property ("shown").toString ()) {
		    return;
		}

		field->setProperty ("shown", field->text ());
		pass ()["constantshadervalues"][key] = typed;

		if (bar != nullptr) {
		    const QSignalBlocker blocker (bar);

		    bar->setValue (static_cast<int> ((std::clamp (typed, low, high) - low) / (high - low) * 1000.0));
		}

		edit (false);
	    });
	    m_layout->addWidget (holder);
	}
    }
}

QComboBox*
MaterialPanel::addStateRow (const char* key, const char* label, const char* fallback, const StateGroups& groups) {
    auto* stateLabel = new QLabel (text (label));
    auto* box = new QComboBox;
    const json& stored = pass ().contains (key) ? pass ()[key] : json ();
    const QString now = QString::fromStdString (stored.is_string () ? stored.get<std::string> () : fallback);

    for (const auto& group : groups) {
	if (box->count () > 0) {
	    box->insertSeparator (box->count ());
	}

	for (const auto& [value, name] : group) {
	    box->addItem (text (name), QString::fromStdString (value));
	}
    }

    if (box->findData (now) < 0) {
	box->addItem (now, now);
    }

    stateLabel->setToolTip (key);
    box->setObjectName (key);
    box->setCurrentIndex (box->findData (now));
    connect (box, &QComboBox::activated, this, [this, box, key] (int index) {
	pass ()[key] = box->itemData (index).toString ().toStdString ();
	edit (true);
    });
    m_layout->addWidget (stateLabel);
    m_layout->addWidget (box);

    return box;
}

void MaterialPanel::addStateCheck (const char* key, const char* label, bool fallback) {
    auto* row = new QWidget;
    auto* line = new QHBoxLayout (row);
    auto* name = new QLabel (text (label));
    auto* check = new QCheckBox;
    const json& stored = pass ().contains (key) ? pass ()[key] : json ();

    name->setToolTip (key);
    name->setWordWrap (true);
    check->setObjectName (key);
    check->setChecked (stored.is_boolean () ? stored.get<bool> () : fallback);
    line->setContentsMargins (0, 0, 0, 0);
    line->addWidget (name, 1);
    line->addWidget (check);
    connect (check, &QCheckBox::toggled, this, [this, key] (bool on) {
	pass ()[key] = on;
	edit (false);
    });
    m_layout->addWidget (row);
}

void MaterialPanel::buildRenderStates (const std::string& shader, const std::map<std::string, int>& values) {
    static const StateGroups SWITCH
	= { { { "enabled", "ui_editor_properties_enabled" }, { "disabled", "ui_editor_properties_disabled" } } };
    static const StateGroups CULLING
	= { { { "normal", "ui_editor_properties_normal" }, { "nocull", "ui_editor_properties_no_cull" } } };

    addHeading (text ("ui_editor_properties_rendering", "Rendering"));

    const auto* blending
	= addStateRow ("blending", "ui_editor_properties_blending", "normal", Schema::blendingsOf (shader));
    const bool solid = Schema::writesDepth (blending->currentData ().toString ().toStdString ());

    addStateRow ("colorwrite", "ui_editor_properties_color_write", "enabled", SWITCH);

    const auto* depthTest = addStateRow ("depthtest", "ui_editor_properties_depth_test", "enabled", SWITCH);

    addStateRow ("depthwrite", "ui_editor_properties_depth_write", "enabled", SWITCH)
	->setEnabled (solid && depthTest->currentData ().toString () == "enabled");
    addStateRow ("cullmode", "ui_editor_properties_culling", "normal", CULLING);

    if (!Schema::castsShadow (shader, values)) {
	return;
    }

    addStateCheck ("castshadow", "ui_editor_properties_cast_shadow", true);

    if (!solid) {
	addStateCheck ("castshadowalphatocoverage", "ui_editor_properties_cast_shadow_as_alpha_to_coverage", false);
    }
}

void MaterialPanel::buildCopyPasteRow () {
    // all of the material to another one (the original's Copy and Paste buttons)
    auto* line = new QFrame;
    auto* buttons = new QWidget;
    auto* row = new QHBoxLayout (buttons);
    auto* copy = new QPushButton (Icons::icon ("copy", Colours::text, 12), " Copy");
    auto* paste = new QPushButton (Icons::icon ("paste", Colours::text, 12), " Paste");

    line->setFrameShape (QFrame::HLine);
    line->setStyleSheet ("color: #7567f0;");
    row->setContentsMargins (0, 0, 0, 0);
    row->addWidget (copy);
    row->addWidget (paste);
    paste->setEnabled (!copied ().empty ());
    connect (copy, &QPushButton::clicked, this, [this, paste] {
	copied () = m_material;
	paste->setEnabled (true);
    });
    connect (paste, &QPushButton::clicked, this, [this] {
	if (!copied ().empty ()) {
	    m_material = copied ();
	    edit (true);
	}
    });
    m_layout->addStretch (1);
    m_layout->addWidget (line);
    m_layout->addWidget (buttons);
}

void MaterialPanel::build () {
    const int scroll = verticalScrollBar ()->value ();

    // one of its boxes may be what builds the panel anew, and Qt still uses it after the signal
    if (m_content != nullptr) {
	// a field that is hidden with a number not entered yet announces it, the material is another one by now
	for (auto* field : m_content->findChildren<QLineEdit*> ()) {
	    field->blockSignals (true);
	}

	takeWidget ();
	m_content->hide ();
	m_content->deleteLater ();
    }

    m_content = new QWidget;
    m_content->setObjectName ("materialContent");
    m_content->setStyleSheet ("#materialContent { background-color: #14161a; }");
    m_layout = new QVBoxLayout (m_content);
    m_layout->setContentsMargins (m_embedded ? 0 : 10, m_embedded ? 0 : 12, m_embedded ? 0 : 10, 10);
    m_layout->setSpacing (4);
    setWidget (m_content);

    auto* title = new QLabel ("Material");
    auto* name = new QLabel (QFileInfo (m_name).completeBaseName ());

    title->setStyleSheet ("font-size: 20px;");
    name->setStyleSheet ("font-style: italic;");
    m_layout->addWidget (title);
    m_layout->addWidget (name);

    if (m_embedded) {
	title->hide ();
    }

    const std::string shader = pass ().value ("shader", std::string ("generic4"));
    const std::filesystem::path assets = m_assets.toStdString ();
    const Schema::Schema schema = Schema::describe (assets, shader);
    const std::map<std::string, int> values = comboValues ();

    buildShaderRow (shader);

    buildOptionRows (schema, values);

    buildTextureRows (schema, values);

    buildConstantRows (schema, values, assets, shader);

    buildRenderStates (shader, values);

    buildCopyPasteRow ();

    verticalScrollBar ()->setValue (scroll);
}
}
