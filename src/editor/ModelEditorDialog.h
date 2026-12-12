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
#include <QString>
#include <QStringList>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/SkeletalIkPreview.h"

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

namespace WallpaperEngine::Editor {
struct SkeletalModel;
}

namespace Editor {
class IkConstraintBox;
class SkeletonView;

// The original's Model Editor of a 3D model (2.8.42, editormodeleditormodal.html): four tabs that edit what the model's
// json keeps under "editor": clips cut from the animations (start and end frame, frame offset, Match loop, a Motion
// root bone with the position and rotation axes it carries), further FBX files whose animations join the model's,
// attachments (a bone, an origin and angles), events on an animation or clip (a name and a frame) and the physics
// settings of every bone. Without the original's 3D preview: the values are typed.
class ModelEditorDialog : public QDialog {
    Q_OBJECT

public:
    enum Tab { AnimationTab = 0, AttachmentsTab, EventsTab, ConstraintsTab, BlendLayersTab, TransitionsTab };

    struct Animation {
	std::string name;
	uint32_t id = 0;
	int length = 0;
	float fps = 30.0f;
	std::vector<std::vector<std::array<float, 16>>> poses;
    };

    struct Input {
	std::vector<Animation> animations;
	std::vector<std::string> bones;
	std::vector<int> parents;
	std::vector<std::array<float, 16>> bindPose;
	struct Mesh {
	    std::string label;
	    std::vector<float> uv;
	    std::vector<float> positions;
	    std::vector<uint32_t> indices;
	    std::vector<uint32_t> boneIndices;
	    std::vector<float> boneWeights;
	};
	std::vector<Mesh> meshes;
	std::function<QImage (const std::string& label)> texture;
	nlohmann::json editor = nlohmann::json::object ();
	std::function<std::string ()> addFbx;
	std::function<std::vector<Animation> (const std::vector<std::string>& files)> animationsWith;
	std::function<bool (const std::string& file)> inProject;
	nlohmann::json layers = nlohmann::json::array ();
	int firstLayerId = 1;
	std::function<WallpaperEngine::Editor::IkPoses (const nlohmann::json& editor)> ikPoses;
    };

    static Input inputFrom (const WallpaperEngine::Editor::SkeletalModel& compiled);

    explicit ModelEditorDialog (Input input, QWidget* parent = nullptr);

    [[nodiscard]] nlohmann::json editor () const;
    [[nodiscard]] nlohmann::json animationLayers () const { return m_layers; }
    void addLayer (uint32_t animation);
    void addFbxFile (const std::string& file);
    [[nodiscard]] size_t animationCount () const { return m_input.animations.size (); }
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

private:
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
	nlohmann::json extra = nlohmann::json::object ();
    };

    struct EventRow {
	std::string name;
	int frame = 0;
	uint32_t clip = 0;
	nlohmann::json extra = nlohmann::json::object ();
    };

    void readOtherKeys (const nlohmann::json& editor);
    void readClips (const nlohmann::json& editor);
    void readFiles (const nlohmann::json& editor);
    void readAttachments (const nlohmann::json& editor);
    void readEvents (const nlohmann::json& editor);
    void readConstraints (const nlohmann::json& editor);
    void buildLayout (QVBoxLayout* layout);
    void connectSignals ();
    void buildFooter (QVBoxLayout* layout, const nlohmann::json& editor);
    void buildAnimationTab (QTabWidget* tabs);
    void buildAttachmentTab (QTabWidget* tabs);
    void buildEventTab (QTabWidget* tabs);
    void buildConstraintTab (QTabWidget* tabs);
    void buildLayerTab (QTabWidget* tabs);
    void buildTransitionTab (QTabWidget* tabs);
    void refreshLayers ();
    void showLayer ();
    void showTransition ();
    [[nodiscard]] nlohmann::json layerValue (size_t layer, const char* key, const nlohmann::json& fallback) const;
    [[nodiscard]] double layerNumber (size_t layer, const char* key, double fallback) const;
    // the Blend Layers and Transitions lists always show the same row
    [[nodiscard]] int selectedLayer () const;
    // a slot that stores what a field gives under `key` of the selected layer
    [[nodiscard]] auto layerSetter (const char* key);
    void refreshClips ();
    void refreshFiles ();
    void reloadAnimations ();
    void showPreview (const std::string& animation, int start, int end);
    void previewFrame (int frame);
    void previewBonePicked (int bone);
    void updateMarkers ();
    void solveIk ();
    void showClip ();
    void refreshAttachments ();
    void showAttachment ();
    void refreshEvents ();
    void showSelectedEvent ();
    void showConstraint ();
    void buildIkBox (QFormLayout* form);
    // a bone's part in the IK chains, ordered so the larger one wins
    enum ChainRole { NoChain = 0, ChainEnd, ChainJoint, ChainRoot };
    void showIk (const nlohmann::json& config, ChainRole role, bool advanced);
    [[nodiscard]] const nlohmann::json& storedConstraint (const std::string& bone) const;
    [[nodiscard]] ChainRole chainRole (const std::string& bone) const;
    nlohmann::json& settingsOf (const std::string& bone);
    // the settings of the bone picked in the list, none while the form is being filled
    nlohmann::json* selectedSettings ();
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
    QCheckBox* m_original = nullptr;
    SkeletonView* m_view = nullptr;
    QSlider* m_frameSlider = nullptr;
    QLabel* m_frameLabel = nullptr;
    QPushButton* m_play = nullptr;
    QTimer* m_timer = nullptr;
    QCheckBox* m_solveIk = nullptr;
    WallpaperEngine::Editor::IkPoses m_solved;
    std::optional<nlohmann::json> m_solvedFor;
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
    IkConstraintBox* m_ikBox = nullptr;
    QComboBox* m_ikTarget = nullptr;
    QFormLayout* m_constraintForm = nullptr;
    nlohmann::json m_layers = nlohmann::json::array ();
    int m_nextLayerId = 1;
    QListWidget* m_layerList = nullptr;
    QLineEdit* m_layerName = nullptr;
    QComboBox* m_layerAnimation = nullptr;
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
