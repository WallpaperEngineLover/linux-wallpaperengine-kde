#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <QPointF>
#include <QWidget>

#include "WallpaperEngine/Editor/GraphRoute.h"

class QPainter;
class QPainterPath;

namespace Editor {
// The graph of one state machine: a box per state with two handles, requests above and completions below, and a curve
// per transition and source state
class StateMachineCanvas : public QWidget {
    Q_OBJECT

public:
    explicit StateMachineCanvas (QWidget* parent = nullptr);

    // `nodes` are the original's layout entries {state, x, y}; a state without one is placed in rows of four
    void setMachine (
	const nlohmann::json& machine, const nlohmann::json& nodes, const std::map<std::string, QString>& sources
    );
    void setSelected (int state, int transition);
    void setLive (const std::string& state);
    using Marks = WallpaperEngine::Editor::GraphScope;
    void setRoute (Marks route);
    void setWalked (Marks walked);
    void setPending (const std::string& transition);
    void focusState (const std::string& state);
    void focusTarget (const std::string& target);
    [[nodiscard]] const std::optional<Marks>& scope () const { return m_scope; }
    void arrange ();
    void fit ();

    [[nodiscard]] nlohmann::json nodes () const;
    [[nodiscard]] QPointF position (const std::string& state) const;
    [[nodiscard]] QPointF handle (int state, bool completion) const;
    [[nodiscard]] QPointF middle (int state) const;

signals:
    void statePicked (int index);
    void transitionPicked (int index);
    void connected (int from, int to, bool completion);
    void layoutChanged ();

protected:
    void paintEvent (QPaintEvent* event) override;
    void mousePressEvent (QMouseEvent* event) override;
    void mouseMoveEvent (QMouseEvent* event) override;
    void mouseReleaseEvent (QMouseEvent* event) override;
    void mouseDoubleClickEvent (QMouseEvent* event) override;
    void wheelEvent (QWheelEvent* event) override;
    void showEvent (QShowEvent* event) override;

private:
    struct State {
	std::string id;
	QString name;
	QString source;
	QPointF at;
	bool loops = false;
    };

    struct Edge {
	int transition = 0;
	int from = 0;
	int to = 0;
	bool completion = false;
	QString label;
	std::string id;
    };

    [[nodiscard]] QPointF toGraph (QPointF widget) const { return (widget - m_pan) / m_zoom; }
    [[nodiscard]] int indexOf (const std::string& id) const;
    [[nodiscard]] int stateAt (QPointF graph) const;
    [[nodiscard]] std::optional<std::pair<int, bool>> handleAt (QPointF graph) const;
    [[nodiscard]] int edgeAt (QPointF graph) const;
    [[nodiscard]] QPainterPath pathOf (const Edge& edge) const;
    [[nodiscard]] bool muted (int state) const;
    [[nodiscard]] QColor colourOf (const Edge& edge) const;
    void toggleFocus (const std::string& kind, const std::string& id);
    void paintEdge (QPainter& painter, const Edge& edge) const;
    void paintState (QPainter& painter, int index) const;

    std::vector<State> m_states;
    std::vector<Edge> m_edges;
    std::string m_machine;
    std::string m_live;
    int m_state = -1;
    int m_transition = -1;
    nlohmann::json m_graph;
    std::pair<std::string, std::string> m_focus;
    std::optional<Marks> m_scope;
    Marks m_route;
    Marks m_walked;
    std::string m_pending;
    bool m_fitted = false;
    double m_zoom = 1.0;
    QPointF m_pan;
    QPointF m_from;
    QPointF m_pointer;
    int m_dragged = -1;
    bool m_moved = false;
    bool m_panning = false;
    std::optional<std::pair<int, bool>> m_connecting;
};
}
