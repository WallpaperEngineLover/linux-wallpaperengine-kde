#pragma once

#include <optional>

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QSize>
#include <QString>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace Editor {
// The page of the original's Welcome window that starts a scene: from a picture (File, Project name, Scheme color, and
// for a picture whose size is no usual screen's the "Resize image" switch with the resolutions that fit its shape) or
// blank (Project name, Resolution width X height).
class NewWallpaperDialog : public QDialog {
    Q_OBJECT

public:
    struct Template {
	QString name;
	QString folder;
    };

    struct Result {
	QString templateFolder;
	bool scene3d = false;
	QString name;
	QSize resolution;
	QColor scheme;
	// a picture is scaled to cover `resolution` instead of making the scene as big as the picture
	bool resizeImage = false;
	bool hasScheme = false;
    };

    NewWallpaperDialog (
	const QString& file, const QString& defaultName, bool resizeByDefault, QWidget* parent = nullptr,
	const QList<Template>& templates = {}
    );

    [[nodiscard]] Result result () const;

    static std::optional<Result> ask (
	QWidget* parent, const QString& file, const QString& defaultName, bool resizeByDefault,
	const QList<Template>& templates = {}
    );

    static QList<Template> listTemplates (const QString& installFolder);

    static QList<QSize> recommendations (QSize picture);
    static bool isUsualResolution (QSize size);
    // the colour that stands out in a picture (the original takes one from the picture's pixels for the scheme colour)
    static QColor dominantColour (const QImage& picture);

private:
    void paintColour ();

    QString m_file;
    QImage m_picture;
    QLineEdit* m_name = nullptr;
    QPushButton* m_colour = nullptr;
    QCheckBox* m_resize = nullptr;
    QComboBox* m_resolutions = nullptr;
    QComboBox* m_templates = nullptr;
    QSpinBox* m_width = nullptr;
    QSpinBox* m_height = nullptr;
    QColor m_scheme;
};
}
