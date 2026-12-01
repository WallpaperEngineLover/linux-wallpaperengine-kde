#pragma once

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <QColor>
#include <QDialog>
#include <QImage>

#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetView.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QComboBox;
class QDoubleSpinBox;
class QSlider;
class QSpinBox;
class QVBoxLayout;

namespace Editor {
class JointCanvas;

// Edit Puppet Warp: the layer's picture with a chain of bones on it. A click on the picture adds a joint at the end of
// the chain (the first joint is the root, the bone that does not move), a joint can be dragged, a right click removes
// it. The mesh comes from the picture's alpha (Mesh subdivision), the weights from the skeleton (the editor's automatic
// ones) and the sway clip turns every bone but the root, each a little later than the one before it
class PuppetWarpDialog : public QDialog {
    Q_OBJECT

public:
    struct Settings {
	std::vector<std::pair<float, float>> joints;
	std::vector<int> parents;
	int subdivision = 2;
	bool sway = true;
	double swayDegrees = 8.0;
	int delayFrames = 3;
	nlohmann::json weights;
	std::vector<std::string> physics;
	std::vector<int> responsiveness;
	std::vector<std::string> names;
	std::vector<std::array<double, 3>> angles;
	std::vector<nlohmann::json> constraintKeys;
	std::vector<nlohmann::json> blendRules;

	struct Channel {
	    int id = 0;
	    double weight = 1.0;
	    WallpaperEngine::Editor::TextureImage picture;
	};
	std::vector<Channel> channels;
	bool alphaWriting = true;

	struct ClipMask {
	    std::string name;
	    bool invert = false;
	    bool hideGeometry = false;
	    QImage picture;
	};
	std::vector<ClipMask> clipMasks;
	std::vector<WallpaperEngine::Editor::IslandClipping> islands;

	bool extrusion = false;
	double extrusionScale = 1.0;
	std::vector<float> depth;
	int depthSubdivision = -1;
	std::vector<std::array<float, 2>> depthPositions;
    };

    static Settings defaultSettings (int width, int height);

    // the colour of bone `index` in the weights mode (`sub_1402FAF90`): hue index * 0.38196665 turns (the golden angle,
    // so neighbours differ), saturation down to 0.5 on every other group of 7 bones and value down to 0.75 on every
    // other group of 14; outside the weights mode the original's bones are white
    static QColor boneColour (int index);

    PuppetWarpDialog (
	const WallpaperEngine::Editor::TextureImage& image, const Settings& start, QWidget* parent = nullptr
    );

    [[nodiscard]] Settings settings () const;

    void addJointAt (QPointF pixel);
    void selectJoint (int index);
    [[nodiscard]] int jointRole (int index) const;
    void removeJoint (size_t index);
    [[nodiscard]] size_t jointCount () const;
    [[nodiscard]] nlohmann::json ikValue (const std::string& key) const;
    void refreshPhysicsRole ();
    void chooseSimulationMode (const std::string& mode) { setSimulationMode (mode); }
    [[nodiscard]] std::string simulationMode () const;
    [[nodiscard]] bool advancedLayout () const;
    void setIkValue (const std::string& key, const nlohmann::json& value);
    void setBone (size_t index, const std::string& name, const std::array<double, 3>& degrees);
    [[nodiscard]] double physicsFieldValue (const std::string& key) const;
    void addBlendRule (int target);
    void setBlendMode (size_t rule, const std::string& mode);
    [[nodiscard]] size_t blendRuleCount () const;
    void setWeightsMode (bool on);
    void paintAt (QPointF pixel, int kind);
    void setDepthMode (bool on);
    void paintDepthAt (QPointF pixel, int kind);
    WallpaperEngine::Editor::PuppetView& view3d () { return m_view; }
    void resetView3d ();
    void strokeStarted () { m_smudgeFrom.reset (); }
    [[nodiscard]] const std::vector<std::array<float, 2>>& depthPositions () const { return m_depthPositions; }
    [[nodiscard]] float depthNear (QPointF pixel) const;
    [[nodiscard]] bool hasPaintedDepth () const;
    bool importDepth (const QImage& picture);
    QImage exportDepth ();
    [[nodiscard]] float weightNear (QPointF pixel, int bone) const;
    [[nodiscard]] bool hasPaintedWeights () const { return m_weights != nullptr; }
    bool addChannel (const WallpaperEngine::Editor::TextureImage& picture, QString* error = nullptr);
    [[nodiscard]] size_t channelCount () const { return m_channels.size (); }
    size_t findIslands ();
    bool addClipMask (const std::string& name, const QImage& picture);
    void assignIsland (size_t island, int mask, bool additive);
    [[nodiscard]] size_t clipMaskCount () const { return m_clipMasks.size (); }

private:
    struct Layout {
	std::vector<std::pair<float, float>> joints;
	std::vector<int> parents;
	int subdivision = 0;

	bool operator== (const Layout& other) const {
	    return joints == other.joints && parents == other.parents && subdivision == other.subdivision;
	}
    };

