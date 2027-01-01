#include "TimelineView.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using nlohmann::json;
namespace Edit = WallpaperEngine::Editor::TimelineEdit;

namespace Editor {
namespace {
    constexpr int ROW = 20;
    constexpr int RULER = 22;
    constexpr int LABELS = 190;
    constexpr int MARGIN = 12;
    constexpr int REACH = 6;
    // a handle's lengths are written in thirds
    constexpr double HANDLE = 3.0;

    const QColor CHANNEL_COLOURS[]
	= { QColor (240, 90, 90), QColor (110, 200, 90), QColor (90, 150, 250), QColor (230, 190, 80) };

    QString channelName (size_t channel, size_t count) {
	return count == 1 ? QString ("Value") : QString (QChar ("XYZW"[channel % 4]));
    }

    template <typename Visit> void eachKey (const TimelineView::Track& track, const Visit& visit) {
	for (size_t c = 0; c < Edit::channelsOf (track.animation); c++) {
	    for (const auto& key : track.animation["c" + std::to_string (c)]) {
		visit (c, key, static_cast<int> (key["frame"].get<double> ()));
	    }
	}
    }
}

class TimelineCanvas : public QWidget {
public:
    explicit TimelineCanvas (TimelineView& view) : m_view (view) {
	setMouseTracking (true);
	setMinimumHeight (140);
	setFocusPolicy (Qt::StrongFocus);
    }

    struct Row {
	enum class Kind { Group, Track, Channel } kind = Kind::Track;
	QString label;
	QString group;
	size_t track = 0;
	size_t channel = 0;
	int depth = 0;
    };

    bool curves = false;
    int scroll = 0;
    std::vector<Row> rows;
    std::set<QString> opened;

    void buildRows () {
	rows.clear ();
	m_places.clear ();
	m_animated.clear ();

	for (const auto& track : m_view.m_tracks) {
	    QString place;

	    for (const auto& folder : foldersOf (track)) {
		place += folder.id + "\n";

		if (Edit::channelsOf (track.animation) > 0) {
		    m_animated.insert (place);
		}
	    }

	    m_places.push_back (place);
	}

	std::set<QString> shown;

	for (size_t t = 0; t < m_view.m_tracks.size (); t++) {
	    const auto& track = m_view.m_tracks[t];
	    const auto folders = foldersOf (track);
	    QString place;
	    bool open = true;
	    int depth = 0;

	    for (const auto& folder : folders) {
		place += folder.id + "\n";

		if (shown.insert (place).second) {
		    rows.push_back ({ Row::Kind::Group, folder.name, place, t, 0, depth });
		}

		depth++;

		if (!isOpen (place)) {
		    open = false;

		    break;
		}
	    }

	    if (!open) {
		continue;
	    }

	    rows.push_back ({ Row::Kind::Track, track.label, place, t, 0, depth });

	    const size_t channels = channelsIn (t);

	    for (size_t c = 0; channels > 1 && isOpen (t) && c < channels; c++) {
		rows.push_back ({ Row::Kind::Channel, channelName (c, channels), place, t, c, depth + 1 });
	    }
	}

	update ();
    }

    void fitFrames () {
	m_pixels = std::max (0.05, (width () - LABELS - 2.0 * MARGIN) / std::max (1, m_view.m_clock.length));
	m_from = 0.0;
    }

    void fitValues () {
	double low = std::numeric_limits<double>::infinity (), high = -low;

	for (const auto& track : m_view.m_tracks) {
	    eachKey (track, [&low, &high] (size_t /*channel*/, const json& key, int /*frame*/) {
		low = std::min (low, key["value"].get<double> ());
		high = std::max (high, key["value"].get<double> ());
	    });
	}

	if (!(low <= high)) {
	    low = 0.0;
	    high = 1.0;
	}

	const double room = std::max (high - low, 1e-3 + std::abs (high) * 0.2);

	m_middle = (low + high) / 2.0;
	m_valueScale = std::max (1.0, height () - RULER - 40.0) / (room * 1.2);
    }

protected:
    void resizeEvent (QResizeEvent* /*event*/) override { fitUnlessZoomed (); }

    void paintEvent (QPaintEvent* /*event*/) override {
	QPainter painter (this);

	painter.fillRect (rect (), QColor (20, 22, 26));
	painter.setFont (QFont (font ().family (), 8));

	const QRect area (LABELS, 0, width () - LABELS, height ());

	painter.save ();
	painter.setClipRect (area);
	paintFrames (painter);

	if (curves) {
	    paintCurves (painter);
	} else {
	    paintKeys (painter);
	}

	const double head = xOf (m_view.m_frame);

	painter.setPen (QPen (QColor (255, 120, 80), 1));
	painter.drawLine (QPointF (head, 0), QPointF (head, height ()));

	if (m_box) {
	    painter.setPen (QColor (120, 180, 255));
	    painter.setBrush (QColor (120, 180, 255, 40));
	    painter.drawRect (m_box->normalized ());
	}

	painter.restore ();
	paintLabels (painter);
    }

