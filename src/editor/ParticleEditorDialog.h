#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QStringList>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/PanelSchema.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QVBoxLayout;
class QPushButton;
class QScrollArea;
class QTimer;
class QTableWidget;
class QTableWidgetItem;
class QTreeWidget;
class QTreeWidgetItem;

namespace Editor {
class PreviewRenderer;
// A form for a particle file (particles/<name>.json): its settings (material, maxcount, starttime, flags ...), and the
// lists of emitters, initializers, operators, renderers and control points. Each element shows the original's labelled
// rows (`PanelSchema`: what the file leaves out is shown with its default, dimmed, and only written when it is
// changed; rows of other modes are hidden) and every other key of the file as key and value. A value is JSON when it
// parses as JSON (numbers, true, "text", {...}) and plain text otherwise (`1 1 0` is the string "1 1 0"). Elements are
// added from the engine's known names with the keys that kind starts with, removed and moved in their list (the order
// of operators matters).
class ParticleEditorDialog : public QDialog {
    Q_OBJECT

public:
    ParticleEditorDialog (const nlohmann::json& particle, const QString& title, QWidget* parent = nullptr);
    ~ParticleEditorDialog () override;

    [[nodiscard]] nlohmann::json particle () const;
    [[nodiscard]] bool edited () const;
    void reject () override;

    void setLocale (const QString& file);
    // the project's particle files and what the header's buttons do with them (the original's droplist, New, Duplicate
    // and Delete): switching to another file saves this one first, so every callback gets the file's path
    // (`particles/x.json`)
    struct Host {
	QStringList files;
	QString current;
	bool flatScene = false;
	std::function<nlohmann::json (const QString&)> load;
	std::function<void (const QString&, const nlohmann::json&)> save;
	std::function<QString (const QString& name, const QString& source)> create;
	std::function<bool (const QString&)> remove;
	std::function<QWidget*(const QString&)> material;
	std::function<std::vector<uint8_t> (const QString&)> file;
    };
    void setHost (const Host& host);
    // the live picture of the particle (the original's third column): the engine draws it on a black scene while it is
    // edited; without an engine and assets the window has no picture
    void setPreview (const QString& engine, const QString& assets);
    [[nodiscard]] bool hasPicture () const;
    struct Viewport {
	bool stats = true;
	bool axis = true;
	QColor colour = QColor::fromRgbF (0.5f, 0.5f, 0.5f);
    };
    void setViewport (const Viewport& viewport);
    [[nodiscard]] QImage shownPicture () const;
    void showMaterial ();
    void schedulePreview ();
    void switchTo (const QString& file);
    [[nodiscard]] QString currentFile () const { return m_host.current; }

    struct Entry {
	std::string name;
	QString title;
	QString description;
    };
    static std::vector<Entry> catalogue (const std::string& section, const QString& locale);

    static nlohmann::json templateOf (const std::string& section, const std::string& name);
    static std::vector<std::string> namesOf (const std::string& section);
    // the three rows of the original's stats overlay on the particle picture (Particle count "n / max", Particle memory
    // (MB) with two decimals, Particle simulation time (ms) with three); the numbers are the engine's, see
    // `DrawStats::particleSystem`
    [[nodiscard]] QString statsText () const;
    static QStringList statsRows (quint64 alive, quint64 capacity, quint64 bytes, double milliseconds);

    void undo ();
    void redo ();
    [[nodiscard]] bool canUndo () const { return m_historyAt > 0; }
    [[nodiscard]] bool canRedo () const { return m_historyAt + 1 < m_history.size (); }

    // adds a template element to a section; it gets the next free id of the file like the library's files have
    void addElement (const std::string& section, const std::string& name);
    void duplicateElement ();

    static nlohmann::json valueOf (const QString& text);
    static QString textOf (const nlohmann::json& value);
    static std::string documentationUrl (const std::string& section);

private:
    void buildHeader (QVBoxLayout* layout);
    void buildPanes (QVBoxLayout* layout);
    void buildFooter (QVBoxLayout* layout);
    void rebuildTree (QString keepSection = {}, int keepIndex = -1);
    void showItem (QTreeWidgetItem* item);
    void commit ();
    void saveCurrent ();
    void fillRows (const std::string& section, const std::string& name, const nlohmann::json& values);
    void markEdited (QTableWidgetItem* item);
    void updateShownRows ();
    void resetKey (const std::string& key);
    [[nodiscard]] nlohmann::json tableValues (bool withDefaults) const;
    [[nodiscard]] const WallpaperEngine::Editor::PanelSchema::Row* schemaRow (int row) const;
    void remember ();
    void restoreHistory ();
    void updateHistoryButtons ();
    [[nodiscard]] int nextElementId () const;
    bool giveId (const std::string& section, nlohmann::json& element);
    void removeElement ();
    void moveElement (int delta);
    void dragElement (const QString& section, int from, int to);

    // the Add window of a section; `given` lists the choices instead of the catalogue (the children: the project's
    // other particle files)
    std::string chooseElement (const std::string& section, std::optional<std::vector<Entry>> given = std::nullopt);

    [[nodiscard]] QString titleOf (const std::string& section, const nlohmann::json& element, size_t index) const;

    void renderPreview ();
    void drawPicture ();
    void buildViewportRow (QVBoxLayout* layout);
    void showTable (bool on);

    std::unique_ptr<PreviewRenderer> m_renderer;
    QLabel* m_picture = nullptr;
    QLabel* m_stats = nullptr;
    QWidget* m_pictureColumn = nullptr;
    QCheckBox* m_statsBox = nullptr;
    QCheckBox* m_axisBox = nullptr;
    QPushButton* m_colourButton = nullptr;
    QImage m_image;
    Viewport m_viewport;
    QScrollArea* m_materialArea = nullptr;
    QWidget* m_keyButtons = nullptr;
    QTimer* m_previewTimer = nullptr;
    Host m_host;
    QString m_opened;
    QComboBox* m_files = nullptr;
    QWidget* m_header = nullptr;
    QString m_locale;
    nlohmann::json m_strings = nlohmann::json::object ();
    nlohmann::json m_data;
    nlohmann::json m_saved;
    std::vector<nlohmann::json> m_history;
    size_t m_historyAt = 0;
    bool m_restoring = false;
    QPushButton* m_undoButton = nullptr;
    QPushButton* m_redoButton = nullptr;
    QTreeWidget* m_tree = nullptr;
    QTableWidget* m_table = nullptr;
    const std::vector<WallpaperEngine::Editor::PanelSchema::Row>* m_rows = nullptr;
    nlohmann::json m_defaults;
    QString m_shownSection;
    int m_shownIndex = -1;
    bool m_shownSettings = false;
    bool m_filling = false;
};
}
