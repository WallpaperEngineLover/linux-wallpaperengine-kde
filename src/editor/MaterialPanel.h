#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <string>

#include <QPixmap>
#include <QScrollArea>
#include <QString>

#include <nlohmann/json.hpp>

class QVBoxLayout;

namespace WallpaperEngine::Editor::MaterialSchema {
struct Schema;
}

namespace Editor {
class MaterialPanel : public QScrollArea {
    Q_OBJECT

public:
    explicit MaterialPanel (QWidget* parent = nullptr);

    // `assets` is the Wallpaper Engine assets folder (the shaders are read from it), `locale` its English strings
    // (labels of the annotations)
    void setAssets (const QString& assets, const nlohmann::json& locale);
    void setMaterial (const QString& name, const nlohmann::json& material);
    void setPicture (const QString& texture, const QPixmap& picture) { m_pictures[texture] = picture; }
    void setPictureProvider (std::function<QPixmap (const QString&)> provider) { m_provider = std::move (provider); }
    [[nodiscard]] const nlohmann::json& material () const { return m_material; }

signals:
    void changed (const nlohmann::json& material);
    void browseTextureRequested (int slot, const QString& combo);

private:
    void build ();
    void buildShaderRow (const std::string& shader);
    void buildOptionRows (
	const WallpaperEngine::Editor::MaterialSchema::Schema& schema, const std::map<std::string, int>& values
    );
    void buildTextureRows (
	const WallpaperEngine::Editor::MaterialSchema::Schema& schema, const std::map<std::string, int>& values
    );
    void buildConstantRows (
	const WallpaperEngine::Editor::MaterialSchema::Schema& schema, const std::map<std::string, int>& values,
	const std::filesystem::path& assets, const std::string& shader
    );
    void buildRenderStates ();
    void buildCopyPasteRow ();
    nlohmann::json& pass ();
    static nlohmann::json& copied ();
    void edit (bool rebuild);
    [[nodiscard]] QString text (const std::string& key, const QString& fallback = QString ()) const;
    [[nodiscard]] std::map<std::string, int> comboValues () const;
    void addHeading (const QString& title);

    QVBoxLayout* m_layout = nullptr;
    QWidget* m_content = nullptr;
    QString m_assets;
    QString m_name;
    std::map<QString, QPixmap> m_pictures;
    std::function<QPixmap (const QString&)> m_provider;
    nlohmann::json m_locale = nlohmann::json::object ();
    nlohmann::json m_material = nlohmann::json::object ();
};
}