    void mousePressEvent (QMouseEvent* event) override {
	const QPointF at = event->position ();

	setFocus ();
	m_pressed = at;
	m_moved = 0;

	if (event->button () == Qt::RightButton) {
	    if (at.x () < LABELS) {
		if (const Row* row = rowAt (at.y ()); row != nullptr && row->kind != Row::Kind::Group) {
		    emit m_view.trackMenuRequested (static_cast<int> (row->track), event->globalPosition ().toPoint ());
		}
	    } else {
		m_drag = Drag::Pan;
		m_startFrom = m_from;
		m_startMiddle = m_middle;
	    }

	    return;
	}

	if (event->button () != Qt::LeftButton) {
	    return;
	}

	if (at.x () < LABELS) {
	    pressLabel (at);
	} else if (at.y () < RULER) {
	    m_drag = Drag::Playhead;
	    m_view.setFrame (frameAt (at.x ()));
	} else if (curves && pressHandle (at)) {
	    m_drag = Drag::Handle;
	} else if (const auto keys = keysAt (at); !keys.empty ()) {
	    choose (keys, event->modifiers ());
	    m_drag = Drag::Keys;
	    m_startValue = valueOf (at.y ());
	} else {
	    m_drag = Drag::Box;
	    m_box = QRectF (at, at);
	}

	update ();
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	const QPointF at = event->position ();

	// a window that opened meanwhile took the release
	if (m_drag != Drag::None && event->buttons () == Qt::NoButton) {
	    mouseReleaseEvent (event);
	}

	switch (m_drag) {
	    case Drag::Playhead:
		m_view.setFrame (frameAt (at.x ()));
		break;
	    case Drag::Pan:
		m_from = m_startFrom - (at.x () - m_pressed.x ()) / m_pixels;
		m_middle = m_startMiddle + (at.y () - m_pressed.y ()) / m_valueScale;
		m_zoomed = true;
		update ();
		break;
	    case Drag::Box:
		m_box->setBottomRight (at);
		update ();
		break;
	    case Drag::Keys:
		dragKeys (at, event->modifiers ());
		break;
	    case Drag::Handle:
		dragHandle (at);
		break;
	    case Drag::None:
		break;
	}
    }

    void mouseReleaseEvent (QMouseEvent* event) override {
	if (m_drag == Drag::Box && m_box) {
	    choose (keysIn (m_box->normalized ()), event->modifiers ());
	    m_box.reset ();
	}

	m_drag = Drag::None;

	if (!m_touched.empty ()) {
	    const auto touched = std::exchange (m_touched, {});

	    m_view.announce (touched);
	}

	m_view.refresh ();
    }

    void mouseDoubleClickEvent (QMouseEvent* event) override {
	const QPointF at = event->position ();

	if (event->button () != Qt::LeftButton || at.x () < LABELS || at.y () < RULER || !keysAt (at).empty ()) {
	    return;
	}

	const Row* row = curves ? nullptr : rowAt (at.y ());

	if (curves || row != nullptr) {
	    m_view.setFrame (frameAt (at.x ()));
	    m_view.insertKeys (
		row != nullptr && row->kind != Row::Kind::Group ? std::optional (row->track) : std::nullopt
	    );
	}
    }

    void wheelEvent (QWheelEvent* event) override {
	const double step = wheelZoom (*event, 1.15);

	event->accept ();

	// sideways, or the end of a swipe
	if (event->angleDelta ().y () == 0) {
	    return;
	}

	if (event->position ().x () < LABELS) {
	    m_wheeled += event->angleDelta ().y () * ROW / 120.0;

	    const double whole = std::trunc (m_wheeled);

	    m_view.m_scroll->setValue (m_view.m_scroll->value () - static_cast<int> (whole));
	    m_wheeled -= whole;
	} else if (curves && (event->modifiers () & (Qt::ShiftModifier | Qt::ControlModifier))) {
	    m_valueScale *= step;
	    m_zoomed = true;
	} else {
	    const double frame = m_from + (event->position ().x () - LABELS - MARGIN) / m_pixels;

	    m_pixels = std::clamp (m_pixels * step, 0.02, 60.0);
	    m_from = frame - (event->position ().x () - LABELS - MARGIN) / m_pixels;
	    m_zoomed = true;
	}

	update ();
    }

public:
    [[nodiscard]] bool dragging () const { return m_drag == Drag::Keys || m_drag == Drag::Handle; }

    void dropDrag () {
	m_drag = Drag::None;
	m_box.reset ();
	m_touched.clear ();
    }

    void fitUnlessZoomed () {
	if (!m_zoomed) {
	    fitFrames ();
	    fitValues ();
	}
    }

    void resetView () {
	m_zoomed = false;
	fitFrames ();
	fitValues ();
	update ();
    }

private:
    enum class Drag { None, Playhead, Pan, Box, Keys, Handle };

    [[nodiscard]] static std::vector<TimelineView::Track::Folder> foldersOf (const TimelineView::Track& track) {
	return !track.folders.empty () || track.group.isEmpty ()
	    ? track.folders
	    : std::vector<TimelineView::Track::Folder> { { track.group, track.group } };
    }

    [[nodiscard]] QString idOf (size_t track) const { return m_places[track] + "#" + m_view.m_tracks[track].label; }

    [[nodiscard]] size_t channelsIn (size_t track) const {
	const size_t animated = Edit::channelsOf (m_view.m_tracks[track].animation);

	return animated > 0 ? animated : m_view.m_tracks[track].values.size ();
    }

    // what holds keys is open until it is folded
    [[nodiscard]] bool isOpen (const QString& place) const {
	if (const auto chosen = m_chosen.find (place); chosen != m_chosen.end ()) {
	    return chosen->second;
	}

	return m_animated.contains (place) || opened.contains (place.chopped (1).section ('\n', -1));
    }

    [[nodiscard]] bool isOpen (size_t track) const {
	const auto chosen = m_chosen.find (idOf (track));

	return chosen != m_chosen.end () ? chosen->second : Edit::channelsOf (m_view.m_tracks[track].animation) > 0;
    }

