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
    void setCameraPathNames (const std::vector<QString>& names) { m_pathNames = names; }
    void setPerspective (bool on) { m_perspective = on; }
    void setFontChoices (const QStringList& paths) { m_fontChoices = paths; }
    void setConnectionContext (
	int imageEmitters, const std::vector<std::pair<int, QString>>& candidates,
	std::function<QPixmap (const QString&)> texturePicture = {}, int collisionModels = 0,
	const std::vector<std::pair<int, QString>>& puppets = {}
    );
    static void loadLabels (const QString& localeFile);
    void setPointOfView (int cameraId);
    [[nodiscard]] bool locked () const { return m_locked; }
    void setLocked (bool locked);

signals:
    void valueChanged (const QString& key, const nlohmann::json& value);
    void bindUserPropertyRequested (const QString& key);
    void addEffectRequested ();
    void editEffectsRequested ();
    void effectMenuRequested (int row, QPoint global);
    void bindScriptRequested (const QString& key);
    void copyPropertiesRequested ();
    void pastePropertiesRequested ();
    void addSoundRequested ();
    void removeSoundRequested (int index);
    void bindAnimationRequested (const QString& key);
    void editParticleRequested (const QString& path);
    void editPuppetWarpRequested (int id);
    void configureModelRequested (int id);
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

private:
    struct Row;

    void clear ();
    void build (const nlohmann::json& object);
    void buildTitleLine (const nlohmann::json& object);
    void buildSoundRows (const nlohmann::json& object);
    void buildTextRow (const nlohmann::json& object);
    void buildTransformRows (const nlohmann::json& object);
    void buildCameraButton (const nlohmann::json& object);
    void buildPropertyRows (const nlohmann::json& object);
    void addPropertyRow (const nlohmann::json& object, const std::string& key, const nlohmann::json& value);
    void addBoundRow (const nlohmann::json& object, const std::string& key, const nlohmann::json& value);
    void buildLightExtras (const nlohmann::json& object);
    void buildImageLayerTail (const nlohmann::json& object);
    void buildRawTable ();
    void buildParticleSection (const nlohmann::json& object);
    void buildCameraPaths (const nlohmann::json& object);
    void buildCopyPasteButtons (const nlohmann::json& object);
    void buildScene (const nlohmann::json& root);
    QWidget* vectorRow (const QString& label, const std::string& key, const nlohmann::json& value, bool angles);
    QWidget* labelled (const QString& label, const std::string& key, QWidget* field, bool bindable = true);
    QWidget* fontRow (const nlohmann::json& value);
    QWidget* textRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* numberRow (
	const QString& label, const std::string& key, const nlohmann::json& value, bool slider, double low = 0.0,
	double high = 1.0
    );
    QWidget* boolRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* colourRow (const QString& label, const std::string& key, const nlohmann::json& value);
    QWidget* blendRow (const std::string& key, const nlohmann::json& value);
    QWidget* lightTypeRow (const nlohmann::json& value);
    QWidget* alignmentRow (const nlohmann::json& value);
    QWidget* effectsBox (const nlohmann::json& object);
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
    QPointer<QToolButton> m_lockButton;
    std::string m_signature;
    int m_imageEmitters = 0;
    int m_collisionModels = 0;
    std::vector<std::pair<int, QString>> m_puppets;
    QStringList m_fontChoices;
    int m_pointOfView = -1;
    QPointer<QPushButton> m_povButton;
    std::vector<QString> m_pathNames;
    bool m_perspective = false;
    std::function<QPixmap (const QString&)> m_texturePicture;
    std::vector<std::pair<int, QString>> m_candidates;
    std::map<std::string, std::function<void (const nlohmann::json&)>> m_updaters;
};
}
