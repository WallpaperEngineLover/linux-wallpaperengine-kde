#include "ShapesDialog.h"

#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTableWidget>
#include <QVBoxLayout>
#include <utility>

#include "EditorHelpers.h"
#include "EditorTheme.h"

namespace PuppetMotion = WallpaperEngine::Editor::PuppetMotion;

namespace Editor {
namespace {
    // the original's range of an expression
    constexpr int LOWEST = -2;
    constexpr int HIGHEST = 2;
    constexpr int STEPS = 100;
}

ShapesDialog::ShapesDialog (
    const WallpaperEngine::Editor::TextureImage& image, WallpaperEngine::Editor::PuppetMesh::Mesh mesh, Motion motion,
    const QStringList& joints, QWidget* parent
) : QDialog (parent), m_mesh (std::move (mesh)), m_motion (std::move (motion)) {
    PuppetMotion::keepPointsOf (m_motion, m_mesh);
    setWindowTitle ("Blend Shapes and Expressions");
    stayOnReturn (this);
    m_canvas = new MeshCanvas (imageFromTexture (image));
    m_canvas->setMesh (m_mesh);

    auto* side = new QVBoxLayout;

    buildShapeControls (side, joints);
    buildExpressionControls (side);
    side->addStretch (1);

    auto* scroll = sidePanel (side);
    auto* column = new QVBoxLayout;
    auto* layout = new QHBoxLayout (this);

    scroll->setFixedWidth (320);
    column->addWidget (scroll, 1);
    column->addWidget (okCancelBox (this));
    layout->addWidget (m_canvas, 1);
    layout->addLayout (column);

    m_canvas->dragStarted = [this] {
	if (shape () != nullptr) {
	    m_dragged = *shape ();
	}
    };
    m_canvas->dragged = [this] (QPointF pixels) {
	if (shape () != nullptr) {
	    *shape () = m_dragged;
	    movePoints (pixels);
	}
    };
    m_canvas->selectionChanged = [this] {
	const QSignalBlocker blocker (m_opacity);
	float alpha = 1.0f;

	if (shape () != nullptr && !m_canvas->points.empty ()) {
	    const auto found = shape ()->points.find (m_mesh.ids[*m_canvas->points.begin ()]);

	    alpha = found != shape ()->points.end () ? found->second.alpha : 1.0f;
	}

	m_opacity->setValue (alpha);
	m_opacity->setEnabled (shape () != nullptr && !m_canvas->points.empty ());
    };
    fillShapes ();
    fillExpressions ();
    selectExpression (m_motion.expressions.empty () ? -1 : 0);
    selectShape (m_motion.shapes.empty () ? -1 : 0);
    resize (1040, 740);
}

void ShapesDialog::buildShapeControls (QVBoxLayout* side, const QStringList& joints) {
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton ("Add");
    auto* duplicate = new QPushButton ("Duplicate");
    auto* remove = new QPushButton ("Remove");
    auto* reset = new QPushButton ("Reset Selected Vertices");
    auto* hint = new QLabel (
	"Select vertices (click, drag a box, Shift adds) and drag them to where the blend shape moves them."
    );

    hint->setWordWrap (true);
    hint->setStyleSheet ("color: #9aa0ab;");
    buttons->addWidget (add);
    buttons->addWidget (duplicate);
    buttons->addWidget (remove);
    m_shapes = new QListWidget;
    m_shapes->setMaximumHeight (110);
    m_shapeBox = new QWidget;
    m_shapeName = new QLineEdit;
    m_script = new QCheckBox ("Available to scripts");
    m_opacity = doubleSpin (0.0, 1.0, 2);
    m_opacity->setSingleStep (0.1);
    m_joint = new QComboBox;
    m_joint->addItem ("None");
    m_joint->addItems (joints);
    m_fade = new QComboBox;
    m_fade->addItems ({ "Point", "Axis" });
    m_fadeStart = doubleSpin (-100000.0, 100000.0, 1);
    m_fadeEnd = doubleSpin (-100000.0, 100000.0, 1);

    auto* form = new QFormLayout (m_shapeBox);

    form->setContentsMargins (0, 0, 0, 0);
    form->addRow ("Name", m_shapeName);
    form->addRow (m_script);
    form->addRow ("Vertex opacity", m_opacity);
    form->addRow (reset);
    form->addRow ("Modifier bone", m_joint);
    form->addRow ("Mode", m_fade);
    form->addRow ("Start distance", m_fadeStart);
    form->addRow ("End distance", m_fadeEnd);
    side->addWidget (formHeading ("Blend shapes"));
    side->addWidget (hint);
    side->addWidget (m_shapes);
    side->addLayout (buttons);
    side->addWidget (m_shapeBox);

    connect (add, &QPushButton::clicked, this, &ShapesDialog::addShape);
    connect (duplicate, &QPushButton::clicked, this, &ShapesDialog::duplicateShape);
    connect (remove, &QPushButton::clicked, this, &ShapesDialog::removeShape);
    connect (reset, &QPushButton::clicked, this, &ShapesDialog::resetPoints);
    connect (m_shapes, &QListWidget::currentRowChanged, this, [this] (int row) {
	if (!m_filling) {
	    selectShape (row);
	}
    });
    connect (m_shapeName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (shape () != nullptr) {
	    shape ()->name = text.toStdString ();
	    fillShapes ();
	    fillWeights ();
	}
    });
    connect (m_opacity, &QDoubleSpinBox::valueChanged, this, &ShapesDialog::setPointOpacity);

