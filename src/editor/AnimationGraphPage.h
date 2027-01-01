#pragma once

#include <QElapsedTimer>
#include <QWidget>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/AnimationGraphWriter.h"
#include "WallpaperEngine/Editor/GraphRoute.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QPushButton;
class QTimer;

class QHBoxLayout;

namespace Editor {
class BlendPlaneCanvas;
class MachinePreview;
class StateMachineCanvas;

/**
 * The Model Editor's State Machines tab (WE 2.9): blend parameters, blend animations and state machines of a model,
 * kept as the `editor` json's `blendanimationparameters`, `blendanimations` and `animationstatemachines` that the
 * compiler reads (Editor/AnimationGraphWriter), the places on the graph as its `animationstatemachinelayouts`.
 */
class AnimationGraphPage : public QWidget {
    Q_OBJECT

public:
    using Sources = std::function<std::vector<std::pair<uint32_t, std::string>> ()>;

    AnimationGraphPage (const nlohmann::json& editor, Sources sources, QWidget* parent = nullptr);

    ~AnimationGraphPage () override;

    std::function<std::unique_ptr<MachinePreview> ()> previewSource;
    std::function<void (const std::vector<std::array<float, 16>>&)> posed;
    std::function<std::vector<WallpaperEngine::Editor::GraphClip> ()> clips;

    void store (nlohmann::json& editor) const;
    /** the layers name entries as well: what is added does not get the id of one that is gone */
    void keepIdsOf (const nlohmann::json& layers);
    [[nodiscard]] std::vector<std::string> issues () const;

    // for the smoke check and the tests
    void addParameter ();
    void addSample ();
    void promoteSample ();
    void chooseBlendType (int type);
    void addBlend ();
    void addMachine ();
    void addState ();
    void addTransition ();
    void addTarget ();
    [[nodiscard]] nlohmann::json& parameterAt (size_t index) { return m_parameters[index]; }
    [[nodiscard]] nlohmann::json& blendAt (size_t index) { return m_blends[index]; }
    [[nodiscard]] nlohmann::json& machineAt (size_t index) { return m_machines[index]; }
    [[nodiscard]] const nlohmann::json& blends () const { return m_blends; }
    [[nodiscard]] const nlohmann::json& machines () const { return m_machines; }
    void connectStates (int from, int to, bool completion);
    bool startPreview ();
    void stopPreview ();
    void stepPreview (float seconds);
    bool requestTarget (bool force);
    void choosePreviewTarget (int index);
    void forceState (int index);
    bool requestState (int index);
    void inspectRoute ();
    void clearRoute ();
    [[nodiscard]] QString previewText () const;
    bool startBlendPreview ();
    void setRootMotion (bool on);
    void setPaused (bool on);
    [[nodiscard]] MachinePreview* preview () const { return m_preview.get (); }
    [[nodiscard]] const nlohmann::json& parameters () const { return m_parameters; }
    /** fills the forms again from the lists after a change made through the accessors */
    void refresh ();

protected:
    void hideEvent (QHideEvent* event) override;

private:
    nlohmann::json m_parameters = nlohmann::json::array ();
    nlohmann::json m_blends = nlohmann::json::array ();
    nlohmann::json m_machines = nlohmann::json::array ();
    Sources m_sources;
    bool m_filling = false;
    uint64_t m_highestId = 999;

    QListWidget* m_parameterList = nullptr;
    QLineEdit* m_parameterName = nullptr;
    QDoubleSpinBox* m_parameterDefault = nullptr;
    QDoubleSpinBox* m_parameterMinimum = nullptr;
    QDoubleSpinBox* m_parameterMaximum = nullptr;

    QListWidget* m_blendList = nullptr;
    QLineEdit* m_blendName = nullptr;
    QComboBox* m_blendType = nullptr;
    QComboBox* m_blendX = nullptr;
    QComboBox* m_blendY = nullptr;
    QTableWidget* m_samples = nullptr;
    BlendPlaneCanvas* m_plane = nullptr;
    // a dragged sample reaches the preview when the pointer rests this long
    QTimer* m_planeTimer = nullptr;

    QListWidget* m_machineList = nullptr;
    QLineEdit* m_machineName = nullptr;
    QComboBox* m_defaultTarget = nullptr;

