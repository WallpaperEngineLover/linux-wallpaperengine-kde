#pragma once

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <QPixmap>
#include <QPoint>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QToolButton>

#include <nlohmann/json.hpp>

class QMenu;
class QVBoxLayout;

namespace Editor {
// The Properties pane of the original editor: a title with its eye, lock and cog buttons, the asset's path in italics,
// then a labelled row for every property (the name as a text field, origin / angles / scale as three fields with red,
// green and blue axis letters, numbers, colours, checkboxes, a combo for the blend mode), a cog on every row to bind it
// to a user property, and the effects with their Add and Edit buttons. Anything the form has no row for stays in the
// plain key / value table underneath (`raw`).
class PropertyForm : public QScrollArea {
    Q_OBJECT

public:
    explicit PropertyForm (QWidget* parent = nullptr);

    void setObject (int id, const nlohmann::json* object, QWidget* raw);
    void setScene (const nlohmann::json& root, QWidget* raw);
    void refresh (const nlohmann::json& object);
    // several layers are selected: only the rows all of them have stay (of layers of different kinds the transform), a
    // dash stands where they differ, and nothing can be bound. `others` are the forms of the other layers
    void share (const std::vector<const PropertyForm*>& others, bool sameKind);
    // a change can build the rows anew, that waits until the mouse lets go of the slider
    [[nodiscard]] bool holdsSlider () const;
    void takeContext (const PropertyForm& form);
    void setCameraPathNames (const std::vector<QString>& names) { m_pathNames = names; }
    // what the particle system itself draws with, shown while the layer has no colour of its own
    void setInstanceColour (std::string colour) { m_instanceColour = std::move (colour); }
    static QString labelFor (const std::string& key, const nlohmann::json& object);
    void setEffectTitles (std::function<QString (const nlohmann::json& effect)> title) {
	m_effectTitle = std::move (title);
    }
    void setMaterialBlock (std::function<QWidget*(const QString& path)> make) { m_materialBlock = std::move (make); }
    void setPerspective (bool on) { m_perspective = on; }
    // rows the original leaves out where they do nothing
    void setLeftOut (std::set<std::string> keys) { m_leftOut = std::move (keys); }
    void setSceneFlags (bool hdr, bool transparentSorting) {
	m_hdr = hdr;
	m_transparentSorting = transparentSorting;
    }
    void setFontChoices (const QStringList& paths) { m_fontChoices = paths; }
    void setClips (std::vector<std::pair<int, std::string>> clips) { m_clips = std::move (clips); }
    void setConnectionContext (
	int imageEmitters, const std::vector<std::pair<int, QString>>& candidates,
	std::function<QPixmap (const QString&)> texturePicture = {}, int collisionModels = 0,
	const std::vector<std::pair<int, QString>>& puppets = {}
    );
    void setPaths (const std::vector<std::pair<int, QString>>& paths, bool particleReadsPath) {
	m_paths = paths;
	m_particleReadsPath = particleReadsPath;
    }
    // the point of the selected path that is being edited in the viewport, -1 without one
    void setPathEditing (bool on, int point) {
	m_pathEditing = on;
	m_pathPoint = point;
    }
    enum class ClipAction { Duplicate, Remove };
    enum class PathAction {
	Edit,
	Select,
	Add,
	Remove,
	CycleMode,
	ResetHandles,
	ToggleClosed,
	Reverse,
	Animate,
	RemoveAnimation
    };
    static void loadLabels (const QString& localeFile);
    void setPointOfView (int cameraId);
    [[nodiscard]] bool locked () const { return m_locked; }
    void setLocked (bool locked);

signals:
    void valueChanged (const QString& key, const nlohmann::json& value);
    void componentChanged (const QString& key, int component, double value);
    void sliderPressed ();
    void sliderReleased ();
    void bindingMenuRequested (const QString& key, QMenu* menu, const nlohmann::json& shown);
    void clipActionRequested (int clip, PropertyForm::ClipAction action);
    void clipAdded (int animation, const std::string& name);
    void effectShown (int id, bool shown);
    void addEffectRequested ();
    void editEffectsRequested ();
    void effectMenuRequested (int row, QPoint global);
    void bindScriptRequested (const QString& key);
    void copyPropertiesRequested ();
    void pastePropertiesRequested ();
    void addSoundRequested ();
    void removeSoundRequested (int index);
    void bindAnimationRequested (const QString& key);
    void pathAnimationRequested (const QString& key);
    void editParticleRequested (const QString& path);
    void editPuppetWarpRequested (int id);
    void configureModelRequested (int id);
    void layerTextureRequested ();
    void layerMaterialRequested ();
    void resetInstanceRequested ();
    void cameraPathsRequested (bool add);
    void emitterConnectionRequested (int index, int layerId);
    void collisionConnectionRequested (int index, int layerId);
    void emitterMaskRequested (int index);
    void importFontRequested ();
    void emitterMaskPaintRequested (int index);
    void cookieRequested ();
    void emitterMaskCleared (int index);
    void pointOfViewToggled (bool on);
    void visibleToggled (bool shown);
    void pathActionRequested (PropertyForm::PathAction action, int point);
    void pathVectorChanged (int point, int part, const QString& value);
    void pathConnectionRequested (int layerId);

private:
    struct Row;

