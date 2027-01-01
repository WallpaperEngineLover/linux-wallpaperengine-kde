#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QString>
#include <QStringList>

#include <nlohmann/json.hpp>

#include "MachinePreview.h"
#include "WallpaperEngine/Editor/SkeletalIkPreview.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QListWidget;
class QSlider;
class QSpinBox;
class QTimer;
class QTabWidget;
class QVBoxLayout;

class QLayout;

namespace Editor {
class IkConstraintBox;
class SkeletonView;
class FrameSlider;

// The original's Model Editor of a 3D model (2.8.42, editormodeleditormodal.html): tabs that show the
// model's files, import settings and statistics (General, WE 2.9) and edit what its json keeps under "editor": clips
// cut from the animations (start and end frame, frame offset, Match loop, a Motion root bone with the position and
// rotation axes it carries), further FBX files whose animations join the model's, attachments (a bone, an origin and
// angles), events on an animation or clip (a name and a frame) and the physics settings of every bone. Without the
// original's 3D preview: the values are typed.
class AnimationGraphPage;

class ModelEditorDialog : public QDialog {
    Q_OBJECT

public:
    enum Tab {
	GeneralTab = 0,
	AnimationTab,
	StateMachinesTab,
	AttachmentsTab,
	EventsTab,
	ConstraintsTab,
	BlendLayersTab,
	TransitionsTab
    };

    struct Animation {
	std::string name;
	uint32_t id = 0;
	int length = 0;
	float fps = 30.0f;
	std::vector<std::vector<std::array<float, 16>>> poses;
	// the events in the compiled clip: seconds, json
	std::vector<std::pair<float, std::string>> events;
    };

    struct Input {
	std::vector<Animation> animations;
	std::vector<std::string> bones;
	std::vector<int> parents;
	std::vector<std::array<float, 16>> bindPose;
	using Mesh = WallpaperEngine::Editor::SkeletalModel::MeshInfo;
	std::vector<Mesh> meshes;
	std::vector<WallpaperEngine::Editor::BoneBox> boxes;
	std::string path;
	size_t transparentPasses = 0;
	bool hasVertexColors = false;
	bool vertexColors = false;
	std::function<QImage (const std::string& label)> texture;
	nlohmann::json editor = nlohmann::json::object ();
	std::function<std::string ()> addFbx;
	std::function<std::vector<Animation> (const std::vector<std::string>& files)> animationsWith;
	std::function<bool (const std::string& file)> inProject;
	nlohmann::json layers = nlohmann::json::array ();
	int firstLayerId = 1;
	// the options file's `separatedtrs` (WE 2.9 "Transform composition")
	bool separatedTrs = false;
	bool embedded = false;
	// called on the GUI thread, it reads what the solve needs and returns the solve itself, which runs on a worker
	std::function<std::function<WallpaperEngine::Editor::IkPoses ()> (const nlohmann::json& editor)> ikPoses;
    };

    static Input inputFrom (const WallpaperEngine::Editor::SkeletalModel& compiled);

    explicit ModelEditorDialog (Input input, QWidget* parent = nullptr);

    [[nodiscard]] nlohmann::json editor () const;
    [[nodiscard]] nlohmann::json animationLayers () const { return m_layers; }
    [[nodiscard]] bool separatedTrs () const;
    [[nodiscard]] bool vertexColors () const;
    [[nodiscard]] QString statistic (const char* name) const;
    void setDebug (const char* name, bool on);
    void addLayer (uint32_t animation);
    void addFbxFile (const std::string& file);
    void removeFbxFile (int row);
    [[nodiscard]] size_t animationCount () const { return m_input.animations.size (); }
    [[nodiscard]] bool solvingIk () const { return m_solving.has_value (); }
    [[nodiscard]] AnimationGraphPage* graphPage () const { return m_graph; }
    [[nodiscard]] QString fileLabel (int row) const;
    [[nodiscard]] bool presetAllowed (const std::string& bone, const std::string& preset);
    void setLayerValue (size_t layer, const std::string& key, const nlohmann::json& value);