    [[nodiscard]] bool isOpen (const Row& row) const {
	return row.kind == Row::Kind::Group ? isOpen (row.group) : isOpen (row.track);
    }

    [[nodiscard]] double xOf (double frame) const { return LABELS + MARGIN + (frame - m_from) * m_pixels; }

    [[nodiscard]] double yOf (double value) const {
	return RULER + (height () - RULER) / 2.0 - (value - m_middle) * m_valueScale;
    }

    [[nodiscard]] double valueOf (double y) const {
	return m_middle - (y - RULER - (height () - RULER) / 2.0) / m_valueScale;
    }

    [[nodiscard]] int frameAt (double x) const {
	return std::clamp (
	    static_cast<int> (std::lround (m_from + (x - LABELS - MARGIN) / m_pixels)), 0, m_view.m_clock.lastFrame ()
	);
    }

    [[nodiscard]] const Row* rowAt (double y) const {
	const int index = static_cast<int> (std::floor ((y - RULER + scroll) / ROW));

	return y >= RULER && index >= 0 && static_cast<size_t> (index) < rows.size ()
	    ? &rows[static_cast<size_t> (index)]
	    : nullptr;
    }

    [[nodiscard]] std::map<int, std::set<TimelineView::Selected>> keysOf (const Row& row) const {
	const bool group = row.kind == Row::Kind::Group;
	const size_t end = group ? m_view.m_tracks.size () : std::min (row.track + 1, m_view.m_tracks.size ());
	std::map<int, std::set<TimelineView::Selected>> keys;

	for (size_t t = group ? 0 : row.track; t < end; t++) {
	    if (group && !m_places[t].startsWith (row.group)) {
		continue;
	    }

	    eachKey (m_view.m_tracks[t], [&] (size_t channel, const json& /*key*/, int frame) {
		if (row.kind != Row::Kind::Channel || channel == row.channel) {
		    keys[frame].insert ({ t, { channel, frame } });
		}
	    });
	}

	return keys;
    }

    template <typename Visit> void eachPoint (const Visit& visit) const {
	for (size_t t = 0; t < m_view.m_tracks.size (); t++) {
	    eachKey (m_view.m_tracks[t], [&] (size_t channel, const json& key, int frame) {
		visit (
		    TimelineView::Selected { t, { channel, frame } }, key,
		    QPointF (xOf (frame), yOf (key["value"].get<double> ()))
		);
	    });
	}
    }

    [[nodiscard]] std::set<TimelineView::Selected> keysAt (QPointF at) const {
	std::set<TimelineView::Selected> found;

	if (curves) {
	    eachPoint ([&] (const TimelineView::Selected& key, const json& /*value*/, QPointF point) {
		if (found.empty () && std::abs (point.x () - at.x ()) <= REACH
		    && std::abs (point.y () - at.y ()) <= REACH) {
		    found.insert (key);
		}
	    });

	    return found;
	}

	if (const Row* row = rowAt (at.y ())) {
	    for (const auto& [frame, keys] : keysOf (*row)) {
		if (std::abs (xOf (frame) - at.x ()) <= REACH) {
		    found = keys;
		}
	    }
	}

	return found;
    }

    [[nodiscard]] std::set<TimelineView::Selected> keysIn (const QRectF& box) const {
	std::set<TimelineView::Selected> found;

	if (curves) {
	    eachPoint ([&] (const TimelineView::Selected& key, const json& /*value*/, QPointF point) {
		if (box.contains (point)) {
		    found.insert (key);
		}
	    });

	    return found;
	}

	for (size_t i = 0; i < rows.size (); i++) {
	    const double y = RULER + (static_cast<double> (i) + 0.5) * ROW - scroll;

	    for (const auto& [frame, keys] : keysOf (rows[i])) {
		if (box.contains (QPointF (xOf (frame), y))) {
		    found.insert (keys.begin (), keys.end ());
		}
	    }
	}

	return found;
    }

    void choose (const std::set<TimelineView::Selected>& keys, Qt::KeyboardModifiers modifiers) {
	auto now = m_view.m_selected;
	const bool all = std::ranges::includes (now, keys);

	if (modifiers & Qt::ControlModifier) {
	    for (const auto& key : keys) {
		all ? static_cast<void> (now.erase (key)) : static_cast<void> (now.insert (key));
	    }
	} else if (modifiers & Qt::ShiftModifier) {
	    now.insert (keys.begin (), keys.end ());
	} else if (!all || keys.empty ()) {
	    now = keys;
	}

	m_view.select (std::move (now));
    }

    void pressLabel (QPointF at) {
	const Row* row = rowAt (at.y ());

	if (row == nullptr) {
	    m_view.select ({});

	    return;
	}

	const QString id = row->kind == Row::Kind::Group ? row->group : idOf (row->track);

	if (at.x () < 18 && row->kind != Row::Kind::Channel) {
	    m_chosen[id] = !isOpen (*row);
	    m_view.refresh ();

	    return;
	}

	std::set<TimelineView::Selected> keys;

	for (const auto& [frame, some] : keysOf (*row)) {
	    keys.insert (some.begin (), some.end ());
	}

	m_view.select (std::move (keys));
    }

