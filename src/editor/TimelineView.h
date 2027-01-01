#pragma once

#include <optional>
#include <set>
#include <vector>

#include <nlohmann/json.hpp>

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "WallpaperEngine/Editor/TimelineEdit.h"

class QComboBox;
class QDoubleSpinBox;
class QScrollBar;
class QSpinBox;
class QToolButton;

namespace Editor {
// The keys of one or more animated properties: the dope sheet (a row per property and channel, a mark per key) or the
// curves, with the buttons for the selected keys above. It works on copies of the animations, `edited` says which ones
// changed
class TimelineView : public QWidget {
    Q_OBJECT

public:
    struct Track {
	QString group;
	QString label;
	nlohmann::json animation;
	std::vector<double> values;
	bool readOnly = false;
	// the groups the track is in from the outside in, `group` alone when there are none
	struct Folder {
	    QString id;
	    QString name;
	};
	std::vector<Folder> folders = {};
	// finds the row again after `setTracks` with other rows; without one it is known by its place
	QString id = {};
    };

    struct Selected {
	size_t track = 0;
	WallpaperEngine::Editor::TimelineEdit::KeyRef key;

	auto operator<=> (const Selected&) const = default;
    };

    explicit TimelineView (QWidget* parent = nullptr);

    void setTracks (std::vector<Track> tracks);
    // a track may have no keys: the first one starts its animation, without the last one it has none again
    void setKeysOptional (bool on) { m_keysOptional = on; }
    // groups that are open although nothing in them is animated
    void setOpenFolders (std::set<QString> ids);
    [[nodiscard]] QStringList rowLabels () const;
    void setClock (const WallpaperEngine::Editor::TimelineEdit::Clock& clock);
    [[nodiscard]] const WallpaperEngine::Editor::TimelineEdit::Clock& clock () const { return m_clock; }
    [[nodiscard]] const std::vector<Track>& tracks () const { return m_tracks; }
    [[nodiscard]] int frame () const { return m_frame; }
    // what is dragged is only here until the button is let go, new tracks would take it away
    [[nodiscard]] bool dragging () const;
    // forgets keys that are being moved, what they are on is gone
    void dropDrag ();
    void setFrame (int frame);
    // the Play and Auto Key buttons, for a timeline the preview can follow. `mode` is the animation's: loop, single or
    // mirror
    void setPlayable (const std::string& mode);
    void setPlaying (bool on);
    [[nodiscard]] bool playing () const { return m_player != nullptr && m_player->isActive (); }
    [[nodiscard]] bool autoKey () const;
    [[nodiscard]] static int
    frameAfter (double seconds, const WallpaperEngine::Editor::TimelineEdit::Clock& clock, const std::string& mode);
    void select (std::set<Selected> keys);
    [[nodiscard]] const std::set<Selected>& selection () const { return m_selected; }
    void showCurves (bool on);

    void insertKeys (std::optional<size_t> track = std::nullopt);
    void removeSelected ();
    bool moveSelected (int delta);
    void setInterpolation (bool incoming, WallpaperEngine::Editor::TimelineEdit::Interpolation kind);
    void copySelected ();
    void paste ();

signals:
    void frameChanged (int frame);
    void playingChanged (bool on);
    void edited (const std::vector<int>& tracks);
    void trackMenuRequested (int track, QPoint global);

protected:
    bool event (QEvent* event) override;
    void keyPressEvent (QKeyEvent* event) override;
    void changeEvent (QEvent* event) override;

private:
    friend class TimelineCanvas;

    struct Copied {
	size_t track;
	QString id;
	size_t channel;
	int frame;
	nlohmann::json key;
    };

    void announce (const std::set<size_t>& tracks);
    bool shiftSelected (int delta);
    // `rows`: false when only the frame is another one
    void refresh (bool rows = true);
    void showSelected ();
    void dropMissing ();
    [[nodiscard]] std::optional<size_t> rowOf (size_t place, const QString& id) const;

    class TimelineCanvas* m_canvas = nullptr;
    std::vector<Track> m_tracks;
    WallpaperEngine::Editor::TimelineEdit::Clock m_clock;
    std::set<Selected> m_selected;
    std::vector<Copied> m_copied;
    int m_frame = 0;
    bool m_filling = false;
    bool m_keysOptional = false;
    QSpinBox* m_keyFrame = nullptr;
    QDoubleSpinBox* m_keyValue = nullptr;
    double m_shownValue = 0.0;
    QComboBox* m_in = nullptr;
    QComboBox* m_out = nullptr;
    QToolButton* m_curves = nullptr;
    QToolButton* m_remove = nullptr;
    QSpinBox* m_playhead = nullptr;
    QToolButton* m_play = nullptr;
    QToolButton* m_autoKey = nullptr;
    QTimer* m_player = nullptr;
    QElapsedTimer m_since;
    double m_from = 0.0;
    std::string m_mode = "loop";
    QScrollBar* m_scroll = nullptr;
};
}