    void addClip (size_t animation);
    [[nodiscard]] size_t clipCount () const { return m_clips.size (); }
    void setClipRange (size_t clip, int start, int end);
    void addAttachment (const std::string& bone);
    void addEvent (size_t target, const std::string& name, int frame);
    void setConstraint (const std::string& bone, const nlohmann::json& config);
    void setTab (Tab tab);
    void clickView (double x, double y);
    [[nodiscard]] QSize viewSize () const;
    [[nodiscard]] std::array<double, 3> bonePosition (size_t bone) const;
    void pickBone (int bone) { previewBonePicked (bone); }
    void choosePreset (const std::string& bone, const std::string& preset, int responsiveness);
    void setTip (int bone, bool given);
    // where the tip handle is in the view, and dragging it there
    [[nodiscard]] QPointF tipHandle () const;
    void dragTip (QPointF from, QPointF to);
    [[nodiscard]] std::vector<int> eventMarks () const;
    [[nodiscard]] size_t eventCount () const { return m_events.size (); }
    [[nodiscard]] size_t shownBoxes () const;

private:
    QComboBox* m_composition = nullptr;
    QCheckBox* m_vertexColors = nullptr;
    std::map<std::string, QLabel*> m_statistics;
    struct Clip {
	uint32_t id = 0;
	std::string name;
	std::string animation;
	int start = 0;
	int end = 0;
	int frameOffset = 0;
	bool matchLoop = false;
	std::string rootMotion;
	uint32_t motionFlags = 0;
	nlohmann::json extra = nlohmann::json::object ();
    };

    struct Attachment {
	std::string name;
	std::string bone;
	std::array<double, 3> origin { 0, 0, 0 };
	std::array<double, 3> angles { 0, 0, 0 };
	// the matrix in the file and what was read from it: it stays as it is until one of them is changed
	std::string given;
	std::array<double, 3> givenOrigin { 0, 0, 0 };
	std::array<double, 3> givenAngles { 0, 0, 0 };
	nlohmann::json extra = nlohmann::json::object ();
    };

    struct EventRow {
	std::string name;
	int frame = 0;
	uint32_t clip = 0;
	nlohmann::json extra = nlohmann::json::object ();
	bool embedded = false;
    };

    void readOtherKeys (const nlohmann::json& editor);
    void readClips (const nlohmann::json& editor);
    void readFiles (const nlohmann::json& editor);
    void readAttachments (const nlohmann::json& editor);
    void readEvents (const nlohmann::json& editor);
    void readConstraints (const nlohmann::json& editor);
    void buildLayout (QVBoxLayout* layout);
    void connectSignals ();
    void buildFooter (QVBoxLayout* layout);
    void buildGeneralTab (QTabWidget* tabs);
    QLayout* sourceColumn ();
    QWidget* statisticsColumn ();
    void refreshStatistics ();
    void buildAnimationTab (QTabWidget* tabs);
    void buildAttachmentTab (QTabWidget* tabs);
    void buildEventTab (QTabWidget* tabs);
    void buildConstraintTab (QTabWidget* tabs);
    void buildLayerTab (QTabWidget* tabs);
    void buildTransitionTab (QTabWidget* tabs);
    void refreshLayers ();
    void showLayer ();
    void showLayerParameters (size_t index);
    [[nodiscard]] QString layerChoice (size_t index) const;
    [[nodiscard]] std::vector<MachinePreview::Clip> machineClips () const;
    [[nodiscard]] std::unique_ptr<MachinePreview> machinePreview () const;
    void showTransition ();
    [[nodiscard]] nlohmann::json layerValue (size_t layer, const char* key, const nlohmann::json& fallback) const;
    [[nodiscard]] double layerNumber (size_t layer, const char* key, double fallback) const;
    // the Blend Layers and Transitions lists always show the same row
    [[nodiscard]] int selectedLayer () const;
    [[nodiscard]] auto layerSetter (const char* key);
    void refreshClips ();
    void refreshFiles ();
    void reloadAnimations ();
    void keepAnimationIds (std::vector<Animation>& animations);
    void previewTarget (uint32_t id);
    void showPreview (const std::string& animation, int start, int end, uint32_t clip = 0);
    void showEventMarks ();
    void readEmbeddedEvents ();
    void showTipHandle ();
    void previewFrame (int frame);
    void previewBonePicked (int bone);
    void updateMarkers ();
    void solveIk ();
    void ikSolved (uint64_t serial, std::optional<WallpaperEngine::Editor::IkPoses> poses);
    void showClip ();
    void refreshAttachments ();
    void showAttachment ();
    void refreshEvents ();
    [[nodiscard]] EventRow* selectedEvent ();
    void showSelectedEvent ();
    void showConstraint ();
    void buildIkBox (QFormLayout* form);
    // a bone's part in the IK chains, ordered so the larger one wins
    enum ChainRole { NoChain = 0, ChainEnd, ChainJoint, ChainRoot };
    void showIk (const nlohmann::json& config, ChainRole role, bool advanced);
    [[nodiscard]] const nlohmann::json& storedConstraint (const std::string& bone) const;
    [[nodiscard]] ChainRole chainRole (const std::string& bone) const;
    nlohmann::json& settingsOf (const std::string& bone);
    nlohmann::json* selectedSettings ();
    void buildTipBox (QFormLayout* form);
    void showTip (const nlohmann::json& config, bool advanced);
    void showPhysics (const nlohmann::json& config, bool simulated, bool tipGiven);
    [[nodiscard]] std::array<double, 3> automaticTip (size_t bone) const;
    void applyPreset (const std::string& bone);
    void resetConstraint (const std::string& bone);
    [[nodiscard]] int lengthOf (const std::string& animation) const;
    [[nodiscard]] std::vector<std::pair<uint32_t, std::string>> targets () const;
    [[nodiscard]] uint32_t nextClipId () const;

