#pragma once

#include <functional>

#include <QWidget>

#include <nlohmann/json.hpp>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QSpinBox;

namespace Editor {
// The Inverse kinematics settings of an IK chain's end bone (the puppet window's constraint keys): limb depth,
// behaviour (IK or rope), orientation controller, rotation when overstretched, the rope's settings and the rotation
// limits of an `ikce` bone. Shared by the Puppet Warp window and the Model Editor
class IkConstraintBox : public QWidget {
public:
    struct Options {
	// the rope's gravity, mass and friction too (the puppet's own simulation)
	bool ropePhysics = false;
	// number boxes take any value like the original's, else the range the compiler makes sense of
	bool unclamped = false;
	// the full rotation distance only shows while "Rotate when overstretched" is on
	bool distanceFollowsRotate = false;
    };

    explicit IkConstraintBox (const Options& options, QWidget* parent = nullptr);

    // values: every key the box shows, defaults already filled in (ikd ikm ikg ikr ikrd ikse ikfe ikrmin ikrmax, with
    // rope physics also ge m tf); chain: the bone ends an IK chain, limited: it has rotation limits
    void setConstraint (const nlohmann::json& values, bool chain, bool limited);

    // a key the user changed; the behaviour sends its own defaults for the rope's mass (and friction, controller and
    // rotation with rope physics) after `ikm`
    std::function<void (const char* key, const nlohmann::json& value)> onChange;
    // after a change that alters what the box shows (depth, behaviour, rotation)
    std::function<void ()> onRefresh;

private:
    void change (const char* key, const nlohmann::json& value);
    void refresh ();

    Options m_options;
    bool m_filling = false;
    QFormLayout* m_form = nullptr;
    QSpinBox* m_depth = nullptr;
    QComboBox* m_behavior = nullptr;
    QCheckBox* m_controller = nullptr;
    QCheckBox* m_rotate = nullptr;
    QSpinBox* m_rotateDistance = nullptr;
    QWidget* m_ropeBox = nullptr;
    QCheckBox* m_gravity = nullptr;
    QCheckBox* m_stretch = nullptr;
    QCheckBox* m_free = nullptr;
    QDoubleSpinBox* m_mass = nullptr;
    QDoubleSpinBox* m_friction = nullptr;
    QWidget* m_limits = nullptr;
    QDoubleSpinBox* m_min = nullptr;
    QDoubleSpinBox* m_max = nullptr;
};
}