    std::function<QWidget*(const QString& path)> m_materialBlock;
    std::string m_instanceColour = "1.0 1.0 1.0";
    std::set<std::string> m_leftOut;
    std::map<std::string, nlohmann::json> m_shown;
    std::vector<std::pair<int, std::string>> m_clips;

    void clear ();
    QWidget* boundRow (const QString& label, const std::string& key, const nlohmann::json& value);
    void build (const nlohmann::json& object);
    void buildTitleLine (const nlohmann::json& object);
    void buildSoundRows (const nlohmann::json& object);
    void buildTextRow (const nlohmann::json& object);
    void buildTransformRows (const nlohmann::json& object);
    void buildCameraButton (const nlohmann::json& object);
    void buildPropertyRows (const nlohmann::json& object);
    void addPropertyRow (const nlohmann::json& object, const std::string& key, const nlohmann::json& value);
    void addAnimationButton (const std::string& key);
    void addBoundRow (const nlohmann::json& object, const std::string& key, const nlohmann::json& value);
    void buildLightExtras (const nlohmann::json& object);
    void buildPanel (const nlohmann::json& object, const std::string& name, std::set<std::string>& handled);
    void buildPathPoints (const nlohmann::json& object);
    void buildPathUse (const nlohmann::json& object, std::set<std::string>& handled);
    [[nodiscard]] nlohmann::json panelValues (const nlohmann::json& object, const std::string& name) const;
    [[nodiscard]] std::string shownSignature (const nlohmann::json& object) const;
    void addHeading (const QString& text);
    void addPathAnimation (const std::string& key, const nlohmann::json& value);
    // the original shows the rows of a follower only once it has a path: its own or the one it hangs below
    [[nodiscard]] bool followable (const nlohmann::json& object) const;
    QWidget* pathSourceRow (const std::string& key, const nlohmann::json& object, bool parent);
    QWidget* selectRow (
	const QString& label, const std::string& key, const nlohmann::json& value,
	const std::vector<std::pair<nlohmann::json, std::string>>& options
    );
    void buildImageLayerTail (const nlohmann::json& object);
    void buildRawTable (const QString& title);
    void buildParticleSection (const nlohmann::json& object);
    void buildCameraPaths (const nlohmann::json& object);
    void buildCopyPasteButtons (const nlohmann::json& object);
    void buildScene (const nlohmann::json& root);
    QWidget* vectorRow (const QString& label, const std::string& key, const nlohmann::json& value, bool angles);
    QWidget* pivotRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* labelled (const QString& label, const std::string& key, QWidget* field, bool bindable = true);
    QWidget* fontRow (const nlohmann::json& value);
    QWidget* textRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* numberRow (
	const QString& label, const std::string& key, const nlohmann::json& value, bool slider, double low = 0.0,
	double high = 1.0, bool whole = false, double step = 0.0
    );
    QWidget* boolRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* colourRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* blendRow (const std::string& key, const nlohmann::json& value);
    QWidget* layerBlendRow (const nlohmann::json& value);
    QWidget* lightTypeRow (const nlohmann::json& value);
    QWidget* alignmentRow (const nlohmann::json& value);
    QWidget* effectsBox (const nlohmann::json& object);
    void buildClips (const nlohmann::json& object);
    QWidget* instanceBlock (const nlohmann::json& object);
    QWidget* connectionsBlock (const nlohmann::json& object);
    void addConnectionTile (
	QVBoxLayout* column, const QString& label, int connected,
	const std::vector<std::pair<int, QString>>& candidates, const QString& none,
	const std::function<void (int)>& request
    );
    void addEmitterMaskRow (QVBoxLayout* column, int index, const std::string& mask);

    QVBoxLayout* m_layout = nullptr;
    QWidget* m_content = nullptr;
    QWidget* m_raw = nullptr;
    int m_id = -1;
    bool m_locked = false;
    // the widgets are on their way out: a field that loses the focus with them stores nothing, the form may be another
    // layer's by now
    bool m_clearing = false;
    bool m_shared = false;
    QPointer<QToolButton> m_lockButton;
    std::string m_signature;
    int m_imageEmitters = 0;
    int m_collisionModels = 0;
    std::vector<std::pair<int, QString>> m_puppets;
    std::vector<std::pair<int, QString>> m_paths;
    bool m_particleReadsPath = false;
    bool m_pathEditing = false;
    int m_pathPoint = -1;
    QStringList m_fontChoices;
    int m_pointOfView = -1;
    QPointer<QPushButton> m_povButton;
    std::vector<QString> m_pathNames;
    bool m_perspective = false;
    bool m_hdr = false;
    bool m_transparentSorting = false;
    std::function<QPixmap (const QString&)> m_texturePicture;
    std::vector<std::pair<int, QString>> m_candidates;
    std::map<std::string, std::function<void (const nlohmann::json&)>> m_updaters;
    std::function<QString (const nlohmann::json& effect)> m_effectTitle;
};
}