    [[nodiscard]] Layout skeletonLayout () const;
    void refreshIk ();
    void refreshBlend ();
    void enterWeights (bool on);
    void enterDepth (bool on);
    void ensureEditor ();
    void paintDab (QPointF pixel);

    JointCanvas* m_canvas = nullptr;
    WallpaperEngine::Editor::TextureImage m_image;
    std::vector<uint8_t> m_alpha;
    std::unique_ptr<WallpaperEngine::Editor::PuppetWeightEditor> m_weights;
    Layout m_weightsFor;
    nlohmann::json m_startWeights;
    Layout m_startLayout;
    QCheckBox* m_paint = nullptr;
    QComboBox* m_physics = nullptr;
    QSlider* m_response = nullptr;
    QSlider* m_size = nullptr;
    QSlider* m_hardness = nullptr;
    QSlider* m_opacity = nullptr;
    QSlider* m_amount = nullptr;
    int m_brushKind = 0;
    QWidget* m_ikBox = nullptr;
    QSpinBox* m_ikDepth = nullptr;
    QComboBox* m_ikBehavior = nullptr;
    QCheckBox* m_ikController = nullptr;
    QCheckBox* m_ikRotate = nullptr;
    QSpinBox* m_ikRotateDistance = nullptr;
    QWidget* m_ikRope = nullptr;
    QCheckBox* m_ikGravity = nullptr;
    QCheckBox* m_ikStretch = nullptr;
    QCheckBox* m_ikFree = nullptr;
    QDoubleSpinBox* m_ikMass = nullptr;
    QDoubleSpinBox* m_ikFriction = nullptr;
    QWidget* m_ikLimits = nullptr;
    QDoubleSpinBox* m_ikMin = nullptr;
    QDoubleSpinBox* m_ikMax = nullptr;
    bool m_ikRefreshing = false;
    QComboBox* m_simMode = nullptr;
    QWidget* m_physBox = nullptr;
    QPushButton* m_layoutSimple = nullptr;
    QPushButton* m_layoutAdvanced = nullptr;
    QLabel* m_physicsLabel = nullptr;
    QWidget* m_boneBox = nullptr;
    QLineEdit* m_boneName = nullptr;
    QDoubleSpinBox* m_originX = nullptr;
    QDoubleSpinBox* m_originY = nullptr;
    std::array<QDoubleSpinBox*, 3> m_boneAngle {};
    bool m_boneRefreshing = false;
    void loadJoints (const Settings& initial);
    void addSkeletonControls (QVBoxLayout* side, const Settings& initial);
    void addPhysicsControls (QVBoxLayout* side);
    void buildIkBox ();
    void buildBlendBox ();
    void addWeightControls (QVBoxLayout* side);
    void addExtrusionControls (QVBoxLayout* side, const Settings& initial);
    void addChannelControls (QVBoxLayout* side, const Settings& initial);
    void addMaskControls (QVBoxLayout* side, const Settings& initial);
    void connectCanvas ();
    void buildBonePanel ();
    void refreshBone ();
    QWidget* m_simRow = nullptr;
    void refreshLayout ();
    std::map<std::string, QWidget*> m_physField;
    std::map<std::string, QWidget*> m_physRow;
    void buildPhysicsFields ();
    void setSimulationMode (const std::string& mode);
    void refreshPhysicsFields ();
    QWidget* m_blendBox = nullptr;
    QListWidget* m_blendList = nullptr;
    QComboBox* m_blendAdd = nullptr;
    QComboBox* m_blendMode = nullptr;
    QCheckBox* m_depthPaint = nullptr;
    QCheckBox* m_extrusion = nullptr;
    QDoubleSpinBox* m_extrusionScale = nullptr;
    int m_depthKind = 0;
    std::vector<float> m_depth;
    std::vector<std::array<float, 2>> m_depthPositions;
    WallpaperEngine::Editor::PuppetView m_view;
    std::optional<std::array<float, 2>> m_smudgeFrom;
    QCheckBox* m_shading = nullptr;
    int m_wireframeOpacity = 10;
    void ensureDepthPositions ();
    int m_depthFor = -1;
    QSpinBox* m_subdivision = nullptr;
    QCheckBox* m_sway = nullptr;
    QDoubleSpinBox* m_amplitude = nullptr;
    QSpinBox* m_delay = nullptr;
    void fillChannelList ();
    void fillClipLists ();
    [[nodiscard]] nlohmann::json lockedSource () const;

    std::vector<Settings::ClipMask> m_clipMasks;
    std::vector<WallpaperEngine::Editor::IslandClipping> m_islands;
    QListWidget* m_maskList = nullptr;
    QListWidget* m_islandList = nullptr;
    QComboBox* m_islandMask = nullptr;
    QCheckBox* m_islandAdditive = nullptr;
    QCheckBox* m_maskInvert = nullptr;
    QCheckBox* m_maskHide = nullptr;

    std::vector<Settings::Channel> m_channels;
    QListWidget* m_channelList = nullptr;
    QDoubleSpinBox* m_channelWeight = nullptr;
    QCheckBox* m_alphaWriting = nullptr;
    int m_width = 0;
    int m_height = 0;
};
}