    QListWidget* m_stateList = nullptr;
    QLineEdit* m_stateName = nullptr;
    QComboBox* m_stateKind = nullptr;
    QComboBox* m_stateSource = nullptr;
    QDoubleSpinBox* m_stateRate = nullptr;
    QSpinBox* m_stateMinimum = nullptr;
    QSpinBox* m_stateMaximum = nullptr;
    QCheckBox* m_stateResume = nullptr;
    QLineEdit* m_stateEntry = nullptr;
    QLineEdit* m_stateExit = nullptr;

    QListWidget* m_transitionList = nullptr;
    QListWidget* m_transitionSources = nullptr;
    QComboBox* m_transitionTarget = nullptr;
    QComboBox* m_transitionDestination = nullptr;
    QDoubleSpinBox* m_transitionBlend = nullptr;
    QDoubleSpinBox* m_transitionWeight = nullptr;
    QComboBox* m_transitionExit = nullptr;
    QLineEdit* m_transitionMarker = nullptr;
    QDoubleSpinBox* m_transitionExitOffset = nullptr;
    QComboBox* m_transitionEasing = nullptr;
    QComboBox* m_transitionStart = nullptr;
    QDoubleSpinBox* m_transitionStartOffset = nullptr;
    QCheckBox* m_transitionConsume = nullptr;

    QListWidget* m_targetList = nullptr;
    QLineEdit* m_targetName = nullptr;
    QComboBox* m_targetEntry = nullptr;

    QLabel* m_issues = nullptr;

    std::map<std::string, nlohmann::json> m_layouts;
    StateMachineCanvas* m_canvas = nullptr;
    std::unique_ptr<MachinePreview> m_preview;
    QElapsedTimer m_previewClock;
    QTimer* m_previewTimer = nullptr;
    QPushButton* m_previewButton = nullptr;
    QPushButton* m_requestButton = nullptr;
    QPushButton* m_forceButton = nullptr;
    QComboBox* m_previewTarget = nullptr;
    QLabel* m_previewState = nullptr;
    QLabel* m_previewQueue = nullptr;
    QPushButton* m_pauseButton = nullptr;
    QPushButton* m_restartButton = nullptr;
    QPushButton* m_routeButton = nullptr;
    QPushButton* m_clearRouteButton = nullptr;
    QComboBox* m_initialTarget = nullptr;
    QWidget* m_previewParameters = nullptr;
    std::vector<QPushButton*> m_rootMotionButtons;
    QPushButton* m_blendPreviewButton = nullptr;
    QLabel* m_blendPreviewState = nullptr;
    QWidget* m_blendPreviewParameters = nullptr;
    bool m_blendPreview = false;
    bool m_rootMotion = true;
    // what a preview starts its parameters with again after a change
    std::map<std::string, double> m_previewValues;
    std::map<std::string, QDoubleSpinBox*> m_previewBoxes;
    WallpaperEngine::Editor::GraphTrace m_trace;
    WallpaperEngine::Editor::GraphScope m_walked;
    std::string m_lastState;

    QListWidget* listColumn (
	QWidget* page, QHBoxLayout* row, const char* title, const char* addText, const std::function<void ()>& add,
	nlohmann::json& entries
    );
    QWidget* buildParameters ();
    QWidget* buildBlends ();
    QWidget* buildMachines ();
    QWidget* buildGraph (QTabWidget* parts);
    QWidget* buildPreview ();
    void fillPreviewTargets ();
    void showPreviewParameters (QWidget* owner);
    void showPreviewStatus ();
    void beginTrace (const std::string& state);
    [[nodiscard]] QString stateName (const std::string& id) const;
    QWidget* buildStates ();
    QWidget* buildTransitions ();
    QWidget* buildTargets ();

    [[nodiscard]] std::string nextId () const;
    void holdIds ();
    nlohmann::json* currentParameter ();
    nlohmann::json* currentBlend ();
    nlohmann::json* currentMachine ();
    [[nodiscard]] auto sourceList () const { return m_sources ? m_sources () : decltype (m_sources ()) {}; }
    void removeEntry (const QListWidget* list, const char* key);
    void dropState (nlohmann::json& machine, const std::string& id);
    void dropTarget (nlohmann::json& machine, const std::string& id);
    nlohmann::json* currentEntry (QListWidget* list, const char* key);

    void showParameter ();
    void showBlend ();
    void showSamples ();
    void showPlane ();
    void moveSample (int sample, double x, double y);
    void showMixed ();
    [[nodiscard]] const nlohmann::json* blendParameter (size_t axis) const;
    void showMachine ();
    void showGraph ();
    void showState ();
    void showTransition ();
    void showTarget ();
    void fillChoices ();
    void relabel ();
    void changed ();
};
}