    void dragKeys (QPointF at, Qt::KeyboardModifiers modifiers) {
	const int wanted = static_cast<int> (std::lround ((at.x () - m_pressed.x ()) / m_pixels));
	std::set<size_t> touched;

	for (const auto& key : m_view.m_selected) {
	    touched.insert (key.track);
	}

	if (wanted != m_moved && m_view.shiftSelected (wanted - m_moved)) {
	    m_moved = wanted;
	    m_touched.insert (touched.begin (), touched.end ());
	}

	if (curves && !(modifiers & Qt::ShiftModifier)) {
	    const double value = valueOf (at.y ());

	    for (const auto& key : m_view.m_selected) {
		auto& track = m_view.m_tracks[key.track];

		if (json* found = track.readOnly ? nullptr : Edit::findKey (track.animation, key.key)) {
		    (*found)["value"] = (*found)["value"].get<double> () + value - m_startValue;
		    m_touched.insert (key.track);
		}
	    }

	    for (const size_t track : m_touched) {
		Edit::tidy (m_view.m_tracks[track].animation, m_view.m_clock);
	    }

	    m_startValue = value;
	}

	update ();
    }

    [[nodiscard]] QPointF handlePoint (const json& key, const char* side) const {
	const json& handle = key[side];

	return { xOf (key["frame"].get<double> () + handle["x"].get<double> () * HANDLE),
		 yOf (key["value"].get<double> () + handle["y"].get<double> () * HANDLE) };
    }

    bool pressHandle (QPointF at) {
	for (const auto& selected : m_view.m_selected) {
	    auto& track = m_view.m_tracks[selected.track];
	    const json* key = track.readOnly ? nullptr : Edit::findKey (track.animation, selected.key);

	    for (const char* side : { "back", "front" }) {
		if (key == nullptr || !WallpaperEngine::Editor::boolField ((*key)[side], "enabled")) {
		    continue;
		}

		const QPointF point = handlePoint (*key, side);

		if (std::abs (point.x () - at.x ()) <= REACH && std::abs (point.y () - at.y ()) <= REACH) {
		    m_handle = { selected, side };

		    return true;
		}
	    }
	}

	return false;
    }

    // both ends turn together unless the key says otherwise; a handle that is moved is laid out by hand from then on
    void dragHandle (QPointF at) {
	auto& track = m_view.m_tracks[m_handle.first.track];
	json* key = Edit::findKey (track.animation, m_handle.first.key);

	if (key == nullptr) {
	    return;
	}

	const bool back = m_handle.second == "back";
	json& handle = (*key)[m_handle.second];
	json& other = (*key)[back ? "front" : "back"];
	const double frames
	    = (m_from + (at.x () - LABELS - MARGIN) / m_pixels - (*key)["frame"].get<double> ()) / HANDLE;

	handle["x"] = back ? std::clamp (frames, -2.0, 0.0) : std::clamp (frames, 0.0, 2.0);
	handle["y"] = (valueOf (at.y ()) - (*key)["value"].get<double> ()) / HANDLE;
	handle.erase ("magic");

	if (WallpaperEngine::Editor::boolField (other, "enabled")
	    && WallpaperEngine::Editor::boolField (*key, "lockangle", true)) {
	    other.erase ("magic");
	    other["x"] = -handle["x"].get<double> ();
	    other["y"] = -handle["y"].get<double> ();
	}

	m_touched.insert (m_handle.first.track);
	update ();
    }

    void paintFrames (QPainter& painter) {
	int step = 1;

	for (const int wider : { 5, 10, 25, 50, 100, 250, 500, 1000, 5000 }) {
	    if (step * m_pixels < 45.0) {
		step = wider;
	    }
	}

	painter.fillRect (LABELS, 0, width () - LABELS, RULER, QColor (32, 35, 42));

	const double end = xOf (m_view.m_clock.length);

	painter.fillRect (QRectF (end, RULER, std::max (0.0, width () - end), height ()), QColor (14, 15, 18));

	for (int frame = 0; frame <= m_view.m_clock.length; frame += step) {
	    const double x = xOf (frame);

	    painter.setPen (QColor (45, 49, 58));
	    painter.drawLine (QPointF (x, RULER), QPointF (x, height ()));
	    painter.setPen (QColor (150, 156, 168));
	    painter.drawText (QPointF (x + 3, 15), QString::number (frame));
	}
    }

    void paintKeys (QPainter& painter) {
	painter.setRenderHint (QPainter::Antialiasing);

	for (size_t i = 0; i < rows.size (); i++) {
	    const double y = RULER + (static_cast<double> (i) + 0.5) * ROW - scroll;

	    if (y < RULER || y > height () + ROW) {
		continue;
	    }

	    painter.setPen (QColor (36, 39, 47));
	    painter.drawLine (QPointF (LABELS, y + ROW / 2.0), QPointF (width (), y + ROW / 2.0));

	    for (const auto& [frame, keys] : keysOf (rows[i])) {
		const auto chosen = std::ranges::count_if (keys, [this] (const auto& key) {
		    return m_view.m_selected.contains (key);
		});
		const bool fixed = std::ranges::all_of (keys, [this] (const auto& key) {
		    return m_view.m_tracks[key.track].readOnly;
		});
		const double half = rows[i].kind == Row::Kind::Channel ? 4.0 : 5.0;
		const double x = xOf (frame);
		const QPolygonF mark { { { x, y - half }, { x + half, y }, { x, y + half }, { x - half, y } } };

		painter.setPen (Qt::NoPen);
		painter.setBrush (
		    chosen == 0 ? (fixed ? QColor (95, 100, 112) : QColor (200, 205, 215))
			: chosen == static_cast<std::ptrdiff_t> (keys.size ()) ? QColor (117, 103, 240)
									       : QColor (160, 150, 230)
		);
		painter.drawPolygon (mark);
	    }
	}
    }

