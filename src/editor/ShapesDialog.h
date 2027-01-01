#pragma once

#include <QDialog>
#include <QStringList>

#include "MeshCanvas.h"
#include "WallpaperEngine/Editor/PuppetMotion.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QSlider;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

namespace Editor {
// Blend shapes of a locked mesh (its points dragged to another place) and the expressions that mix them
class ShapesDialog : public QDialog {
    Q_OBJECT

public:
    using Motion = WallpaperEngine::Editor::PuppetMotion::Motion;

    ShapesDialog (
	const WallpaperEngine::Editor::TextureImage& image, WallpaperEngine::Editor::PuppetMesh::Mesh mesh,
	Motion motion, const QStringList& joints, QWidget* parent = nullptr
    );

    [[nodiscard]] const Motion& motion () const { return m_motion; }
    MeshCanvas& canvas () { return *m_canvas; }
    void addShape ();
    void duplicateShape ();
    void removeShape ();
    void selectShape (int index);
    // the selected points, in pixels to the right and down
    void movePoints (QPointF pixels);
    void setPointOpacity (double opacity);
    void addExpression ();
    void removeExpression ();
    void selectExpression (int index);
    void setWeight (int value, size_t index, double weight);
    void preview (double value);

private:
    void buildShapeControls (QVBoxLayout* side, const QStringList& joints);
    void buildExpressionControls (QVBoxLayout* side);
    WallpaperEngine::Editor::PuppetMotion::Shape* shape ();
    WallpaperEngine::Editor::PuppetMotion::Expression* expression ();
    void fillShapes ();
    void fillExpressions ();
    void fillWeights ();
    void showPoints ();
    void resetPoints ();

    WallpaperEngine::Editor::PuppetMesh::Mesh m_mesh;
    Motion m_motion;
    WallpaperEngine::Editor::PuppetMotion::Shape m_dragged;
    int m_shape = -1;
    int m_expression = -1;
    bool m_mixing = false;
    bool m_filling = false;
    MeshCanvas* m_canvas = nullptr;
    QListWidget* m_shapes = nullptr;
    QWidget* m_shapeBox = nullptr;
    QLineEdit* m_shapeName = nullptr;
    QCheckBox* m_script = nullptr;
    QDoubleSpinBox* m_opacity = nullptr;
    QComboBox* m_joint = nullptr;
    QComboBox* m_fade = nullptr;
    QDoubleSpinBox* m_fadeStart = nullptr;
    QDoubleSpinBox* m_fadeEnd = nullptr;
    QListWidget* m_expressions = nullptr;
    QWidget* m_expressionBox = nullptr;
    QLineEdit* m_expressionName = nullptr;
    QSpinBox* m_low = nullptr;
    QSpinBox* m_high = nullptr;
    QComboBox* m_value = nullptr;
    QTableWidget* m_weights = nullptr;
    QSlider* m_preview = nullptr;
};
}
