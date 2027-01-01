#pragma once

#include <vector>

#include <nlohmann/json.hpp>

#include <QDialog>

#include "MeshCanvas.h"
#include "WallpaperEngine/Editor/PuppetMesh.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QButtonGroup;
class QLabel;
class QPushButton;

namespace Editor {
QString coverageWarning (
    const nlohmann::json& groups, const WallpaperEngine::Editor::PuppetMesh::Mesh& mesh,
    const WallpaperEngine::Editor::PuppetAppearances::Sheet& sheet
);

// Edit Topology (the original's panel of the same name): the points, edges and faces of a puppet whose geometry is
// locked
class TopologyDialog : public QDialog {
    Q_OBJECT

public:
    using Mesh = WallpaperEngine::Editor::PuppetMesh::Mesh;

    TopologyDialog (
	const WallpaperEngine::Editor::TextureImage& image, Mesh mesh, nlohmann::json appearances,
	QWidget* parent = nullptr
    );

    [[nodiscard]] const Mesh& mesh () const { return m_mesh; }
    MeshCanvas& canvas () { return *m_canvas; }
    void setMode (MeshCanvas::Mode mode);
    void removeSelected ();
    void reduce ();
    void removeInner ();
    void openMarked ();
    void drawFace (const std::vector<MeshCanvas::Corner>& corners);
    void undo ();
    void redo ();

private:
    void change (const std::function<void (Mesh&)>& edit);
    void refresh ();
    void dragPoints (QPointF pixels);

    Mesh m_mesh;
    Mesh m_dragged;
    std::vector<Mesh> m_past;
    std::vector<Mesh> m_future;
    int m_highestId = 0;
    nlohmann::json m_appearances;
    std::vector<uint8_t> m_alpha;
    WallpaperEngine::Editor::PuppetAppearances::Sheet m_sheet;
    int m_width = 0;
    int m_height = 0;
    MeshCanvas* m_canvas = nullptr;
    QButtonGroup* m_modes = nullptr;
    QLabel* m_hint = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_warning = nullptr;
    QPushButton* m_remove = nullptr;
    QPushButton* m_reduce = nullptr;
    QPushButton* m_inner = nullptr;
    QPushButton* m_open = nullptr;
    QPushButton* m_undo = nullptr;
    QPushButton* m_redo = nullptr;
};
}