    Input m_input;
    std::vector<Clip> m_clips;
    std::vector<std::string> m_files;
    std::vector<Attachment> m_attachments;
    std::vector<EventRow> m_events;
    std::map<std::string, nlohmann::json> m_constraints;
    nlohmann::json m_other = nlohmann::json::object ();
    bool m_filling = false;

    QTabWidget* m_tabs = nullptr;
    SkeletonView* m_view = nullptr;
    FrameSlider* m_frameSlider = nullptr;
    uint32_t m_shownClip = 0;
    QLabel* m_frameLabel = nullptr;
    QPushButton* m_play = nullptr;
    QTimer* m_timer = nullptr;
    QCheckBox* m_solveIk = nullptr;
    AnimationGraphPage* m_graph = nullptr;
    WallpaperEngine::Editor::IkPoses m_solved;
    std::optional<nlohmann::json> m_solvedFor;
    // the keys of the solve running on a worker, and its number (a later solve or clearing the box drops its result)
    std::optional<nlohmann::json> m_solving;
    uint64_t m_solveSerial = 0;
    const Animation* m_shown = nullptr;
    int m_shownStart = 0;
    int m_shownEnd = 0;
    QListWidget* m_animationList = nullptr;
    QListWidget* m_fileList = nullptr;
    QListWidget* m_clipList = nullptr;
    QLineEdit* m_clipName = nullptr;
    QSpinBox* m_clipStart = nullptr;
    QSpinBox* m_clipEnd = nullptr;
    QSpinBox* m_clipOffset = nullptr;
    QCheckBox* m_clipLoop = nullptr;
    QComboBox* m_clipRoot = nullptr;
    std::array<QCheckBox*, 6> m_clipAxes {};
    QListWidget* m_attachmentList = nullptr;
    QLineEdit* m_attachmentName = nullptr;
    QComboBox* m_attachmentBone = nullptr;
    std::array<QDoubleSpinBox*, 3> m_attachmentOrigin {};
    std::array<QDoubleSpinBox*, 3> m_attachmentAngles {};
    QListWidget* m_targetList = nullptr;
    QListWidget* m_eventList = nullptr;
    QLineEdit* m_eventName = nullptr;
    QComboBox* m_eventType = nullptr;
    QSpinBox* m_eventFrame = nullptr;
    QListWidget* m_boneList = nullptr;
    QComboBox* m_mode = nullptr;
    QComboBox* m_layout = nullptr;
    QComboBox* m_preset = nullptr;
    QLabel* m_lweOnly = nullptr;
    QSlider* m_responsiveness = nullptr;
    std::vector<QWidget*> m_simple;
    std::vector<QWidget*> m_advanced;
    std::set<std::string> m_touched;
    nlohmann::json m_copied;
    std::map<std::string, QWidget*> m_physics;
    std::map<std::string, std::array<QDoubleSpinBox*, 3>> m_vectors;
    std::array<QDoubleSpinBox*, 3> m_tip {};
    QWidget* m_tipBox = nullptr;
    QWidget* m_tipFields = nullptr;
    QPushButton* m_tipEdit = nullptr;
    QLabel* m_tipInvalid = nullptr;
    IkConstraintBox* m_ikBox = nullptr;
    QComboBox* m_ikTarget = nullptr;
    QFormLayout* m_constraintForm = nullptr;
    nlohmann::json m_layers = nlohmann::json::array ();
    int m_nextLayerId = 1;
    QListWidget* m_layerList = nullptr;
    QLineEdit* m_layerName = nullptr;
    QComboBox* m_layerAnimation = nullptr;
    QComboBox* m_layerTarget = nullptr;
    QWidget* m_layerParameters = nullptr;
    QDoubleSpinBox* m_layerRate = nullptr;
    QDoubleSpinBox* m_layerBlend = nullptr;
    QCheckBox* m_layerVisible = nullptr;
    QCheckBox* m_layerAdditive = nullptr;
    QListWidget* m_transitionList = nullptr;
    QCheckBox* m_blendIn = nullptr;
    QCheckBox* m_blendOut = nullptr;
    QDoubleSpinBox* m_blendTime = nullptr;
};
}
