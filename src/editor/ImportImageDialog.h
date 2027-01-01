#pragma once

#include <functional>
#include <optional>

#include <QDialog>
#include <QImage>
#include <QRect>
#include <QString>

#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace Editor {
// The original's "Import Image <file>" window: the Material name, the texture format (the importer's five), Crop
// transparent area (the transparent border is cut off and the layer keeps its place) and Pixel Art Optimization (no
// bilinear filtering).
class ImportImageDialog : public QDialog {
    Q_OBJECT

public:
    struct Settings {
	QString name;
	WallpaperEngine::Editor::TextureOptions options;
	bool crop = false;
	int cropPadding = 0;
	QString normalMap;
    };

    struct Previous {
	QRect bounds;
	int padding = 0;
	bool crop = true;
	// a texture scaled to a size when it was made keeps that size
	std::optional<std::pair<int, int>> cover;
    };
    using Lookup = std::function<std::optional<Previous> (const QString& name)>;

    ImportImageDialog (
	const QString& file, const QImage& picture, QWidget* parent = nullptr, const Lookup& lookup = {}
    );

    [[nodiscard]] Settings settings () const;

    static std::optional<Settings>
    ask (QWidget* parent, const QString& file, const QImage& picture, const Lookup& lookup = {});

    static int defaultPadding (const QSize& size);
    // the opaque bounds grown by the padding and cut to the picture
    static QRect paddedBounds (const QRect& bounds, int padding, const QSize& size);
    static bool cropChanged (const std::optional<Previous>& previous, const QRect& fresh, int padding);

    // the original's `checkBadGIF`: a GIF whose frames take more than 256 MiB as RGBA (4 * frames *
    // width * height, counted as a 32 bit number like the original does, so a huge one wraps) is warned about before it
    // is imported
    static bool gifTooLarge (int frames, int width, int height);
    static bool gifFileTooLarge (const QString& path);
    static bool confirmGifSize (QWidget* parent, const QString& path, bool allowCancel);

    static QRect opaqueBounds (const QImage& picture);

private:
    QLineEdit* m_name = nullptr;
    QComboBox* m_format = nullptr;
    QCheckBox* m_crop = nullptr;
    QSpinBox* m_padding = nullptr;
    QLabel* m_cropHelp = nullptr;
    QLabel* m_cropWarning = nullptr;
    QCheckBox* m_pixelArt = nullptr;
    QLabel* m_normal = nullptr;
    QString m_normalFile;
};
}
