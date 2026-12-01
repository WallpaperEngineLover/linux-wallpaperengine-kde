#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QDialog>
#include <QString>

#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;

namespace Editor {
// The original's "Import Model <file>" window (2.8.42, read on the Windows VM): the model's materials down the left (a
// material that has a picture shows the picture's file name and a preview; Select Texture, Select Normal Map and Remove
// Normal Map) and the texture settings on the right: the format list, Pixel Art Optimization (no bilinear filtering),
// No mip maps and Clamp UVs.
class ImportModelDialog : public QDialog {
    Q_OBJECT

public:
    struct Material {
	std::string name;
	QString picture;
    };

    struct Result {
	WallpaperEngine::Editor::TextureOptions options;
	std::map<std::string, std::pair<QString, QString>> picks;
    };

    ImportModelDialog (const QString& file, const std::vector<Material>& materials, QWidget* parent = nullptr);

    [[nodiscard]] Result result () const;
    [[nodiscard]] WallpaperEngine::Editor::TextureOptions options () const { return result ().options; }

    void pickTexture (size_t material, const QString& file);
    void pickNormalMap (size_t material, const QString& file);

    static std::optional<Result> ask (QWidget* parent, const QString& file, const std::vector<Material>& materials);

private:
    struct Row;

    void refresh (size_t material);

    std::vector<Material> m_materials;
    std::vector<QString> m_texture;
    std::vector<QString> m_normal;
    std::vector<Row*> m_rows;
    QComboBox* m_format = nullptr;
    QCheckBox* m_pixelArt = nullptr;
    QCheckBox* m_noMip = nullptr;
    QCheckBox* m_clamp = nullptr;
};
}
