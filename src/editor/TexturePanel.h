#pragma once

#include <QPixmap>
#include <QWidget>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/TexturePreview.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

namespace Editor {
// The Properties of a texture picked in the Assets pane (the original's texture properties): its picture, Resolution
// and Resolution in memory, Format (the importer's five names), the advanced settings (clamp, mirror, mipmaps,
// point filter) and the buttons that take the picture out and put a new one in. A change of the format or a setting
// writes the texture again from its own picture.
class TexturePanel : public QWidget {
    Q_OBJECT

public:
    explicit TexturePanel (QWidget* parent = nullptr);

    void setTexture (
	const QString& path, const QPixmap& picture, const WallpaperEngine::Editor::TextureInfo& info,
	const nlohmann::json& strings
    );
    [[nodiscard]] QString path () const { return m_path; }
    // sets what the panel shows, the texture's other settings stay
    void apply (WallpaperEngine::Editor::TextureOptions& options) const;
    void setDuplicateEnabled (bool on);

signals:
    void optionsChanged ();
    void exportRequested ();
    void replaceRequested ();
    void duplicateRequested ();
    void noiseRequested ();
    void variantsRequested ();

private:
    void lockMirrors ();

    QString m_path;
    QPushButton* m_duplicate = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_picture = nullptr;
    QLabel* m_resolution = nullptr;
    QLabel* m_memory = nullptr;
    QComboBox* m_format = nullptr;
    QComboBox* m_clamp = nullptr;
    QCheckBox* m_mirrorU = nullptr;
    QCheckBox* m_mirrorV = nullptr;
    QCheckBox* m_mipmaps = nullptr;
    QCheckBox* m_point = nullptr;
    bool m_editable = false;
    bool m_filling = false;
};
}
