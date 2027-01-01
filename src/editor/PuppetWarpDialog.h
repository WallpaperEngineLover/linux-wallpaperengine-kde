#pragma once

#include <array>
#include <functional>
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
#include "WallpaperEngine/Editor/PuppetMesh.h"
#include "WallpaperEngine/Editor/PuppetMotion.h"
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
class IkConstraintBox;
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
	// the automatic mesh's padding (0..200, the editor offers 0..40) and holes; a new puppet of the original
	// starts with 7 and holes on
	int padding = 7;
	bool holes = true;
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
	// the ids in the original's puppet file, 0 for a joint without one yet
	std::vector<int> boneIds;

	// a joint of a puppet whose parts lie apart on a sheet (the PSD import): how far it moves to its place in the
	// assembled puppet, when it is drawn, and the layer it comes from
	struct Placed {
	    std::array<float, 2> shift {};
	    int priority = 0;
	    uint32_t source = 0;
	    // `priorityoffset` of the bone (Puppet Sheet Creation's background limbs), 0 for none
	    int offset = 0;
	    // the bone's entry of the reference pose, its alpha and transform, where the pose has more than shifts
	    std::vector<float> pose;

	    bool operator== (const Placed&) const = default;
	};
	std::vector<Placed> placed;
	// {"file", "weightshash"} and the PsdPuppet::Puppet::ids of the PSD
	nlohmann::json psd;
	// `weightislandhints` with the bone as a position in `joints`: [{"bone", "x", "y"}] (Puppet Sheet Creation)
	nlohmann::json islandHints = nlohmann::json::array ();

	struct Channel {
	    int id = 0;
	    double weight = 1.0;
	    WallpaperEngine::Editor::TextureImage picture;

	    bool operator== (const Channel&) const = default;
	};
	std::vector<Channel> channels;
	bool alphaWriting = true;

	struct ClipMask {
	    std::string name;
	    bool invert = false;
	    bool hideGeometry = false;
	    QImage picture;

	    bool operator== (const ClipMask&) const = default;
	};
	std::vector<ClipMask> clipMasks;
	std::vector<WallpaperEngine::Editor::IslandClipping> islands;

	nlohmann::json appearances = nlohmann::json::array ();
	nlohmann::json appearanceKeys = nlohmann::json::array ();
	int appearanceFrames = 60;

	// the mesh when the geometry is locked, else it comes from the picture
	WallpaperEngine::Editor::PuppetMesh::Mesh mesh;
	WallpaperEngine::Editor::PuppetMotion::Motion motion;

	bool extrusion = false;
	double extrusionScale = 1.0;
	std::vector<float> depth;
	int depthSubdivision = -1;
	std::vector<std::array<float, 2>> depthPositions;

	bool operator== (const Settings&) const = default;
    };

    static Settings defaultSettings (int width, int height);
    static std::vector<uint8_t> alphaOf (const WallpaperEngine::Editor::TextureImage& image, const Settings& settings);

    // the colour of bone `index` in the weights mode: hue index * 0.38196665 turns (the golden angle,
    // so neighbours differ), saturation down to 0.5 on every other group of 7 bones and value down to 0.75 on every
    // other group of 14; outside the weights mode the original's bones are white
    static QColor boneColour (int index);

    PuppetWarpDialog (
	const WallpaperEngine::Editor::TextureImage& image, const Settings& start, QWidget* parent = nullptr
    );

    [[nodiscard]] Settings settings () const;

    void addJointAt (QPointF pixel);
    void selectJoint (int index);
    void setSubdivision (int value);
    void placeJoint (double x, double y);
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
    // which islands the mesh is drawn with, for the view only (the eye of the original's list)
    void showIsland (int island, bool on);
    [[nodiscard]] size_t shownFaceCount () const;
    void setAppearances (const nlohmann::json& groups, const nlohmann::json& keys, int frames);
    const WallpaperEngine::Editor::PuppetMesh::Mesh& lockGeometry ();
    // an empty mesh unlocks it; the painted weights and depth go to the points next to where they were
    void setMesh (const WallpaperEngine::Editor::PuppetMesh::Mesh& mesh);
    void setMotion (const WallpaperEngine::Editor::PuppetMotion::Motion& motion);
    bool addClipMask (const std::string& name, const QImage& picture);
    void assignIsland (size_t island, int mask, bool additive);
    [[nodiscard]] size_t clipMaskCount () const { return m_clipMasks.size (); }

private:
    struct Layout {
	std::vector<std::pair<float, float>> joints;
	std::vector<int> parents;
	int subdivision = 0;
	int padding = 0;
	bool holes = false;
	nlohmann::json appearances;
	WallpaperEngine::Editor::PuppetMesh::Mesh mesh;

	bool operator== (const Layout& other) const = default;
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
    // points into m_alpha
    [[nodiscard]] WallpaperEngine::Editor::PuppetPicture pictureNow () const {
	return { m_width, m_height, m_alpha.data () };
    }
    std::unique_ptr<WallpaperEngine::Editor::PuppetWeightEditor> m_weights;
    Layout m_weightsFor;
    bool m_weightsPainted = false;
    // where the joints are after some were removed, -1 for those
    std::vector<int> m_jointPlaces;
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
    IkConstraintBox* m_ikBox = nullptr;
    bool m_physicsRefreshing = false;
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
    double m_startExtrusionScale = 1.0;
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
    QSpinBox* m_padding = nullptr;
    QCheckBox* m_holes = nullptr;
    QCheckBox* m_sway = nullptr;
    QDoubleSpinBox* m_amplitude = nullptr;
    double m_startAmplitude = 0.0;
    QSpinBox* m_delay = nullptr;
    void fillChannelList ();
    void fillClipLists ();
    [[nodiscard]] nlohmann::json lockedSource () const;

    std::vector<Settings::ClipMask> m_clipMasks;
    std::vector<WallpaperEngine::Editor::IslandClipping> m_islands;
    void addAppearanceControls (QVBoxLayout* side);
    void addGeometryControls (QVBoxLayout* side);
    void fillGeometry ();
    void editTopology ();
    void editShapes ();
    void editClips ();
    [[nodiscard]] QStringList jointNames () const;
    // the weights as they were painted, nothing when they are the automatic ones
    [[nodiscard]] nlohmann::json paintedWeights () const;
    [[nodiscard]] nlohmann::json plainSource () const;

    WallpaperEngine::Editor::PuppetMesh::Mesh m_mesh;
    WallpaperEngine::Editor::PuppetMotion::Motion m_motion;
    QLabel* m_geometry = nullptr;
    QLabel* m_motionSummary = nullptr;
    QPushButton* m_unlock = nullptr;
    void fillAppearances ();
    [[nodiscard]] WallpaperEngine::Editor::TextureImage sheetPicture () const;
    void followSheet ();
    [[nodiscard]] std::vector<std::pair<float, float>> centredJoints () const;
    // of the weights' mesh, which has to be there
    [[nodiscard]] size_t nearestPoint (QPointF pixel) const;
    void keepPainted (const std::function<void ()>& change);
    void changeLayout (const std::function<void ()>& change);
    void dropAutomaticWeights ();

    nlohmann::json m_appearances = nlohmann::json::array ();
    nlohmann::json m_appearanceKeys = nlohmann::json::array ();
    int m_appearanceFrames = 60;
    nlohmann::json m_psd;
    nlohmann::json m_islandHints = nlohmann::json::array ();
    QLabel* m_appearanceSummary = nullptr;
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
