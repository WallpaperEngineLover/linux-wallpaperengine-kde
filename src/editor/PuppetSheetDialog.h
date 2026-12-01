#pragma once

#include <optional>
#include <vector>

#include <QDialog>
#include <QString>

#include "WallpaperEngine/Editor/ForegroundSeparation.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace Editor {
// Image Editing > Character Sheet Creation (the original's "Puppet Sheet Creation"): a hierarchy of limbs (Body at the
// root, Add Limb under the selected one), each cut out of its source with the Foreground Separation window. A limb's
// source is the picture before it in its parent's list (what is left of it), the first one's the parent's own
// foreground; what the parent keeps after all its limbs are cut is the last limb's remainder. The answer is the
// pictures that go into the sheet, in the order the original collects them
class PuppetSheetDialog : public QDialog {
    Q_OBJECT

public:
    explicit PuppetSheetDialog (const WallpaperEngine::Editor::TextureImage& image, QWidget* parent = nullptr);

    [[nodiscard]] std::vector<WallpaperEngine::Editor::TextureImage> limbs () const;

    int addLimb (int parent, const QString& name);
    void removeLimb (int index);
    bool separate (int index, const WallpaperEngine::Editor::SeparationMask& mask);
    [[nodiscard]] std::optional<WallpaperEngine::Editor::TextureImage> sourceOf (int index) const;
    [[nodiscard]] bool complete () const;

private:
    struct Node {
	QString label;
	int parent = -1;
	int depth = 0;
	bool done = false;
	WallpaperEngine::Editor::TextureImage foreground;
	WallpaperEngine::Editor::TextureImage background;
    };

    [[nodiscard]] std::vector<int> childrenOf (int index) const;
    void forget (int index);
    void refresh ();
    void updateButtons ();
    void separateSelected ();
    [[nodiscard]] int selected () const;

    std::vector<Node> m_nodes;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_separate = nullptr;
    QPushButton* m_remove = nullptr;
    QPushButton* m_ok = nullptr;
};
}
