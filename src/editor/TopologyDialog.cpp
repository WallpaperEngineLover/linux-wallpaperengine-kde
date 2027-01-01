#include "TopologyDialog.h"

#include <algorithm>
#include <set>

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <utility>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"

using nlohmann::json;
namespace PuppetMesh = WallpaperEngine::Editor::PuppetMesh;
namespace PuppetAppearances = WallpaperEngine::Editor::PuppetAppearances;

namespace Editor {
namespace {
    struct ModeEntry {
	MeshCanvas::Mode mode;
	const char* label;
	const char* hint;
    };

    constexpr ModeEntry MODES[] = {
	{ MeshCanvas::Mode::Points, "Select Vertices",
	  "Click a vertex or drag a box around some, Shift adds. Drag a vertex to move the selected ones." },
	{ MeshCanvas::Mode::Edges, "Select Edges",
	  "A removed edge joins its two faces, one at the border takes its face "
	  "along." },
	{ MeshCanvas::Mode::Faces, "Select Faces", "Click a face or drag a box around some, Shift adds." },
	{ MeshCanvas::Mode::Cut, "Mark Edges to Open",
	  "Mark the edges where the mesh comes apart (a mouth, an eyelid), then open them." },
	{ MeshCanvas::Mode::Draw, "Draw Faces",
	  "Click the corners of a new face, on vertices of the mesh or next to it. Enter or a double click closes it, "
	  "Escape starts over." },
    };
}

QString coverageWarning (const json& groups, const PuppetMesh::Mesh& mesh, const PuppetAppearances::Sheet& sheet) {
    PuppetMesh::Coverage all;

    for (const json& group : PuppetMesh::withIslands (groups, mesh, sheet)) {
	const auto one = PuppetMesh::coverageOf (group, mesh, sheet, 0);

	all.unsafe = all.unsafe || one.unsafe;
	all.overflow = all.overflow || one.overflow;
	all.unverified = all.unverified || one.unverified;
    }

    QStringList lines;

    if (all.unsafe) {
	lines << "The mesh of an appearance reaches other artwork or the border of the picture.";
    }

    if (all.overflow) {
	lines << "Some appearances extend beyond the mesh. Adjust the mesh under Edit Topology.";
    }

    if (all.unverified) {
	lines << "A part is too large to check automatically. Check that each mesh covers its artwork and has enough "
		 "transparent space around it.";
    }

    return lines.join ("\n");
}

TopologyDialog::TopologyDialog (
    const WallpaperEngine::Editor::TextureImage& image, Mesh mesh, json appearances, QWidget* parent
) :
    QDialog (parent), m_mesh (std::move (mesh)), m_appearances (std::move (appearances)), m_width (image.width),
    m_height (image.height) {
    m_alpha = WallpaperEngine::Editor::sheetAlpha (image);
    m_highestId = m_mesh.ids.empty () ? 0 : *std::ranges::max_element (m_mesh.ids);

    if (!m_appearances.empty ()) {
	m_sheet = PuppetAppearances::shapesOf ({ m_width, m_height, m_alpha.data () });
    }

    setWindowTitle ("Edit Topology");
    stayOnReturn (this);
    m_canvas = new MeshCanvas (imageFromTexture (image));
    m_modes = new QButtonGroup (this);

    auto* side = new QVBoxLayout;
    const auto button = [this, side] (const char* text, auto action) {
	auto* made = new QPushButton (text);

	made->setAutoDefault (false);
	side->addWidget (made);
	connect (made, &QPushButton::clicked, this, action);

	return made;
    };

    for (const ModeEntry& entry : MODES) {
	auto* mode = button (entry.label, [this, entry] { setMode (entry.mode); });

	mode->setCheckable (true);
	m_modes->addButton (mode, static_cast<int> (entry.mode));
    }

    m_hint = new QLabel;
    m_hint->setWordWrap (true);
    m_hint->setStyleSheet ("color: #9aa0ab;");
    side->addWidget (m_hint);
    side->addWidget (formHeading ("Mesh"));
    m_open = button ("Open Marked Edges", [this] { openMarked (); });
    m_remove = button ("Remove Selected", [this] { removeSelected (); });
    m_reduce = button ("Reduce Vertices", [this] { reduce (); });
    m_inner = button ("Remove Inner Vertices", [this] { removeInner (); });
    m_reduce->setToolTip ("Removes the vertices that lie closest to their neighbours, a tenth of them each time");
    m_undo = button ("Undo", [this] { undo (); });
    m_redo = button ("Redo", [this] { redo (); });
    m_status = new QLabel;
    m_warning = new QLabel;
    m_warning->setWordWrap (true);
    m_warning->setStyleSheet ("color: #e0a030;");
    side->addWidget (m_status);
    side->addWidget (m_warning);
    side->addStretch (1);
    side->addWidget (okCancelBox (this));
    connect (new QShortcut (QKeySequence::Undo, this), &QShortcut::activated, this, [this] { undo (); });
    connect (new QShortcut (QKeySequence::Redo, this), &QShortcut::activated, this, [this] { redo (); });
    connect (new QShortcut (QKeySequence::Delete, this), &QShortcut::activated, this, [this] { removeSelected (); });

    auto* column = new QWidget;
    auto* layout = new QHBoxLayout (this);

    column->setLayout (side);
    column->setFixedWidth (250);
    layout->addWidget (m_canvas, 1);
    layout->addWidget (column);

    m_canvas->selectionChanged = [this] { refresh (); };
    m_canvas->dragStarted = [this] { m_dragged = m_mesh; };
    m_canvas->dragged = [this] (QPointF pixels) { dragPoints (pixels); };
    m_canvas->faceDrawn = [this] (const auto& corners) { drawFace (corners); };
    m_canvas->setMesh (m_mesh);
    setMode (MeshCanvas::Mode::Points);
    resize (1000, 700);
}

void TopologyDialog::setMode (MeshCanvas::Mode mode) {
    m_modes->button (static_cast<int> (mode))->setChecked (true);
    m_hint->setText (MODES[static_cast<size_t> (mode)].hint);
    m_canvas->setMode (mode);
}

void TopologyDialog::change (const std::function<void (Mesh&)>& edit) {
    Mesh next = m_mesh;

    edit (next);

    // the blend shapes know a vertex by its number: a new one must not get the number of one that was removed
    const std::set<int> known (m_mesh.ids.begin (), m_mesh.ids.end ());

    for (int& id : next.ids) {
	if (!known.contains (id)) {
	    id = ++m_highestId;
	}
    }

    // a puppet without a mesh can not be compiled
    if (next.empty () || next == m_mesh) {
	return;
    }

    m_past.push_back (std::exchange (m_mesh, std::move (next)));
    m_future.clear ();
    m_canvas->setMesh (m_mesh);
    m_canvas->clearSelection ();
}

void TopologyDialog::removeSelected () {
    change ([this] (Mesh& mesh) {
	if (m_canvas->mode () == MeshCanvas::Mode::Points) {
	    PuppetMesh::removePoints (mesh, m_canvas->points);
	} else if (m_canvas->mode () == MeshCanvas::Mode::Faces) {
	    PuppetMesh::removeFaces (mesh, m_canvas->faces);
	} else {
	    PuppetMesh::removeEdges (mesh, { m_canvas->edges.begin (), m_canvas->edges.end () });
	}
    });
}

void TopologyDialog::reduce () {
    change ([this] (Mesh& mesh) { PuppetMesh::reducePoints (mesh, m_canvas->points); });
}

void TopologyDialog::removeInner () {
    change ([this] (Mesh& mesh) { PuppetMesh::removeInnerPoints (mesh, m_canvas->points); });
}

void TopologyDialog::openMarked () {
    change ([this] (Mesh& mesh) {
	PuppetMesh::openEdges (mesh, { m_canvas->edges.begin (), m_canvas->edges.end () });
    });
}

void TopologyDialog::drawFace (const std::vector<MeshCanvas::Corner>& corners) {
    change ([this, &corners] (Mesh& mesh) {
	const Mesh before = mesh;
	PuppetMesh::Face face;

	for (const auto& corner : corners) {
	    face.push_back (
		corner.point >= 0 ? static_cast<uint32_t> (corner.point)
				  : PuppetMesh::addPoint (
					mesh,
					{ static_cast<float> (corner.at.x () - m_width / 2.0),
					  static_cast<float> (m_height / 2.0 - corner.at.y ()) }
				    )
	    );
	}

	if (!PuppetMesh::addFace (mesh, face)) {
	    mesh = before;
	}
    });
}

void TopologyDialog::dragPoints (QPointF pixels) {
    Mesh next = m_dragged;

    for (const uint32_t point : m_canvas->points) {
	next.points[point][0] += static_cast<float> (pixels.x ());
	next.points[point][1] -= static_cast<float> (pixels.y ());
    }

    if (m_past.empty () || m_past.back () != m_dragged) {
	m_past.push_back (m_dragged);
    }

    m_future.clear ();
    m_mesh = std::move (next);
    m_canvas->setMesh (m_mesh);
    refresh ();
}

void TopologyDialog::undo () {
    if (!m_past.empty ()) {
	m_future.push_back (std::exchange (m_mesh, m_past.back ()));
	m_past.pop_back ();
	m_canvas->setMesh (m_mesh);
	m_canvas->clearSelection ();
    }
}

void TopologyDialog::redo () {
    if (!m_future.empty ()) {
	m_past.push_back (std::exchange (m_mesh, m_future.back ()));
	m_future.pop_back ();
	m_canvas->setMesh (m_mesh);
	m_canvas->clearSelection ();
    }
}

void TopologyDialog::refresh () {
    const auto mode = m_canvas->mode ();
    const bool points = mode == MeshCanvas::Mode::Points;

    m_remove->setEnabled (!m_canvas->points.empty () || !m_canvas->edges.empty () || !m_canvas->faces.empty ());
    m_open->setEnabled (mode == MeshCanvas::Mode::Cut && !m_canvas->edges.empty ());
    m_reduce->setEnabled (points);
    m_inner->setEnabled (points);
    m_undo->setEnabled (!m_past.empty ());
    m_redo->setEnabled (!m_future.empty ());
    m_status->setText (QString ("%1 vertices, %2 faces, %3 parts")
			   .arg (m_mesh.points.size ())
			   .arg (m_mesh.faces.size ())
			   .arg (PuppetMesh::pieces (m_mesh).second));
    m_warning->setText (coverageWarning (m_appearances, m_mesh, m_sheet));
}
}
