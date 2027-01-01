#pragma once

#include <vector>

#include <nlohmann/json.hpp>

#include <QDialog>
#include <QImage>

#include "WallpaperEngine/Editor/AppearanceEdit.h"
#include "WallpaperEngine/Editor/PuppetMesh.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

namespace Editor {
class SheetCanvas;
class AlignmentCanvas;

// Appearances (the original's window of the same name): a click on the picture selects a shape, the selected ones
// become a group of drawings or another drawing of one. A group shows one of its drawings at a time, the keys of the
// puppet's clip say which
class AppearancesDialog : public QDialog {
    Q_OBJECT

public:
    struct Setup {
	nlohmann::json groups = nlohmann::json::array ();
	nlohmann::json selections = nlohmann::json::array ();
	int frames = 60;
	WallpaperEngine::Editor::PuppetMesh::Mesh mesh;

	bool operator== (const Setup&) const = default;
    };

    // `clipFrames` is the length of a clip that is there anyway, 0 without one
    AppearancesDialog (
	const WallpaperEngine::Editor::TextureImage& image, const Setup& start, int clipFrames,
	QWidget* parent = nullptr
    );

    [[nodiscard]] Setup setup () const;

    void selectShapes (const std::vector<uint32_t>& shapes);
    bool createGroup ();
    bool addAppearance ();
    void selectGroup (int index);
    void selectAppearance (int index);
    void removeAppearance ();
    void alignAppearance (double x, double y);
    void setKey (int frame, int index);
    void pickIsland (int island, bool source, bool on);
    [[nodiscard]] QString problem () const;

private:
    void buildGroupControls (QVBoxLayout* side);
    void buildIslandControls (QVBoxLayout* box);
    void showIslands ();
    void buildAppearanceControls (QVBoxLayout* side);
    void buildKeyControls (QVBoxLayout* side, int clipFrames);
    void fillGroups ();
    void fillAppearances ();
    void fillKeys ();
    void refresh ();
    void removeGroup ();
    void save ();
    nlohmann::json* group ();
    nlohmann::json* appearance ();
    [[nodiscard]] bool onReference ();
    nlohmann::json& track ();

    WallpaperEngine::Editor::PuppetAppearances::Sheet m_sheet;
    QImage m_picture;
    WallpaperEngine::Editor::PuppetMesh::Mesh m_mesh;
    nlohmann::json m_groups;
    nlohmann::json m_selections;
    uint64_t m_usedId = 0;
    int m_group = -1;
    int m_appearance = -1;
    bool m_filling = false;
    SheetCanvas* m_canvas = nullptr;
    AlignmentCanvas* m_alignment = nullptr;
    QLabel* m_count = nullptr;
    QLabel* m_modeHelp = nullptr;
    QLabel* m_warning = nullptr;
    QWidget* m_groupBox = nullptr;
    QWidget* m_islandBox = nullptr;
    QListWidget* m_shared = nullptr;
    QListWidget* m_source = nullptr;
    QLabel* m_sourceHelp = nullptr;
    QPushButton* m_automatic = nullptr;
    QWidget* m_appearanceBox = nullptr;
    QWidget* m_keyBox = nullptr;
    QListWidget* m_groupList = nullptr;
    QListWidget* m_appearanceList = nullptr;
    QPushButton* m_create = nullptr;
    QPushButton* m_add = nullptr;
    QPushButton* m_replace = nullptr;
    QPushButton* m_remove = nullptr;
    QPushButton* m_resetAlignment = nullptr;
    QLineEdit* m_groupName = nullptr;
    QLineEdit* m_appearanceName = nullptr;
    QComboBox* m_mode = nullptr;
    QDoubleSpinBox* m_alignX = nullptr;
    QDoubleSpinBox* m_alignY = nullptr;
    QTableWidget* m_keys = nullptr;
    QSpinBox* m_frames = nullptr;
};
}
