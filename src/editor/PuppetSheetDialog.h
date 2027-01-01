#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <QDialog>
#include <QString>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/AiSeparation.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ForegroundSeparation.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace Editor {
// Image Editing > Character Sheet Creation (the original's "Puppet Sheet Creation"): a hierarchy of limbs (Body at the
// root, Add Limb under the selected one), each cut out of its source with the Foreground Separation window. A limb's
// source is the picture before it in its parent's list (what is left of it), the first one's the parent's own
// foreground; what the parent keeps after all its limbs are cut is the last limb's remainder. The answer is the
// pictures that go into the sheet, in the order the original collects them, at full size (the packer cuts them).
// WE 2.9: every limb but the body gets a pivot (Set Pivot, a click on the picture) where its bone turns, and a
// background limb is drawn behind its parent
class PuppetSheetDialog : public QDialog {
    Q_OBJECT

public:
    explicit PuppetSheetDialog (
	const WallpaperEngine::Editor::TextureImage& image, QWidget* parent = nullptr, QString assets = {}
    );

    // the pictures to pack, ids `sheet_body` and `limb_<n>`, each with its limb's pivot
    [[nodiscard]] std::vector<WallpaperEngine::Editor::SheetSource> sources () const;
    [[nodiscard]] std::vector<WallpaperEngine::Editor::SheetLimb> limbs () const;
    [[nodiscard]] QStringList withoutPivot () const;

    // where a limb turns, in the picture's uv (rows from the top)
    void setPivot (int index, std::array<float, 2> uv);
    void setBackground (int index, bool behind);
    void setSmoothJointWeights (int index, bool smooth);

    [[nodiscard]] const WallpaperEngine::Editor::AiSeparationSettings& separationSettings () const {
	return m_settings;
    }
    void setSeparationSettings (const WallpaperEngine::Editor::AiSeparationSettings& settings) {
	m_settings = settings;
    }

    // what an update of the sheet needs again: every limb with the mask it was cut with (the body: empty), the
    // separation's state (WE's limb "state": prompts and edit mode) and its underlap amount. Ids stay with their limbs
    // (`limb_<n>`, n from nextLimbId)
    struct SavedLimb {
	WallpaperEngine::Editor::SheetLimb limb;
	WallpaperEngine::Editor::SeparationMask cut;
	nlohmann::json state = nlohmann::json::object ();
	int underlap = 50;
	// the painted underlap mask (one value per pixel, empty: none)
	std::vector<uint8_t> underlapMask;
	// what was painted to steer the cut (one SeparationMark per pixel)
	std::vector<uint8_t> marks;
    };
    [[nodiscard]] std::vector<SavedLimb> saved () const;
    [[nodiscard]] int nextLimbId () const { return m_nextLimb; }
    // rebuilds the limbs of an earlier sheet, cutting them again in order; a limb without its cut (a sheet of the
    // original's editor) is cut from its prompts. False when one can not be cut
    bool restore (const std::vector<SavedLimb>& limbs, int nextLimbId);

    int addLimb (int parent, const QString& name);
    void removeLimb (int index);
    bool separate (int index, const WallpaperEngine::Editor::SeparationMask& mask);
    bool separate (
	int index, const WallpaperEngine::Editor::SeparationMask& mask,
	const WallpaperEngine::Editor::SheetLayers& layers, const std::vector<uint8_t>& underlapMask = {}
    );
    // per picture id, the depth fill masks of every cut its picture came through (WE's depthFillMasks): white, the
    // alpha says how much was rebuilt
    [[nodiscard]] std::map<std::string, std::vector<WallpaperEngine::Editor::TextureImage>> depthFills () const;
    // what the limb is cut from: a picture of the parent or of the limb before it, nullptr before that is cut
    [[nodiscard]] const WallpaperEngine::Editor::TextureImage* sourceOf (int index) const;
    void forgetNext (int index);
    // the pieces of the sheet in the order of the original's document: every parent with its last limb, then the
    // limbs without limbs (`leaf`) with themselves
    void eachPiece (const std::function<void (int piece, int cut, bool leaf)>& visit) const;
    [[nodiscard]] bool complete () const;

private:
    struct Node {
	QString label;
	int parent = -1;
	int depth = 0;
	bool done = false;
	std::optional<std::array<float, 2>> pivot;
	bool behind = false;
	bool smooth = true;
	std::string id;
	WallpaperEngine::Editor::SeparationMask cut;
	nlohmann::json state = nlohmann::json::object ();
	int underlap = 50;
	std::vector<uint8_t> underlapMask;
	std::vector<uint8_t> marks;
	// the depth fill mask of the cut (one value per pixel, empty: none) and whether it lies on the foreground (a
	// background limb rebuilds the foreground) or on the background
	std::vector<uint8_t> fill;
	bool fillOnForeground = false;
	WallpaperEngine::Editor::TextureImage foreground;
	WallpaperEngine::Editor::TextureImage background;
    };

    [[nodiscard]] std::vector<int> childrenOf (int index) const;
    void forget (int index);
    [[nodiscard]] bool hasModels () const;
    // the limb's pictures from the cut it had, or from its prompts without one
    bool cutAgain (int index);
    void refresh ();
    void updateButtons ();
    void separateSelected ();
    void pickPivot ();
    [[nodiscard]] std::string idOf (int node) const;
    [[nodiscard]] int selected () const;

    std::vector<Node> m_nodes;
    QString m_assets;
    WallpaperEngine::Editor::AiSeparationSettings m_settings { .maskBias = 1, .sheet = true };
    int m_nextLimb = 1;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_separate = nullptr;
    QPushButton* m_pivot = nullptr;
    QCheckBox* m_behind = nullptr;
    QCheckBox* m_smooth = nullptr;
    QPushButton* m_remove = nullptr;
    QPushButton* m_ok = nullptr;
};

// everything a Puppet Sheet Creation finish needs; `update` keeps the layer and its puppet (animations by bone, a
// locked mesh on the old layout)
struct PuppetSheetJob {
    std::vector<WallpaperEngine::Editor::SheetSource> sources;
    std::vector<PuppetSheetDialog::SavedLimb> saved;
    std::map<std::string, std::vector<WallpaperEngine::Editor::TextureImage>> fills;
    int nextLimbId = 1;
    std::optional<WallpaperEngine::Editor::TextureImage> source;
    WallpaperEngine::Editor::AiSeparationSettings settings { .maskBias = 1, .sheet = true };
    bool update = false;
    std::vector<WallpaperEngine::Editor::SheetPlacement> layout;
    int layoutWidth = 0;
    int layoutHeight = 0;
};
}