    const auto store = [this] {
	if (shape () != nullptr && !m_filling) {
	    shape ()->scriptAccess = m_script->isChecked ();
	    shape ()->joint = m_joint->currentIndex () - 1;
	    shape ()->alongAxis = m_fade->currentIndex () == 1;
	    shape ()->fadeStart = enteredNumber (m_fadeStart, shape ()->fadeStart);
	    shape ()->fadeEnd = enteredNumber (m_fadeEnd, shape ()->fadeEnd);
	}
    };

    connect (m_script, &QCheckBox::toggled, this, store);
    connect (m_joint, &QComboBox::activated, this, store);
    connect (m_fade, &QComboBox::activated, this, store);
    connect (m_fadeStart, &QDoubleSpinBox::valueChanged, this, store);
    connect (m_fadeEnd, &QDoubleSpinBox::valueChanged, this, store);
}

void ShapesDialog::buildExpressionControls (QVBoxLayout* side) {
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton ("Add");
    auto* remove = new QPushButton ("Remove");
    auto* range = new QHBoxLayout;
    auto* hint = new QLabel (
	"An expression shows blend shapes by its value, values in between mix them. Clips animate the value."
    );

    hint->setWordWrap (true);
    hint->setStyleSheet ("color: #9aa0ab;");
    buttons->addWidget (add);
    buttons->addWidget (remove);
    m_expressions = new QListWidget;
    m_expressions->setMaximumHeight (80);
    m_expressionBox = new QWidget;
    m_expressionName = new QLineEdit;
    m_low = intSpin (LOWEST, 0);
    m_high = intSpin (1, HIGHEST);
    // a 1 on the way to 12 would be a range of its own, which drops the weights at 0
    m_low->setKeyboardTracking (false);
    m_high->setKeyboardTracking (false);
    range->addWidget (m_low);
    range->addWidget (m_high);
    m_value = new QComboBox;
    m_weights = new QTableWidget (0, 2);
    m_weights->setHorizontalHeaderLabels ({ "Blend shape", "Weight" });
    m_weights->horizontalHeader ()->setSectionResizeMode (0, QHeaderView::Stretch);
    m_weights->verticalHeader ()->hide ();
    m_weights->setMaximumHeight (150);
    m_preview = new QSlider (Qt::Horizontal);

    auto* form = new QFormLayout (m_expressionBox);

    form->setContentsMargins (0, 0, 0, 0);
    form->addRow ("Name", m_expressionName);
    form->addRow ("Min / max value", range);
    form->addRow ("Value", m_value);
    form->addRow (m_weights);
    form->addRow ("Preview", m_preview);
    side->addWidget (formHeading ("Expressions"));
    side->addWidget (hint);
    side->addWidget (m_expressions);
    side->addLayout (buttons);
    side->addWidget (m_expressionBox);

    connect (add, &QPushButton::clicked, this, &ShapesDialog::addExpression);
    connect (remove, &QPushButton::clicked, this, &ShapesDialog::removeExpression);
    connect (m_expressions, &QListWidget::currentRowChanged, this, [this] (int row) {
	if (!m_filling) {
	    selectExpression (row);
	}
    });
    connect (m_expressionName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (expression () != nullptr) {
	    expression ()->name = text.toStdString ();
	    fillExpressions ();
	}
    });

    const auto setRange = [this] {
	if (expression () != nullptr && !m_filling) {
	    PuppetMotion::setRange (*expression (), m_low->value (), m_high->value ());
	    selectExpression (m_expression);
	}
    };

    connect (m_low, &QSpinBox::valueChanged, this, setRange);
    connect (m_high, &QSpinBox::valueChanged, this, setRange);
    connect (m_value, &QComboBox::activated, this, [this] {
	fillWeights ();
	preview (m_value->currentData ().toInt ());
    });
    connect (m_preview, &QSlider::valueChanged, this, [this] (int value) {
	if (!m_filling) {
	    preview (static_cast<double> (value) / STEPS);
	}
    });
}

