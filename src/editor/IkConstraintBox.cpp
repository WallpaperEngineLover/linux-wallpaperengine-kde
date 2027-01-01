#include "IkConstraintBox.h"

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"

#include <cmath>
#include <numbers>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSpinBox>

using nlohmann::json;

namespace Editor {
IkConstraintBox::IkConstraintBox (const Options& options, QWidget* parent) : QWidget (parent), m_options (options) {
    constexpr int ANY = 1000000;
    const bool any = options.unclamped;

    m_form = new QFormLayout (this);
    m_form->setContentsMargins (0, 0, 0, 0);
    m_depth = any ? intSpin (-ANY, ANY) : intSpin (1, 32);
    m_behavior = new QComboBox;
    m_behavior->addItem ("Inverse kinematics", "");
    m_behavior->addItem ("Rope", "rope");
    m_controller = new QCheckBox ("Use orientation controller");
    m_rotate = new QCheckBox ("Rotate when overstretched");
    m_rotate->setToolTip (
	"The last bone will rotate to point towards the target controller when the chain is fully stretched out."
    );
    m_rotateDistance = intSpin (any ? -ANY : 0, ANY);
    m_ropeBox = new QWidget;

    auto* rope = new QFormLayout (m_ropeBox);

    rope->setContentsMargins (0, 0, 0, 0);

    if (options.ropePhysics) {
	m_gravity = new QCheckBox ("Gravity enabled");
	rope->addRow (m_gravity);
    }

    m_stretch = new QCheckBox ("Stretch enabled");
    m_free = new QCheckBox ("Free endpoint");
    rope->addRow (m_stretch);
    rope->addRow (m_free);

    if (options.ropePhysics) {
	m_mass = doubleSpin (-ANY, ANY, 1);
	m_friction = doubleSpin (-ANY, ANY, 1);
	rope->addRow ("Mass", m_mass);
	rope->addRow ("Friction", m_friction);
    }

    m_limits = new QWidget;

    auto* limits = new QFormLayout (m_limits);

    limits->setContentsMargins (0, 0, 0, 0);
    m_min = any ? doubleSpin (-ANY, ANY, 1) : doubleSpin (-360.0, 360.0, 1);
    m_max = any ? doubleSpin (-ANY, ANY, 1) : doubleSpin (-360.0, 360.0, 1);
    limits->addRow ("Min rotation", m_min);
    limits->addRow ("Max rotation", m_max);
    m_form->addRow ("Limb depth", m_depth);
    m_form->addRow ("Behavior", m_behavior);
    m_form->addRow (m_controller);
    m_form->addRow (m_rotate);
    m_form->addRow ("Full rotation distance", m_rotateDistance);
    m_form->addRow (m_ropeBox);
    m_form->addRow (m_limits);

    constexpr double radians = std::numbers::pi / 180.0;

    connect (m_depth, &QSpinBox::valueChanged, this, [this] (int value) {
	change ("ikd", value);
	refresh ();
    });
    // not `activated`: the same one again would put the mass and friction back
    connect (m_behavior, &QComboBox::currentIndexChanged, this, [this] (int index) {
	const std::string mode = m_behavior->itemData (index).toString ().toStdString ();
	const json preset
	    = WallpaperEngine::Editor::ObjectTemplates::physicsConstraints (mode == "rope" ? "ikrope4" : "ik2limbs", 0);

	change ("ikm", mode);
	change ("m", preset["m"]);

	if (m_options.ropePhysics) {
	    for (const char* key : { "tf", "ikg", "ikr" }) {
		change (key, preset[key]);
	    }
	}

	refresh ();
    });
    connect (m_controller, &QCheckBox::toggled, this, [this] (bool on) { change ("ikg", on); });
    connect (m_rotate, &QCheckBox::toggled, this, [this] (bool on) {
	change ("ikr", on);
	refresh ();
    });
    connect (m_rotateDistance, &QSpinBox::valueChanged, this, [this] (int value) { change ("ikrd", value); });
    connect (m_stretch, &QCheckBox::toggled, this, [this] (bool on) { change ("ikse", on); });
    connect (m_free, &QCheckBox::toggled, this, [this] (bool on) { change ("ikfe", on); });
    connect (m_min, &QDoubleSpinBox::valueChanged, this, [this] (double degrees) {
	change ("ikrmin", degrees * radians);
    });
    connect (m_max, &QDoubleSpinBox::valueChanged, this, [this] (double degrees) {
	change ("ikrmax", degrees * radians);
    });

    if (options.ropePhysics) {
	connect (m_gravity, &QCheckBox::toggled, this, [this] (bool on) { change ("ge", on); });
	connect (m_mass, &QDoubleSpinBox::valueChanged, this, [this] (double value) { change ("m", value); });
	connect (m_friction, &QDoubleSpinBox::valueChanged, this, [this] (double value) { change ("tf", value); });
    }
}

void IkConstraintBox::change (const char* key, const json& value) {
    if (!m_filling && onChange) {
	onChange (key, value);
    }
}

void IkConstraintBox::refresh () {
    if (!m_filling && onRefresh) {
	onRefresh ();
    }
}

void IkConstraintBox::setConstraint (const json& values, const bool chain, const bool limited) {
    constexpr double degrees = 180.0 / std::numbers::pi;
    const auto number = [&values] (const char* key, double fallback) {
	return WallpaperEngine::Editor::numberField (values, key, fallback);
    };
    const auto flag = [&values] (const char* key, bool fallback) {
	return WallpaperEngine::Editor::boolField (values, key, fallback);
    };
    const bool rope = WallpaperEngine::Editor::stringField (values, "ikm") == "rope";

    m_filling = true;
    m_depth->setValue (static_cast<int> (number ("ikd", 2)));
    m_behavior->setCurrentIndex (rope ? 1 : 0);
    m_controller->setChecked (flag ("ikg", true));
    m_rotate->setChecked (flag ("ikr", true));
    m_rotateDistance->setValue (static_cast<int> (std::lround (number ("ikrd", 25.0))));
    m_stretch->setChecked (flag ("ikse", true));
    m_free->setChecked (flag ("ikfe", false));
    m_min->setValue (number ("ikrmin", 0.0) * degrees);
    m_max->setValue (number ("ikrmax", std::numbers::pi) * degrees);

    if (m_options.ropePhysics) {
	m_gravity->setChecked (flag ("ge", false));
	m_mass->setValue (number ("m", 20.0));
	m_friction->setValue (number ("tf", 20.0));
    }

    m_form->setRowVisible (m_depth, chain);
    m_form->setRowVisible (m_behavior, chain);
    m_form->setRowVisible (m_controller, chain && !rope);
    m_form->setRowVisible (m_rotate, chain && !rope);
    m_form->setRowVisible (
	m_rotateDistance, chain && !rope && (!m_options.distanceFollowsRotate || m_rotate->isChecked ())
    );
    m_ropeBox->setVisible (chain && rope);
    m_limits->setVisible (limited);
    m_filling = false;
}
}
