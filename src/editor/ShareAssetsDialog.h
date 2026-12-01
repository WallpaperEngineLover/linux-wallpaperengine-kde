#pragma once

#include <optional>
#include <vector>

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QVBoxLayout;

namespace Editor {
// The original's "Publish Assets to Workshop" window: what kind of asset (layers or one effect), the layers to take
// (the ones without a parent), whether each can be imported on its own (an asset pack with variants). The alert at the
// top is a button to the wallpaper publishing instead.
class ShareAssetsDialog : public QDialog {
    Q_OBJECT

public:
    struct Layer {
	int id;
	QString label;
	QString kind;
    };

    struct Effect {
	QString name;
	QString path;
    };

    struct Choice {
	QString type;
	std::vector<int> layers;
	QString effect;
	bool variants = false;
	QString title;
	QString description;
	bool wallpaper = false;
    };

    ShareAssetsDialog (
	const std::vector<Layer>& layers, const std::vector<Effect>& effects, const QString& suggestedTitle,
	QWidget* parent = nullptr
    );

    [[nodiscard]] Choice choice () const;

    static std::optional<Choice> ask (
	QWidget* parent, const std::vector<Layer>& layers, const std::vector<Effect>& effects,
	const QString& suggestedTitle
    );

private:
    [[nodiscard]] bool okEnabled () const;
    void update ();

    QComboBox* m_type = nullptr;
    QWidget* m_layersBox = nullptr;
    QWidget* m_effectsBox = nullptr;
    QComboBox* m_effect = nullptr;
    QCheckBox* m_variants = nullptr;
    QLineEdit* m_title = nullptr;
    QPlainTextEdit* m_description = nullptr;
    QPushButton* m_ok = nullptr;
    std::vector<std::pair<int, QCheckBox*>> m_checks;
    bool m_wallpaper = false;
    std::vector<Effect> m_effects;
};
}