PuppetMotion::Shape* ShapesDialog::shape () {
    return m_shape >= 0 && static_cast<size_t> (m_shape) < m_motion.shapes.size ()
	? &m_motion.shapes[static_cast<size_t> (m_shape)]
	: nullptr;
}

PuppetMotion::Expression* ShapesDialog::expression () {
    return m_expression >= 0 && static_cast<size_t> (m_expression) < m_motion.expressions.size ()
	? &m_motion.expressions[static_cast<size_t> (m_expression)]
	: nullptr;
}

void ShapesDialog::addShape () {
    const int id = PuppetMotion::freeId (m_motion.shapes);

    m_motion.shapes.push_back ({ .id = id, .name = "Shape " + std::to_string (id) });
    fillShapes ();
    selectShape (static_cast<int> (m_motion.shapes.size ()) - 1);
}

void ShapesDialog::duplicateShape () {
    if (shape () == nullptr) {
	return;
    }

    PuppetMotion::Shape copy = *shape ();

    copy.id = PuppetMotion::freeId (m_motion.shapes);
    copy.name += " copy";
    m_motion.shapes.push_back (std::move (copy));
    fillShapes ();
    selectShape (static_cast<int> (m_motion.shapes.size ()) - 1);
}

void ShapesDialog::removeShape () {
    if (shape () != nullptr) {
	PuppetMotion::removeShape (m_motion, static_cast<size_t> (m_shape));
	fillShapes ();
	selectShape (std::min (m_shape, static_cast<int> (m_motion.shapes.size ()) - 1));
    }
}

void ShapesDialog::selectShape (int index) {
    m_shape = index;
    m_mixing = false;
    m_filling = true;
    m_shapes->setCurrentRow (index);
    m_shapeBox->setEnabled (shape () != nullptr);

    if (shape () != nullptr) {
	m_shapeName->setText (QString::fromStdString (shape ()->name));
	m_script->setChecked (shape ()->scriptAccess);
	m_joint->setCurrentIndex (shape ()->joint + 1);
	m_fade->setCurrentIndex (shape ()->alongAxis ? 1 : 0);
	m_fadeStart->setValue (shape ()->fadeStart);
	m_fadeEnd->setValue (shape ()->fadeEnd);
    }

    m_filling = false;
    m_canvas->clearSelection ();
    fillWeights ();
    showPoints ();
}

void ShapesDialog::movePoints (QPointF pixels) {
    if (shape () == nullptr) {
	return;
    }

    for (const uint32_t point : m_canvas->points) {
	auto& moved = shape ()->points[m_mesh.ids[point]];

	moved.offset[0] += static_cast<float> (pixels.x ());
	moved.offset[1] -= static_cast<float> (pixels.y ());
    }

    m_mixing = false;
    showPoints ();
}

void ShapesDialog::setPointOpacity (double opacity) {
    if (shape () != nullptr) {
	for (const uint32_t point : m_canvas->points) {
	    shape ()->points[m_mesh.ids[point]].alpha = static_cast<float> (opacity);
	}
    }
}

void ShapesDialog::resetPoints () {
    if (shape () != nullptr) {
	for (const uint32_t point : m_canvas->points) {
	    shape ()->points.erase (m_mesh.ids[point]);
	}

	showPoints ();
    }
}