    void paintCurves (QPainter& painter) {
	painter.setRenderHint (QPainter::Antialiasing);

	for (const auto& track : m_view.m_tracks) {
	    for (size_t c = 0; c < Edit::channelsOf (track.animation); c++) {
		QPainterPath path;
		const double step = std::max (1.0, 2.0 / m_pixels);
		const auto curve = Edit::curveOf (track.animation, c, m_view.m_clock);

		for (int i = 0; i * step <= m_view.m_clock.length; i++) {
		    const double frame = i * step;
		    const QPointF point (xOf (frame), yOf (curve (frame)));

		    i == 0 ? path.moveTo (point) : path.lineTo (point);
		}

		QColor colour = CHANNEL_COLOURS[c % 4];

		colour.setAlpha (track.readOnly ? 90 : 255);
		painter.setPen (QPen (colour, 1.5));
		painter.setBrush (Qt::NoBrush);
		painter.drawPath (path);
	    }
	}

	eachPoint ([&] (const TimelineView::Selected& selected, const json& key, QPointF point) {
	    const bool chosen = m_view.m_selected.contains (selected);

	    if (chosen) {
		for (const char* side : { "back", "front" }) {
		    if (WallpaperEngine::Editor::boolField (key[side], "enabled")) {
			const QPointF end = handlePoint (key, side);

			painter.setPen (QColor (170, 175, 190));
			painter.drawLine (point, end);
			painter.fillRect (QRectF (end.x () - 3, end.y () - 3, 6, 6), QColor (170, 175, 190));
		    }
		}
	    }

	    painter.fillRect (
		QRectF (point.x () - 4, point.y () - 4, 8, 8),
		chosen ? QColor (255, 255, 255) : CHANNEL_COLOURS[selected.key.channel % 4]
	    );
	});
    }

    void paintLabels (QPainter& painter) {
	painter.fillRect (0, 0, LABELS, height (), QColor (26, 28, 34));
	painter.setClipRect (0, RULER, LABELS, height () - RULER);

	for (size_t i = 0; i < rows.size (); i++) {
	    const Row& row = rows[i];
	    const int y = RULER + static_cast<int> (i) * ROW - scroll;

	    if (y + 2 * ROW < RULER || y > height () + ROW) {
		continue;
	    }

	    const int indent = 18 + 8 * row.depth;
	    const bool fixed = row.kind != Row::Kind::Group
		&& (m_view.m_tracks[row.track].readOnly
		    || Edit::channelsOf (m_view.m_tracks[row.track].animation) == 0);

	    painter.setPen (QColor (36, 39, 47));
	    painter.drawLine (0, y + ROW, LABELS, y + ROW);
	    painter.setPen (
		fixed                                ? QColor (120, 125, 138)
		    : row.kind == Row::Kind::Channel ? CHANNEL_COLOURS[row.channel % 4]
						     : QColor (215, 219, 228)
	    );

	    if (row.kind != Row::Kind::Channel && (row.kind == Row::Kind::Group || channelsIn (row.track) > 1)) {
		const bool shut = !isOpen (row);

		painter.drawText (QRect (4, y, 14, ROW), Qt::AlignCenter, shut ? "+" : "-");
	    }

	    painter.drawText (
		QRect (indent, y, LABELS - indent - 4, ROW), Qt::AlignVCenter,
		painter.fontMetrics ().elidedText (row.label, Qt::ElideRight, LABELS - indent - 4)
	    );
	}
    }

