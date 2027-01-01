#include "StateMachineCanvas.h"

#include <algorithm>
#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QWheelEvent>

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using nlohmann::json;

namespace Editor {
namespace {
    constexpr double WIDTH = 152.0, HEIGHT = 78.0, REQUEST_Y = 29.0, COMPLETION_Y = 58.0;
    constexpr double COLUMN = WIDTH + 104.0, ROW = HEIGHT + 38.0;
    constexpr double HANDLE = 6.0;
    const QColor REQUEST (90, 160, 255);
    const QColor COMPLETION (110, 200, 130);
    const QColor LIVE (255, 190, 70);
    const QColor ROUTE (190, 130, 255);

    QPointF port (bool completion, double x = WIDTH) { return { x, completion ? COMPLETION_Y : REQUEST_Y }; }

    std::string idOf (const json& object, const char* key) {
	const json value = object.value (key, json ());

	return value.is_string () ? value.get<std::string> () : value.is_number () ? value.dump () : std::string ();
    }

    QPointF placeOf (size_t index) {
	return { 30.0 + static_cast<double> (index % 4) * COLUMN, 40.0 + static_cast<double> (index / 4) * ROW };
    }
}

StateMachineCanvas::StateMachineCanvas (QWidget* parent) : QWidget (parent) {
    setMinimumSize (320, 180);
    setMouseTracking (true);
    setToolTip (
	"Drag or right-drag to pan / wheel to zoom / double-click state or canvas to focus or unfocus. Drag a handle "
	"to "
	"a destination state to create a transition: the upper one waits for a request, the lower one follows "
	"completion."
    );
}

void StateMachineCanvas::setMachine (
    const json& machine, const json& nodes, const std::map<std::string, QString>& sources
) {
    const std::string id = machine.is_object () ? idOf (machine, "id") : std::string ();

    if (id != m_machine) {
	m_machine = id;
	m_state = m_transition = -1;
	m_fitted = false;
	m_focus = {};
	m_live.clear ();
    }

    m_graph = machine;
    m_route = {};
    m_walked = {};
    m_pending.clear ();
    m_scope.reset ();

    if (const auto [kind, focused] = std::exchange (m_focus, {}); !kind.empty ()) {
	toggleFocus (kind, focused);
    }

    m_states.clear ();
    m_edges.clear ();

    for (const json& entry : WallpaperEngine::Editor::listField (machine, "states")) {
	const std::string state = idOf (entry, "id");
	const auto source = sources.find (idOf (entry, "source"));
	QPointF at = placeOf (m_states.size ());

	for (const json& node : nodes.is_array () ? nodes : json::array ()) {
	    if (node.is_object () && idOf (node, "state") == state) {
		at = { WallpaperEngine::Editor::numberField<double> (node, "x", at.x ()),
		       WallpaperEngine::Editor::numberField<double> (node, "y", at.y ()) };
	    }
	}

	const std::string name = WallpaperEngine::Editor::stringField (entry, "name");

	m_states.push_back (
	    { state, name.empty () ? "Unnamed state" : QString::fromStdString (name),
	      source == sources.end () ? "Missing source" : source->second, at }
	);
    }

    const json& transitions = WallpaperEngine::Editor::listField (machine, "transitions");

    for (size_t t = 0; t < transitions.size (); t++) {
	const json& entry = transitions[t];
	const std::string target = idOf (entry, "target");
	const int to = indexOf (idOf (entry, "destination"));
	QString label = "Completion";

	for (const json& known : WallpaperEngine::Editor::listField (machine, "targets")) {
	    if (!target.empty () && idOf (known, "id") == target) {
		label = QString::fromStdString (WallpaperEngine::Editor::stringField (known, "name"));
	    }
	}

	for (const json& source : WallpaperEngine::Editor::listField (entry, "sources")) {
	    const int from = indexOf (source.is_string () ? source.get<std::string> () : source.dump ());

	    if (from >= 0 && to >= 0) {
		m_edges.push_back ({ static_cast<int> (t), from, to, target.empty (), label, idOf (entry, "id") });
	    }
	}
    }

    std::erase_if (m_edges, [this] (const Edge& edge) {
	const bool alone = edge.completion && edge.from == edge.to
	    && std::ranges::count_if (
		   m_edges, [&edge] (const Edge& other) { return other.completion && other.from == edge.from; }
	       ) == 1;

	if (alone) {
	    m_states[static_cast<size_t> (edge.from)].loops = true;
	}

	return alone;
    });

    if (m_connecting && static_cast<size_t> (m_connecting->first) >= m_states.size ()) {
	m_connecting.reset ();
    }

    update ();
}

void StateMachineCanvas::setSelected (int state, int transition) {
    m_state = state;
    m_transition = transition;
    update ();
}

void StateMachineCanvas::setLive (const std::string& state) {
    if (m_live != state) {
	m_live = state;
	update ();
    }
}

void StateMachineCanvas::setRoute (Marks route) {
    m_route = std::move (route);
    update ();
}

void StateMachineCanvas::setWalked (Marks walked) {
    if (walked.states != m_walked.states || walked.steps != m_walked.steps) {
	m_walked = std::move (walked);
	update ();
    }
}

void StateMachineCanvas::setPending (const std::string& transition) {
    if (m_pending != transition) {
	m_pending = transition;
	update ();
    }
}

void StateMachineCanvas::toggleFocus (const std::string& kind, const std::string& id) {
    if (id.empty () || m_focus == std::pair { kind, id }) {
	m_focus = {};
	m_scope.reset ();
    } else {
	m_focus = { kind, id };
	m_scope = kind == "state" ? WallpaperEngine::Editor::graphScopeOfState (m_graph, id)
				  : WallpaperEngine::Editor::graphScopeOfTarget (m_graph, id);
    }

    update ();
}

void StateMachineCanvas::focusState (const std::string& state) { toggleFocus ("state", state); }

void StateMachineCanvas::focusTarget (const std::string& target) { toggleFocus ("target", target); }

int StateMachineCanvas::indexOf (const std::string& id) const {
    const auto found = std::ranges::find (m_states, id, &State::id);

    return found == m_states.end () ? -1 : static_cast<int> (found - m_states.begin ());
}

// columns by the number of transitions from the first state, each one ordered by where its states are reached from
void StateMachineCanvas::arrange () {
    std::vector<int> column (m_states.size (), -1);
    int last = -1;

    for (size_t start = 0; start < m_states.size (); start++) {
	if (column[start] >= 0) {
	    continue;
	}

	std::vector<int> open { static_cast<int> (start) };

	column[start] = last + 1;

	for (size_t at = 0; at < open.size (); at++) {
	    const int from = open[at];

	    last = std::max (last, column[static_cast<size_t> (from)]);

	    for (const Edge& edge : m_edges) {
		if (edge.from == from && column[static_cast<size_t> (edge.to)] < 0) {
		    column[static_cast<size_t> (edge.to)] = column[static_cast<size_t> (from)] + 1;
		    open.push_back (edge.to);
		}
	    }
	}
    }

    std::vector<double> rank (m_states.size (), 0.0);

    for (int c = 0; c <= last; c++) {
	std::vector<std::pair<double, size_t>> here;

	for (size_t i = 0; i < m_states.size (); i++) {
	    if (column[i] != c) {
		continue;
	    }

	    double sum = 0.0;
	    int count = 0;

	    for (const Edge& edge : m_edges) {
		if (static_cast<size_t> (edge.to) == i && column[static_cast<size_t> (edge.from)] < c) {
		    sum += rank[static_cast<size_t> (edge.from)];
		    count++;
		}
	    }

	    here.emplace_back (count > 0 ? sum / count : 0.0, i);
	}

	std::ranges::sort (here);

	for (size_t row = 0; row < here.size (); row++) {
	    const size_t i = here[row].second;

	    rank[i] = static_cast<double> (row) - static_cast<double> (here.size () - 1) / 2.0;
	    m_states[i].at = { 30.0 + c * COLUMN, 40.0 + rank[i] * ROW };
	}
    }

    fit ();
    emit layoutChanged ();
}

void StateMachineCanvas::fit () {
    QRectF all;

    for (const State& state : m_states) {
	all |= QRectF (state.at, QSizeF (WIDTH, HEIGHT));
    }

    if (all.isEmpty ()) {
	return;
    }

    m_zoom = std::clamp (std::min (width () / (all.width () + 60.0), height () / (all.height () + 60.0)), 0.3, 1.0);
    m_pan = QPointF (width () / 2.0, height () / 2.0) - all.center () * m_zoom;
    m_fitted = true;
    update ();
}

json StateMachineCanvas::nodes () const {
    json out = json::array ();

    for (const State& state : m_states) {
	out.push_back ({ { "state", state.id }, { "x", state.at.x () }, { "y", state.at.y () } });
    }

    return out;
}

QPointF StateMachineCanvas::position (const std::string& state) const {
    const int index = indexOf (state);

    return index < 0 ? QPointF () : m_states[static_cast<size_t> (index)].at;
}

QPointF StateMachineCanvas::handle (int state, bool completion) const {
    const QPointF at = m_states[static_cast<size_t> (state)].at + port (completion);

    return at * m_zoom + m_pan;
}

QPointF StateMachineCanvas::middle (int state) const {
    return (m_states[static_cast<size_t> (state)].at + QPointF (WIDTH / 2.0, HEIGHT / 2.0)) * m_zoom + m_pan;
}

int StateMachineCanvas::stateAt (QPointF graph) const {
    for (size_t i = m_states.size (); i-- > 0;) {
	if (QRectF (m_states[i].at, QSizeF (WIDTH, HEIGHT)).contains (graph)) {
	    return static_cast<int> (i);
	}
    }

    return -1;
}

std::optional<std::pair<int, bool>> StateMachineCanvas::handleAt (QPointF graph) const {
    for (size_t i = m_states.size (); i-- > 0;) {
	for (const bool completion : { false, true }) {
	    const QPointF away = graph - m_states[i].at - port (completion);

	    if (std::hypot (away.x (), away.y ()) <= HANDLE + 4.0) {
		return std::pair { static_cast<int> (i), completion };
	    }
	}
    }

    return std::nullopt;
}

QPainterPath StateMachineCanvas::pathOf (const Edge& edge) const {
    const QPointF from = m_states[static_cast<size_t> (edge.from)].at + port (edge.completion);
    const QPointF to = m_states[static_cast<size_t> (edge.to)].at + port (edge.completion, 0.0);
    QPainterPath path (from);

    if (to.x () > from.x ()) {
	const double bend = std::max (30.0, (to.x () - from.x ()) / 2.0);

	path.cubicTo (from + QPointF (bend, 0.0), to - QPointF (bend, 0.0), to);

	return path;
    }

    // back to the left: around below the boxes, requests above them
    const double side = edge.completion ? 1.0 : -1.0;
    const double outer = edge.completion ? std::max (from.y (), to.y ()) + 70.0 : std::min (from.y (), to.y ()) - 80.0;
    const QPointF middle ((from.x () + to.x ()) / 2.0, outer);

    path.cubicTo (from + QPointF (60.0, 0.0), QPointF (from.x () + 40.0, outer - side * 5.0), middle);
    path.cubicTo (QPointF (to.x () - 40.0, outer - side * 5.0), to - QPointF (60.0, 0.0), to);

    return path;
}

int StateMachineCanvas::edgeAt (QPointF graph) const {
    QPainterPathStroker stroker;

    stroker.setWidth (12.0);

    for (const Edge& edge : m_edges) {
	if (stroker.createStroke (pathOf (edge)).contains (graph)) {
	    return edge.transition;
	}
    }

    return -1;
}

bool StateMachineCanvas::muted (int state) const {
    return m_scope && !m_scope->states.contains (m_states[static_cast<size_t> (state)].id);
}

QColor StateMachineCanvas::colourOf (const Edge& edge) const {
    const std::pair step { static_cast<size_t> (edge.transition), m_states[static_cast<size_t> (edge.from)].id };

    if (edge.transition == m_transition) {
	return Qt::white;
    }

    if (m_walked.steps.contains (step)) {
	return LIVE;
    }

    if (m_route.steps.contains (step)) {
	return ROUTE;
    }

    return edge.completion ? COMPLETION : REQUEST;
}

void StateMachineCanvas::paintEdge (QPainter& painter, const Edge& edge) const {
    const std::string& source = m_states[static_cast<size_t> (edge.from)].id;
    const QColor colour = colourOf (edge);
    const bool marked = colour != COMPLETION && colour != REQUEST;
    const bool waited = !m_pending.empty () && edge.id == m_pending && source == m_live;
    const QPainterPath path = pathOf (edge);
    const QPointF end = path.currentPosition ();

    painter.setOpacity (
	m_scope && !m_scope->steps.contains ({ static_cast<size_t> (edge.transition), source }) ? 0.2 : 1.0
    );
    painter.setPen (QPen (waited ? LIVE : colour, marked || waited ? 2.5 : 1.5, waited ? Qt::DashLine : Qt::SolidLine));
    painter.setBrush (Qt::NoBrush);
    painter.drawPath (path);
    painter.setBrush (colour);
    painter.drawPolygon (QPolygonF { end, end + QPointF (-10.0, -5.0), end + QPointF (-10.0, 5.0) });

    const QPointF at = path.pointAtPercent (0.5);
    const QRectF text = painter.fontMetrics ().boundingRect (edge.label).adjusted (-5, -2, 5, 2);
    const QRectF plate (at - QPointF (text.width (), text.height ()) / 2.0, text.size ());

    painter.setBrush (QColor (28, 31, 37));
    painter.drawRoundedRect (plate, 4.0, 4.0);
    painter.drawText (plate, Qt::AlignCenter, edge.label);
    painter.setOpacity (1.0);
}

void StateMachineCanvas::paintState (QPainter& painter, int index) const {
    const State& state = m_states[static_cast<size_t> (index)];
    const QRectF box (state.at, QSizeF (WIDTH, HEIGHT));
    const bool live = !m_live.empty () && state.id == m_live;
    const bool walked = m_walked.states.contains (state.id);
    const bool routed = m_route.states.contains (state.id);
    const QFontMetrics metrics = painter.fontMetrics ();

    painter.setOpacity (muted (index) ? 0.25 : 1.0);
    painter.setPen (QPen (
	live                   ? LIVE
	    : index == m_state ? QColor (Qt::white)
	    : routed           ? ROUTE
	    : walked           ? LIVE.darker (150)
			       : QColor (70, 76, 88),
	live || routed || index == m_state ? 2.0 : 1.0
    ));
    painter.setBrush (QColor (36, 40, 48));
    painter.drawRoundedRect (box, 6.0, 6.0);
    painter.setPen (Qt::white);
    painter.drawText (
	box.adjusted (10, 6, -20, -HEIGHT + 26), Qt::AlignLeft | Qt::AlignVCenter,
	metrics.elidedText (
	    state.name + (state.loops ? QString::fromUtf8 ("  \u21BB") : QString ()), Qt::ElideRight, 122
	)
    );
    painter.setPen (QColor (154, 160, 171));
    painter.drawText (
	box.adjusted (10, 30, -20, -26), Qt::AlignLeft | Qt::AlignVCenter,
	metrics.elidedText (state.source, Qt::ElideRight, 122)
    );

    for (const bool completion : { false, true }) {
	painter.setPen (Qt::NoPen);
	painter.setBrush (completion ? COMPLETION : REQUEST);
	painter.drawEllipse (state.at + port (completion), HANDLE, HANDLE);
    }

    painter.setOpacity (1.0);
}

void StateMachineCanvas::paintEvent (QPaintEvent* /*event*/) {
    QPainter painter (this);

    painter.fillRect (rect (), QColor (20, 22, 26));
    painter.setRenderHint (QPainter::Antialiasing);

    if (m_states.empty ()) {
	painter.setPen (QColor (154, 160, 171));
	painter.drawText (rect (), Qt::AlignCenter, "Create a state machine to add states and targets.");

	return;
    }

    painter.translate (m_pan);
    painter.scale (m_zoom, m_zoom);

    for (const Edge& edge : m_edges) {
	paintEdge (painter, edge);
    }

    for (size_t i = 0; i < m_states.size (); i++) {
	paintState (painter, static_cast<int> (i));
    }

    if (m_connecting) {
	const auto [state, completion] = *m_connecting;

	painter.setPen (QPen (completion ? COMPLETION : REQUEST, 1.5, Qt::DashLine));
	painter.drawLine (m_states[static_cast<size_t> (state)].at + port (completion), toGraph (m_pointer));
    }
}

void StateMachineCanvas::mousePressEvent (QMouseEvent* event) {
    const QPointF at = toGraph (event->position ());

    m_from = m_pointer = event->position ();
    m_moved = false;

    if (event->button () != Qt::LeftButton) {
	m_panning = true;

	return;
    }

    if ((m_connecting = handleAt (at))) {
	return;
    }

    m_dragged = stateAt (at);

    if (m_dragged >= 0) {
	emit statePicked (m_dragged);
    } else if (const int transition = edgeAt (at); transition >= 0) {
	emit transitionPicked (transition);
    } else {
	m_panning = true;
    }
}

void StateMachineCanvas::mouseMoveEvent (QMouseEvent* event) {
    const QPointF way = event->position () - m_pointer;

    m_pointer = event->position ();

    if (m_panning) {
	m_pan += way;
    } else if (m_dragged >= 0 && static_cast<size_t> (m_dragged) < m_states.size ()) {
	m_states[static_cast<size_t> (m_dragged)].at += way / m_zoom;
	m_moved = m_moved || (event->position () - m_from).manhattanLength () > 2.0;
    } else if (!m_connecting) {
	return;
    }

    update ();
}

void StateMachineCanvas::mouseReleaseEvent (QMouseEvent* event) {
    const auto connecting = std::exchange (m_connecting, std::nullopt);
    const bool moved = m_dragged >= 0 && m_moved;

    m_dragged = -1;
    m_panning = false;
    update ();

    if (moved) {
	emit layoutChanged ();
    }

    if (const int to = connecting ? stateAt (toGraph (event->position ())) : -1; to >= 0) {
	emit connected (connecting->first, to, connecting->second);
    }
}

void StateMachineCanvas::mouseDoubleClickEvent (QMouseEvent* event) {
    const int at = stateAt (toGraph (event->position ()));

    focusState (at < 0 ? std::string () : m_states[static_cast<size_t> (at)].id);
}

void StateMachineCanvas::wheelEvent (QWheelEvent* event) {
    const QPointF under = toGraph (event->position ());

    m_zoom = std::clamp (m_zoom * wheelZoom (*event, 1.1), 0.2, 3.0);
    m_pan = event->position () - under * m_zoom;
    update ();
    event->accept ();
}

void StateMachineCanvas::showEvent (QShowEvent* event) {
    QWidget::showEvent (event);

    if (!m_fitted) {
	fit ();
    }
}
}
