#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QDialog>
#include <QString>

#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QDoubleSpinBox;
class QLayout;

namespace Editor {
struct ImportModelOffer {
    bool vertexColors = false;
    bool vertexAlpha = false;
    // a 3D scene has Auto scale and Place in view
    bool placement = false;
};

// The original's "Import Model <file>" window (2.9.74 on the Windows VM): the layer settings (Auto scale, Place in view
// or an origin, "Import vertex colors" (... "and alpha") for a model that has them), then a row for every material: its
// name or picture file, a preview, Select Texture, Select Normal Map and Remove Normal Map on the left, the settings
// its texture is compiled with on the right
class ImportModelDialog : public QDialog {
    Q_OBJECT

public:
    struct Material {
	std::string name;
	QString picture;
    };

    struct Pick {
	QString texture;
	QString normal;
	WallpaperEngine::Editor::TextureOptions options;
    };

    struct Result {
	std::map<std::string, Pick> picks;
	bool vertexColors = false;
	bool autoScale = true;
	bool placeInView = true;
	std::optional<std::array<float, 3>> origin;
    };

    using Offer = ImportModelOffer;

    ImportModelDialog (
	const QString& file, const std::vector<Material>& materials, const Offer& offer = {}, QWidget* parent = nullptr
    );

    [[nodiscard]] Result result () const;
    [[nodiscard]] WallpaperEngine::Editor::TextureOptions options (size_t material) const;

    void pickTexture (size_t material, const QString& file);
    void pickNormalMap (size_t material, const QString& file);

    static std::optional<Result>
    ask (QWidget* parent, const QString& file, const std::vector<Material>& materials, const Offer& offer = {});

private:
    struct Row;

    void refresh (size_t material);
    QLayout* pictureColumn (size_t material);
    QLayout* settingsColumn (size_t material);

    std::vector<Material> m_materials;
    std::vector<QString> m_texture;
    std::vector<QString> m_normal;
    std::vector<Row*> m_rows;
    std::array<QDoubleSpinBox*, 3> m_origin {};
    QCheckBox* m_vertexColors = nullptr;
    QCheckBox* m_autoScale = nullptr;
    QCheckBox* m_placeInView = nullptr;
};
}