    TimelineView& m_view;
    std::vector<QString> m_places;
    std::set<QString> m_animated;
    std::map<QString, bool> m_chosen;
    Drag m_drag = Drag::None;
    QPointF m_pressed;
    std::optional<QRectF> m_box;
    std::set<size_t> m_touched;
    std::pair<TimelineView::Selected, std::string> m_handle;
    int m_moved = 0;
    double m_from = 0.0;
    double m_pixels = 4.0;
    double m_middle = 0.0;
    double m_valueScale = 1.0;
    double m_startFrom = 0.0;
    double m_startMiddle = 0.0;
    double m_startValue = 0.0;
    double m_wheeled = 0.0;
    bool m_zoomed = false;
};

TimelineView::TimelineView (QWidget* parent) : QWidget (parent) {
    auto* layout = new QVBoxLayout (this);
    auto* tools = new QHBoxLayout;
    auto* body = new QHBoxLayout;
    const auto button = [this, tools] (const char* text, const char* tip, auto action) {
	auto* made = new QToolButton;

	made->setText (text);
	made->setToolTip (tip);
	made->setMinimumWidth (made->sizeHint ().width ());
	tools->addWidget (made);
	connect (made, &QToolButton::clicked, this, action);

	return made;
    };

    layout->setContentsMargins (0, 0, 0, 0);
    layout->setSpacing (4);
    m_canvas = new TimelineCanvas (*this);
    m_scroll = new QScrollBar (Qt::Vertical);
    m_playhead = new QSpinBox;
    m_keyFrame = new QSpinBox;
    m_keyValue = new QDoubleSpinBox;
    m_keyValue->setRange (-1e9, 1e9);
    m_keyValue->setDecimals (4);
    m_keyValue->setObjectName ("keyValue");
    m_in = new QComboBox;
    m_out = new QComboBox;

    for (auto* box : { m_in, m_out }) {
	box->addItems ({ "Smooth", "Linear", "Step" });
    }

    m_in->setToolTip ("Incoming interpolation");
    m_out->setToolTip ("Outgoing interpolation");
    m_play = button ("Play", "Play in the preview (Space)", [this] { setPlaying (!playing ()); });
    m_autoKey = button ("Auto Key", "A changed value becomes a keyframe where the playhead is (A)", [] { });
    m_autoKey->setCheckable (true);
    m_play->setVisible (false);
    m_autoKey->setVisible (false);
    m_curves = button ("Curves", "Curve Editor", [this] { showCurves (!m_canvas->curves); });
    m_curves->setCheckable (true);
    button ("+ Key", "Add Keyframe (K)", [this] { insertKeys (); });
    m_remove = button ("- Key", "Remove Keyframe (Del)", [this] { removeSelected (); });
    button ("Fit", "Reset zoom", [this] { m_canvas->resetView (); });
    tools->addWidget (new QLabel ("Frame"));
    tools->addWidget (m_playhead);
    tools->addStretch (1);
    tools->addWidget (new QLabel ("Key"));
    tools->addWidget (m_keyFrame);
    tools->addWidget (m_keyValue);
    tools->addWidget (m_in);
    tools->addWidget (m_out);
    body->setSpacing (0);
    body->addWidget (m_canvas, 1);
    body->addWidget (m_scroll);
    layout->addLayout (tools);
    layout->addLayout (body, 1);

    connect (m_scroll, &QScrollBar::valueChanged, this, [this] (int value) {
	m_canvas->scroll = value;
	m_canvas->update ();
    });
    connect (m_playhead, &QSpinBox::valueChanged, this, [this] (int value) {
	if (!m_filling) {
	    setFrame (value);
	}
    });
    connect (m_keyFrame, &QSpinBox::editingFinished, this, [this] {
	if (m_selected.empty () || m_filling) {
	    return;
	}

	if (!moveSelected (m_keyFrame->value () - m_selected.begin ()->key.frame)) {
	    refresh ();
	}
    });
    connect (m_keyValue, &QDoubleSpinBox::editingFinished, this, [this] {
	std::set<size_t> changed;

	// it only lost the focus: several selected keys keep their own values
	if (m_keyValue->value () == m_shownValue) {
	    return;
	}

	for (const auto& selected : m_selected) {
	    auto& track = m_tracks[selected.track];
	    json* key = m_filling || track.readOnly ? nullptr : Edit::findKey (track.animation, selected.key);

	    if (key != nullptr && std::abs ((*key)["value"].get<double> () - m_keyValue->value ()) > 1e-4) {
		(*key)["value"] = m_keyValue->value ();
		changed.insert (selected.track);
	    }
	}

	for (const size_t track : changed) {
	    Edit::tidy (m_tracks[track].animation, m_clock);
	}

	announce (changed);
    });
    connect (m_in, &QComboBox::activated, this, [this] (int kind) {
	setInterpolation (true, static_cast<Edit::Interpolation> (kind));
    });
    connect (m_out, &QComboBox::activated, this, [this] (int kind) {
	setInterpolation (false, static_cast<Edit::Interpolation> (kind));
    });
    refresh ();
}

bool TimelineView::dragging () const { return m_canvas->dragging (); }

void TimelineView::dropDrag () { m_canvas->dropDrag (); }

std::optional<size_t> TimelineView::rowOf (size_t place, const QString& id) const {
    if (place < m_tracks.size () && m_tracks[place].id == id) {
	return place;
    }

    const auto found = id.isEmpty () ? m_tracks.end () : std::ranges::find (m_tracks, id, &Track::id);

    return found != m_tracks.end () ? std::optional<size_t> (found - m_tracks.begin ()) : std::nullopt;
}

void TimelineView::setTracks (std::vector<Track> tracks) {
    const std::vector<Track> before = std::exchange (m_tracks, std::move (tracks));
    std::set<Selected> kept;

    for (const auto& selected : m_selected) {
	if (const auto row = rowOf (selected.track, before[selected.track].id)) {
	    kept.insert ({ *row, selected.key });
	}
    }

    m_selected = std::move (kept);

    for (Track& track : m_tracks) {
	Edit::tidy (track.animation, m_clock);
    }

    dropMissing ();
    refresh ();
    m_canvas->fitUnlessZoomed ();
}

void TimelineView::setClock (const Edit::Clock& clock) {
    m_clock = clock;
    m_frame = std::min (m_frame, clock.lastFrame ());

    for (Track& track : m_tracks) {
	Edit::tidy (track.animation, m_clock);
    }

    dropMissing ();
    m_canvas->resetView ();
    refresh ();
}

void TimelineView::setFrame (int frame) {
    const int before = m_frame;

    setPlaying (false);
    m_frame = std::clamp (frame, 0, m_clock.lastFrame ());
    refresh (false);

    if (m_frame != before) {
	emit frameChanged (m_frame);
    }
}

void TimelineView::setPlayable (const std::string& mode) {
    m_mode = mode;

    if (m_player != nullptr) {
	return;
    }

    m_player = new QTimer (this);
    m_player->setInterval (33);
    m_play->setVisible (true);
    m_autoKey->setVisible (true);
    connect (m_player, &QTimer::timeout, this, [this] {
	const double seconds = m_from + static_cast<double> (m_since.elapsed ()) / 1000.0;

	m_frame = std::min (frameAfter (seconds, m_clock, m_mode), m_clock.lastFrame ());
	refresh (false);

	if (m_mode == "single" && seconds * m_clock.fps >= m_clock.length) {
	    setPlaying (false);
	}
    });
}

void TimelineView::setPlaying (bool on) {
    if (m_player == nullptr || on == playing ()) {
	return;
    }

    if (on) {
	if (m_mode == "single" && m_frame >= m_clock.lastFrame ()) {
	    m_frame = 0;
	}

	m_from = m_frame / m_clock.fps;
	m_since.start ();
	m_player->start ();
    } else {
	m_player->stop ();
    }

    m_play->setText (on ? "Pause" : "Play");
    refresh ();
    emit playingChanged (on);
}

bool TimelineView::autoKey () const { return m_player != nullptr && m_autoKey->isChecked (); }

int TimelineView::frameAfter (double seconds, const Edit::Clock& clock, const std::string& mode) {
    const double length = clock.length;
    double frame = seconds * clock.fps;

    if (mode == "single") {
	frame = std::min (frame, length);
    } else if (mode == "mirror") {
	frame = std::fmod (frame, length * 2.0);
	frame = frame > length ? length * 2.0 - frame : frame;
    } else {
	frame = std::fmod (frame, length);
    }

    return static_cast<int> (frame);
}

void TimelineView::select (std::set<Selected> keys) {
    m_selected = std::move (keys);
    dropMissing ();
    refresh ();
}

void TimelineView::showCurves (bool on) {
    m_canvas->curves = on;
    m_canvas->fitValues ();
    refresh ();
}

void TimelineView::setOpenFolders (std::set<QString> ids) {
    if (m_canvas->opened != ids) {
	m_canvas->opened = std::move (ids);
	refresh ();
    }
}

QStringList TimelineView::rowLabels () const {
    QStringList labels;

    for (const auto& row : m_canvas->rows) {
	labels << row.label;
    }

    return labels;
}

void TimelineView::insertKeys (std::optional<size_t> track) {
    std::set<size_t> wanted;

    if (track) {
	wanted.insert (*track);
    } else {
	for (const auto& selected : m_selected) {
	    wanted.insert (selected.track);
	}

	for (size_t i = 0; wanted.empty () && i < m_tracks.size (); i++) {
	    if (!m_keysOptional || (!m_tracks[i].readOnly && Edit::channelsOf (m_tracks[i].animation) > 0)) {
		wanted.insert (i);
	    }
	}
    }

    std::set<size_t> changed;
    std::set<Selected> made;

    for (const size_t index : wanted) {
	Track& target = m_tracks[index];
	const size_t channels = std::max (Edit::channelsOf (target.animation), target.values.size ());

	for (size_t c = 0; !target.readOnly && c < channels; c++) {
	    const double value = Edit::valueAt (
		target.animation, c, m_frame, m_clock, c < target.values.size () ? target.values[c] : 0.0
	    );

	    if (Edit::setKey (target.animation, { c, m_frame }, value, m_clock)) {
		changed.insert (index);
		made.insert ({ index, { c, m_frame } });
	    }
	}
    }

    m_selected = made;
    announce (changed);
}

void TimelineView::removeSelected () {
    std::map<size_t, std::vector<Edit::KeyRef>> keys;
    std::set<size_t> changed;

    for (const auto& selected : m_selected) {
	if (!m_tracks[selected.track].readOnly) {
	    keys[selected.track].push_back (selected.key);
	}
    }

    for (const auto& [track, refs] : keys) {
	const json before = m_tracks[track].animation;

	size_t all = 0;

	for (size_t c = 0; c < Edit::channelsOf (before); c++) {
	    all += before["c" + std::to_string (c)].size ();
	}

	if (m_keysOptional && refs.size () == all) {
	    m_tracks[track].animation = json::object ();
	} else {
	    Edit::removeKeys (m_tracks[track].animation, refs, m_clock);
	}

	if (m_tracks[track].animation != before) {
	    changed.insert (track);
	}
    }

    dropMissing ();
    announce (changed);
}

bool TimelineView::shiftSelected (int delta) {
    std::map<size_t, std::vector<Edit::KeyRef>> keys;

    for (const auto& selected : m_selected) {
	keys[selected.track].push_back (selected.key);
    }

    for (const auto& [track, refs] : keys) {
	if (m_tracks[track].readOnly || !Edit::canMove (m_tracks[track].animation, refs, delta, m_clock)) {
	    return false;
	}
    }

    std::set<Selected> moved;

    for (const auto& [track, refs] : keys) {
	Edit::moveKeys (m_tracks[track].animation, refs, delta, m_clock);

	for (const auto& key : refs) {
	    moved.insert ({ track, { key.channel, key.frame + delta } });
	}
    }

    m_selected = std::move (moved);

    return true;
}

bool TimelineView::moveSelected (int delta) {
    if (delta == 0 || m_selected.empty () || !shiftSelected (delta)) {
	return false;
    }

    std::set<size_t> changed;

    for (const auto& selected : m_selected) {
	changed.insert (selected.track);
    }

    announce (changed);

    return true;
}

void TimelineView::setInterpolation (bool incoming, Edit::Interpolation kind) {
    std::set<size_t> changed;

    for (const auto& selected : m_selected) {
	Track& track = m_tracks[selected.track];

	if (!track.readOnly) {
	    (incoming ? Edit::setIncoming : Edit::setOutgoing) (track.animation, selected.key, kind, m_clock);
	    changed.insert (selected.track);
	}
    }

    announce (changed);
}

void TimelineView::copySelected () {
    m_copied.clear ();

    for (const auto& selected : m_selected) {
	if (const json* key = Edit::findKey (m_tracks[selected.track].animation, selected.key)) {
	    m_copied.push_back (
		{ selected.track, m_tracks[selected.track].id, selected.key.channel, selected.key.frame, *key }
	    );
	}
    }
}

void TimelineView::paste () {
    if (m_copied.empty ()) {
	return;
    }

    const int first = std::ranges::min (m_copied, {}, &Copied::frame).frame;
    std::set<size_t> changed;
    std::set<Selected> made;

    for (const Copied& copied : m_copied) {
	const Edit::KeyRef at { copied.channel, copied.frame - first + m_frame };
	const auto row = rowOf (copied.track, copied.id);

	if (!row || m_tracks[*row].readOnly
	    || !Edit::setKey (m_tracks[*row].animation, at, copied.key["value"].get<double> (), m_clock)) {
	    continue;
	}

	json& key = *Edit::findKey (m_tracks[*row].animation, at);

	key = copied.key;
	key["frame"] = at.frame;
	changed.insert (*row);
	made.insert ({ *row, at });
    }

    for (const size_t track : changed) {
	Edit::tidy (m_tracks[track].animation, m_clock);
    }

    m_selected = made;
    announce (changed);
}

void TimelineView::announce (const std::set<size_t>& tracks) {
    refresh ();

    if (!tracks.empty ()) {
	emit edited (std::vector<int> (tracks.begin (), tracks.end ()));
    }
}

void TimelineView::dropMissing () {
    std::erase_if (m_selected, [this] (const Selected& selected) {
	return selected.track >= m_tracks.size ()
	    || Edit::findKey (m_tracks[selected.track].animation, selected.key) == nullptr;
    });
}

void TimelineView::refresh (bool rows) {
    m_filling = true;

    if (rows) {
	m_canvas->buildRows ();
    }

    m_curves->setChecked (m_canvas->curves);

    const int hidden = RULER + static_cast<int> (m_canvas->rows.size ()) * ROW - m_canvas->height ();

    m_scroll->setRange (0, m_canvas->curves ? 0 : std::max (0, hidden));
    m_scroll->setPageStep (std::max (ROW, m_canvas->height () - RULER));
    m_playhead->setRange (0, m_clock.lastFrame ());
    m_playhead->setValue (m_frame);

    // what is typed for the selected keys stays while the timeline plays
    if (rows) {
	showSelected ();
    }

    m_filling = false;
    m_canvas->update ();
}

void TimelineView::showSelected () {
    m_keyFrame->setRange (0, m_clock.lastFrame ());

    json* key = m_selected.empty ()
	? nullptr
	: Edit::findKey (m_tracks[m_selected.begin ()->track].animation, m_selected.begin ()->key);
    const bool editable = key != nullptr && !m_tracks[m_selected.begin ()->track].readOnly;

    for (QWidget* widget : std::initializer_list<QWidget*> { m_keyFrame, m_keyValue, m_in, m_out, m_remove }) {
	widget->setEnabled (editable);
    }

    if (key != nullptr) {
	m_keyFrame->setValue (m_selected.begin ()->key.frame);
	m_keyValue->setValue ((*key)["value"].get<double> ());
	m_shownValue = m_keyValue->value ();
	m_in->setCurrentIndex (static_cast<int> (Edit::incoming (*key)));
	m_out->setCurrentIndex (WallpaperEngine::Editor::boolField ((*key)["front"], "enabled") ? 0 : 1);
    }
}

// in the main window Delete, Copy and Paste are the layers' too, with the timeline in use they are for its keys
bool TimelineView::event (QEvent* event) {
    if (event->type () == QEvent::ShortcutOverride) {
	const auto* key = static_cast<QKeyEvent*> (event);

	if (key->matches (QKeySequence::Copy) || key->matches (QKeySequence::Paste) || key->key () == Qt::Key_Delete) {
	    event->accept ();

	    return true;
	}
    }

    return QWidget::event (event);
}

void TimelineView::keyPressEvent (QKeyEvent* event) {
    const bool control = event->modifiers () & Qt::ControlModifier;

    if (event->matches (QKeySequence::Copy)) {
	copySelected ();
    } else if (event->matches (QKeySequence::Paste)) {
	paste ();
    } else if (event->key () == Qt::Key_Delete) {
	removeSelected ();
    } else if (event->key () == Qt::Key_K) {
	insertKeys ();
    } else if (event->key () == Qt::Key_Space && m_player != nullptr) {
	setPlaying (!playing ());
    } else if (event->key () == Qt::Key_A && m_player != nullptr) {
	m_autoKey->toggle ();
    } else if (event->key () == Qt::Key_Left || event->key () == Qt::Key_Right) {
	const int way = event->key () == Qt::Key_Left ? -1 : 1;

	if (!control) {
	    setFrame (m_frame + way);

	    return;
	}

	std::optional<int> best;

	for (const Track& track : m_tracks) {
	    eachKey (track, [&] (size_t /*channel*/, const json& /*key*/, int frame) {
		if ((frame - m_frame) * way > 0 && (!best || (*best - frame) * way > 0)) {
		    best = frame;
		}
	    });
	}

	setFrame (best.value_or (m_frame));
    } else {
	QWidget::keyPressEvent (event);
    }
}

void TimelineView::changeEvent (QEvent* event) {
    if (event->type () == QEvent::FontChange) {
	m_canvas->update ();
    }

    QWidget::changeEvent (event);
}
}