void ShapesDialog::addExpression () {
    const int id = PuppetMotion::freeId (m_motion.expressions);

    m_motion.expressions.push_back ({ .id = id, .name = "Expression " + std::to_string (id) });
    fillExpressions ();
    selectExpression (static_cast<int> (m_motion.expressions.size ()) - 1);
}

void ShapesDialog::removeExpression () {
    if (expression () != nullptr) {
	PuppetMotion::removeExpression (m_motion, static_cast<size_t> (m_expression));
	fillExpressions ();
	selectExpression (std::min (m_expression, static_cast<int> (m_motion.expressions.size ()) - 1));
    }
}

void ShapesDialog::selectExpression (int index) {
    m_expression = index;
    m_filling = true;
    m_expressions->setCurrentRow (index);
    m_expressionBox->setEnabled (expression () != nullptr);
    m_value->clear ();

    if (expression () != nullptr) {
	m_expressionName->setText (QString::fromStdString (expression ()->name));
	m_low->setValue (expression ()->low);
	m_high->setValue (expression ()->high);
	m_preview->setRange (expression ()->low * STEPS, expression ()->high * STEPS);

	for (int value = expression ()->low; value <= expression ()->high; value++) {
	    m_value->addItem (QString::number (value), value);
	}

	m_value->setCurrentIndex (m_value->count () - 1);
    }

    m_filling = false;
    fillWeights ();
}

void ShapesDialog::setWeight (int value, size_t index, double weight) {
    if (expression () == nullptr || index >= m_motion.shapes.size ()) {
	return;
    }

    auto& cells = expression ()->cells;

    if (weight > 0.0) {
	cells[value][m_motion.shapes[index].id] = weight;
    } else if (cells.contains (value)) {
	cells[value].erase (m_motion.shapes[index].id);

	if (cells[value].empty ()) {
	    cells.erase (value);
	}
    }
}

void ShapesDialog::preview (double value) {
    if (expression () == nullptr) {
	return;
    }

    m_mixing = true;
    m_filling = true;
    m_preview->setValue (static_cast<int> (std::lround (value * STEPS)));
    m_filling = false;
    showPoints ();
}

void ShapesDialog::fillShapes () {
    m_filling = true;
    fillNames (m_shapes, m_motion.shapes);

    m_shapes->setCurrentRow (m_shape);
    m_filling = false;
}

void ShapesDialog::fillExpressions () {
    m_filling = true;
    fillNames (m_expressions, m_motion.expressions);

    m_expressions->setCurrentRow (m_expression);
    m_filling = false;
}

void ShapesDialog::fillWeights () {
    m_weights->setRowCount (0);

    if (expression () == nullptr) {
	return;
    }

    const int value = m_value->currentData ().toInt ();
    const auto cell = expression ()->cells.find (value);

    for (size_t i = 0; i < m_motion.shapes.size (); i++) {
	const int row = static_cast<int> (i);
	auto* name = new QTableWidgetItem (QString::fromStdString (m_motion.shapes[i].name));
	auto* weight = doubleSpin (0.0, 1.0, 2);

	name->setFlags (Qt::ItemIsEnabled);
	weight->setSingleStep (0.1);

	if (cell != expression ()->cells.end ()) {
	    const auto found = cell->second.find (m_motion.shapes[i].id);

	    weight->setValue (found != cell->second.end () ? found->second : 0.0);
	}

	m_weights->insertRow (row);
	m_weights->setItem (row, 0, name);
	m_weights->setCellWidget (row, 1, weight);
	connect (weight, &QDoubleSpinBox::valueChanged, this, [this, value, i] (double now) {
	    setWeight (value, i, now);
	    preview (value);
	});
    }
}

void ShapesDialog::showPoints () {
    std::map<int, double> weights;

    if (m_mixing && expression () != nullptr) {
	weights = PuppetMotion::weightsAt (*expression (), static_cast<double> (m_preview->value ()) / STEPS);
    } else if (shape () != nullptr) {
	weights[shape ()->id] = 1.0;
    }

    std::vector<QPointF> points;

    for (const auto& point : PuppetMotion::shapedPoints (m_mesh, m_motion.shapes, weights)) {
	points.push_back (m_canvas->pixelOf (point));
    }

    m_canvas->setMoved (std::move (points));
}
}
