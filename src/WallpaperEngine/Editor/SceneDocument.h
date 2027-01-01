#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "StyledJsonWriter.h"

#include "SharedBytes.h"

namespace WallpaperEngine::Editor {
// The editor's model of a scene: the scene.json itself, kept as JSON so that nothing a newer or older editor wrote is
// lost, plus an undo stack of edits. Saving writes the text the original editor writes (`StyledJsonWriter`)
class SceneDocument {
public:
    static constexpr int VERSION = 5;

    // the project a "new 2D wallpaper" starts with (clear colour 0.7, ambient and skylight
    // 0.3, bloom 2.0 / 0.65, fov 90, the chosen resolution as orthogonal projection)
    static SceneDocument blank2D (int width, int height);
    // the "3D Scene" template (2.8.42 editor, Windows VM 2026-11-27: a fresh one is eight `general` keys, no objects,
    // no camera; this has the keys a first save writes: the editor's default camera at (2, 2, 2) looking at the origin,
    // a perspective projection
    // (`orthogonalprojection` null) with fov 50, near 0.1, far 10000)
    static SceneDocument blank3D ();
    static SceneDocument parse (const std::string& text);

    // the file's text; without a style the one the document was read in (old editor builds wrote doubles with 17
    // digits, new ones the shortest form that reads back), so opening and saving a scene changes nothing but what was
    // edited
    [[nodiscard]] std::string text (std::optional<DoubleStyle> doubles = std::nullopt) const;
    [[nodiscard]] DoubleStyle doubleStyle () const { return m_doubleStyle; }
    [[nodiscard]] const nlohmann::json& root () const { return m_root; }
    // the `general.lightconfig` the editor writes for these objects (see the .cpp); `text ()` applies it once a light
    // was added, removed or changed
    static nlohmann::json lightConfig (const nlohmann::json& objects);

    [[nodiscard]] size_t objectCount () const;
    [[nodiscard]] const nlohmann::json* object (int id) const;
    // the next free id: ids are shared by objects, effects and their passes
    [[nodiscard]] int nextId () const;

    int addObject (nlohmann::json object);
    void removeObject (int id);
    // puts the object at another place of the list (drawing order); `index` counts in the list without the object, past
    // the end = last
    void moveObject (int id, size_t index);
    // appends an effect to an object's `effects` (undoable); the effect and its passes get ids that nothing else in the
    // scene uses. Returns the effect's id
    int addEffect (int objectId, nlohmann::json effect);
    void removeEffect (int objectId, int effectId);
    void setProperty (int id, const std::string& key, nlohmann::json value);
    // the plain value of a property, its animation stays; false for one that a script or a user property sets
    bool setValue (int id, const std::string& key, nlohmann::json value);
    void eraseProperty (int id, const std::string& key);
    // a set of copies hangs together like the layers it was made from: the paths they follow and the layers their
    // particles use are the copies (`copies`: old id -> new id), everything outside of the set stays. `foreign`: they
    // come from another scene, the layers whose pictures they show are the copies as well and what is not among them
    // is nothing here
    void linkCopies (const std::map<int, int>& copies, bool foreign = false);
    // scene wide values: the `general` and `camera` objects (undoable like the rest)
    void setGeneral (const std::string& key, nlohmann::json value);
    void setCamera (const std::string& key, nlohmann::json value);
    void setRoot (const std::string& key, nlohmann::json value);

    // a change of one of the project's files (a material, a texture, a particle or camera path file): undone and redone
    // with the scene's own edits; the document does not hold the bytes, it hands them to the sink (`setFileSink`: path,
    // bytes or nothing for a file that was not there). `merge` joins the edit to the one before when that was a change
    // of the same file (a slider being dragged is one step)
    using FileBytes = std::optional<SharedBytes>;
    void setFileSink (std::function<void (const std::string&, const FileBytes&)> sink) {
	m_fileSink = std::move (sink);
    }
    void recordFile (const std::string& path, FileBytes before, FileBytes after, bool merge = false);
    // a change of a value of the project's own project.json (the user property definitions): the same way, the sink
    // gets the key, the value to hold now and the one on the other side of the step
    using ProjectSink
	= std::function<void (const std::string& key, const nlohmann::json& value, const nlohmann::json& from)>;
    void setProjectSink (ProjectSink sink) { m_projectSink = std::move (sink); }
    void recordProjectValue (const std::string& key, nlohmann::json before, nlohmann::json after);
    // makes the edit just recorded part of the one before it: one Undo takes both back (a layer and the files that came
    // with it)
    void joinLast ();
    void joinSince (size_t depth);
    [[nodiscard]] size_t undoDepth () const { return m_undo.size (); }
    [[nodiscard]] bool canUndo () const { return !m_undo.empty (); }
    [[nodiscard]] bool canRedo () const { return !m_redo.empty (); }
    void undo ();
    void redo ();
    // takes back what was recorded since `depth` for good: Redo does not bring it again
    void rollBackTo (size_t depth);
    [[nodiscard]] bool modified () const { return m_undo.size () != m_savedDepth || m_savedLost; }
    void markSaved ();
    // a copy to write out: no undo steps with the bytes of their files, and no sinks
    [[nodiscard]] SceneDocument withoutHistory () const;

private:
    enum class Kind { Insert, Remove, Set, Move, SetSection, File, ProjectValue };

    struct Edit {
	Kind kind = Kind::Insert;
	size_t index = 0;
	bool joined = false;
	bool lights = false;
	// Move: where the object goes (index is where it was)
	size_t to = 0;
	int id = 0;
	std::string key;
	// SetSection: the top level object the key is in
	std::string section;
	bool madeSection = false;
	// Insert / Remove: the object, Set: the value before (and after in `after`); missing = the key was absent
	std::optional<nlohmann::json> before;
	std::optional<nlohmann::json> after;
	// File: the bytes before and after
	FileBytes beforeBytes;
	FileBytes afterBytes;
    };

    nlohmann::json* find (int id);
    void apply (const Edit& edit, bool forward);
    void record (Edit edit);
    void setSection (const std::string& section, const std::string& key, std::optional<nlohmann::json> value);
    static void assignIds (nlohmann::json& object, int& next);

    nlohmann::json m_root;
    mutable std::unordered_map<int, size_t> m_places;
    // the edits of lights that are not undone
    size_t m_lightEdits = 0;
    DoubleStyle m_doubleStyle = DoubleStyle::Shortest;
    std::function<void (const std::string&, const FileBytes&)> m_fileSink;
    ProjectSink m_projectSink;
    std::vector<Edit> m_undo;
    std::vector<Edit> m_redo;
    size_t m_savedDepth = 0;
    bool m_savedLost = false;
};

// everything recorded while it lives is one step: one Undo takes it back. The document has to outlive it
class UndoStep {
public:
    explicit UndoStep (SceneDocument& scene) : m_scene (scene), m_depth (scene.undoDepth ()) { }
    ~UndoStep () { m_scene.joinSince (m_depth + 1); }

    UndoStep (const UndoStep&) = delete;
    UndoStep& operator= (const UndoStep&) = delete;

    [[nodiscard]] size_t depth () const { return m_depth; }

private:
    SceneDocument& m_scene;
    size_t m_depth;
};
}
