#pragma once

#include <array>

#include <nlohmann/json.hpp>

#include <QDialog>
#include <QStringList>

#include "MeshCanvas.h"
#include "WallpaperEngine/Editor/PuppetMotion.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;
class QSlider;
class QSpinBox;
class QTimer;
class QVBoxLayout;

namespace Editor {
class TimelineView;

// Clips (animations of the puppet's joints and expressions) and the poses that are saved to be used again. A change is
// a key at the frame that is shown
class ClipsDialog : public QDialog {
    Q_OBJECT

public:
    using Motion = WallpaperEngine::Editor::PuppetMotion::Motion;

    struct Puppet {
	WallpaperEngine::Editor::PuppetMesh::Mesh mesh;
	nlohmann::json samples;
	WallpaperEngine::Editor::PuppetMotion::Skeleton skeleton;
	QStringList names;
	std::vector<std::pair<int, int>> rules;
    };

    ClipsDialog (
	const WallpaperEngine::Editor::TextureImage& image, Puppet puppet, Motion motion, QWidget* parent = nullptr
    );

    [[nodiscard]] const Motion& motion () const { return m_motion; }
    MeshCanvas& canvas () { return *m_canvas; }
    TimelineView& timeline () { return *m_timeline; }
    void addClip ();
    void duplicateClip ();
    void removeClip ();
    void selectClip (int index);
    void selectJoint (int index);
    void setFrame (int frame);
    void setChannel (WallpaperEngine::Editor::PuppetMotion::Channel channel, double value);
    void setExpression (size_t expression, double value);
    void setRule (size_t rule, double value);
    void removeKeys (bool everyJoint);
    void savePose (const QString& name);
    void applyPose (int index);
    void removePose (int index);

private:
    void buildClipControls (QVBoxLayout* side);
    void buildFrameControls (QVBoxLayout* side);
    void buildJointControls (QVBoxLayout* side);
    void buildPoseControls (QVBoxLayout* side);
    WallpaperEngine::Editor::PuppetMotion::Clip* clip ();
    void fillClips ();
    void showClock ();
    void fillPoses ();
    void refresh (bool withTracks = true);
    void stepToKey (int direction);
    void fillTimeline ();
    void takeTimeline (const std::vector<int>& changed);
    void dragJoint (QPointF from, QPointF to);
    [[nodiscard]] std::vector<int> keyedFrames ();

    Puppet m_puppet;
    WallpaperEngine::Editor::PuppetMotion::Influences m_influences;
    Motion m_motion;
    int m_clip = -1;
    int m_frame = 0;
    bool m_filling = false;
    bool m_lengthTyped = false;
    WallpaperEngine::Editor::PuppetMotion::JointPose m_dragged {};
    QPointF m_dragCentre;
    MeshCanvas* m_canvas = nullptr;
    QListWidget* m_clips = nullptr;
    QWidget* m_clipBox = nullptr;
    QWidget* m_editBox = nullptr;
    QLineEdit* m_name = nullptr;
    QComboBox* m_mode = nullptr;
    QCheckBox* m_wrap = nullptr;
    QDoubleSpinBox* m_seconds = nullptr;
    QDoubleSpinBox* m_fps = nullptr;
    QSpinBox* m_length = nullptr;
    QDoubleSpinBox* m_smoothing = nullptr;
    QDoubleSpinBox* m_stiffness = nullptr;
    QSlider* m_slider = nullptr;
    QSpinBox* m_frameBox = nullptr;
    QLabel* m_keys = nullptr;
    QPushButton* m_play = nullptr;
    QTimer* m_timer = nullptr;
    QComboBox* m_joint = nullptr;
    QRadioButton* m_turns = nullptr;
    std::array<QDoubleSpinBox*, WallpaperEngine::Editor::PuppetMotion::CHANNELS> m_channels {};
    std::vector<QDoubleSpinBox*> m_expressions;
    QListWidget* m_poses = nullptr;

    struct Line {
	enum class Kind { Joint, Expression, Rule } kind = Kind::Joint;
	int id = 0;
	size_t channel = 0;
    };

    TimelineView* m_timeline = nullptr;
    std::vector<Line> m_lines;
    std::vector<QDoubleSpinBox*> m_rules;
};
}
