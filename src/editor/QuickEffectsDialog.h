#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <QDialog>

#include "WallpaperEngine/Editor/QuickEffects.h"

class QCheckBox;
class QFormLayout;
class QLineEdit;
class QPushButton;

namespace Editor {
// New > Picture with Quick Effects: the picture, the effects to put on it and the maps some of them need
class QuickEffectsDialog : public QDialog {
    Q_OBJECT

public:
    struct Choice {
	QString picture;
	QString depth;
	QString water;
	std::vector<std::string> effects;
    };

    // `automatic`: maps that are not given are made from the picture
    QuickEffectsDialog (
	const std::vector<WallpaperEngine::Editor::QuickEffects::Effect>& effects, const nlohmann::json& strings,
	bool automatic, QWidget* parent = nullptr
    );

    [[nodiscard]] Choice choice () const;
    void setMaps (const QString& depth, const QString& water);

private:
    QLineEdit* addFileRow (QFormLayout* form, const QString& label, const QString& tip);
    void refresh ();

    std::vector<WallpaperEngine::Editor::QuickEffects::Effect> m_effects;
    std::vector<QCheckBox*> m_boxes;
    QLineEdit* m_picture = nullptr;
    QLineEdit* m_depth = nullptr;
    QLineEdit* m_water = nullptr;
    QPushButton* m_ok = nullptr;
    bool m_automatic = false;
};
}
