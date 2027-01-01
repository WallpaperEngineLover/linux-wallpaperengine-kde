#include "ImportImageDialog.h"
#include "EditorHelpers.h"
#include "EditorTheme.h"

#include "WallpaperEngine/Editor/ProjectBuilder.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace Editor {
bool ImportImageDialog::gifTooLarge (int frames, int width, int height) {
    const uint32_t bytes
	= 4u * static_cast<uint32_t> (frames) * static_cast<uint32_t> (width) * static_cast<uint32_t> (height);

    return bytes > 0x10000000u;
}

bool ImportImageDialog::gifFileTooLarge (const QString& path) {
    if (!path.endsWith (".gif", Qt::CaseInsensitive)) {
	return false;
    }

    QImageReader reader (path);

    return reader.canRead () && gifTooLarge (reader.imageCount (), reader.size ().width (), reader.size ().height ());
}

bool ImportImageDialog::confirmGifSize (QWidget* parent, const QString& path, bool allowCancel) {
    if (!gifFileTooLarge (path)) {
	return true;
    }

    QMessageBox box (
	QMessageBox::Warning, "GIF Size Warning",
	"The GIF you are trying to import occupies a lot of memory when converted into a more usable format. Wallpaper "
	"Engine can "
	"try to convert it anyway, but the process might fail with an error.<br/><br/>The GIF format is generally "
	"unsuitable for "
	"high resolution images and/or a lot of frames, you should consider using an .mp4 video wallpaper because that "
	"would "
	"perform better.",
	allowCancel ? QMessageBox::Ok | QMessageBox::Cancel : QMessageBox::Ok, parent
    );

    return box.exec () != QMessageBox::Cancel;
}

using WallpaperEngine::Editor::TextureEncoding;

QRect ImportImageDialog::opaqueBounds (const QImage& picture) {
    if (picture.isNull () || !picture.hasAlphaChannel ()) {
	return picture.isNull () ? QRect () : picture.rect ();
    }

    const QImage rgba = picture.convertToFormat (QImage::Format_RGBA8888);
    int left = rgba.width (), top = rgba.height (), right = -1, bottom = -1;

    for (int y = 0; y < rgba.height (); y++) {
	const uchar* line = rgba.constScanLine (y);

	for (int x = 0; x < rgba.width (); x++) {
	    if (line[x * 4 + 3] != 0) {
		left = std::min (left, x);
		right = std::max (right, x);
		top = std::min (top, y);
		bottom = std::max (bottom, y);
	    }
	}
    }

    return right < 0 ? QRect () : QRect (left, top, right - left + 1, bottom - top + 1);
}

int ImportImageDialog::defaultPadding (const QSize& size) {
    return std::min (50, std::max (size.width (), size.height ()) / 3);
}

QRect ImportImageDialog::paddedBounds (const QRect& bounds, int padding, const QSize& size) {
    return bounds.adjusted (-padding, -padding, padding, padding).intersected (QRect (QPoint (), size));
}

bool ImportImageDialog::cropChanged (const std::optional<Previous>& previous, const QRect& fresh, int padding) {
    return previous && (previous->bounds != fresh || previous->padding != padding);
}

ImportImageDialog::ImportImageDialog (
    const QString& file, const QImage& picture, QWidget* parent, const Lookup& lookup
) : QDialog (parent) {
    setWindowTitle ("Import Image " + QFileInfo (file).fileName ());
    setMinimumWidth (480);

    auto* layout = new QVBoxLayout (this);
    auto* form = new QFormLayout;

    layout->addLayout (form);
    m_name = new QLineEdit (QFileInfo (file).completeBaseName ());
    form->addRow ("Material name", m_name);

    m_format = new QComboBox;
    m_format->addItem ("High Quality - Uncompressed (RGBA 8888)", static_cast<int> (TextureEncoding::Rgba8888));
    m_format->addItem ("Good Performance - Minor Compression (DXT5)", static_cast<int> (TextureEncoding::Dxt5));
    m_format->addItem ("High Performance - Medium Compression (DXT1)", static_cast<int> (TextureEncoding::Dxt1));
    m_format->addItem ("High Quality - Uncompressed Dual Channel (RG 88)", static_cast<int> (TextureEncoding::Rg88));
    m_format->addItem ("High Quality - Uncompressed Single Channel (R 8)", static_cast<int> (TextureEncoding::R8));
    form->addRow ("Format", m_format);

    const QRect bounds = opaqueBounds (picture);
    const bool border = !picture.isNull () && !bounds.isNull ()
	&& static_cast<double> (bounds.width ()) * bounds.height ()
	    < static_cast<double> (picture.width ()) * picture.height () * 0.9;

    m_crop = new QCheckBox ("Crop transparent area");
    m_crop->setChecked (border);
    m_pixelArt = new QCheckBox ("Pixel Art Optimization - (Disable Bilinear Filtering)");
    layout->addWidget (formHeading ("Cropping"));
    layout->addWidget (m_crop);

    auto* paddingLine = new QHBoxLayout;

    m_padding = intSpin (0, 4096, defaultPadding (picture.size ()));
    paddingLine->addWidget (new QLabel ("Padding"));
    paddingLine->addWidget (m_padding);
    paddingLine->addStretch (1);
    layout->addLayout (paddingLine);

    m_cropHelp = new QLabel (
	"The transparent area will be cropped and your image will be resized to improve performance.<br/><br/>If you "
	"update your image later, make sure to not shrink or extend the transparent area, since that could cause "
	"issues "
	"with existing effects that you have added."
    );
    m_cropHelp->setWordWrap (true);
    m_cropWarning = new QLabel (
	"It looks like the transparent area of the image changed. If you have any effects on this image already you "
	"might have to fix them if you continue to import this image."
    );
    m_cropWarning->setWordWrap (true);
    m_cropWarning->setStyleSheet ("color: #e5575a;");
    layout->addWidget (m_cropHelp);
    layout->addWidget (m_cropWarning);
    layout->addWidget (formHeading ("More"));
    layout->addWidget (m_pixelArt);

    const auto refresh = [this, picture, lookup] {
	const std::optional<Previous> previous = lookup ? lookup (m_name->text ().trimmed ()) : std::nullopt;
	const bool crop = m_crop->isChecked ();

	m_padding->setVisible (crop);
	m_cropHelp->setVisible (crop);
	m_cropWarning->setVisible (crop && cropChanged (previous, opaqueBounds (picture), m_padding->value ()));
    };

    connect (m_crop, &QCheckBox::toggled, this, refresh);
    connect (m_padding, &QSpinBox::valueChanged, this, refresh);
    const auto applyPrevious = [this, lookup] (const QString& name) {
	if (const auto previous = lookup ? lookup (name.trimmed ()) : std::nullopt) {
	    m_padding->setValue (previous->padding);
	    m_crop->setChecked (previous->crop);
	}
    };

    connect (m_name, &QLineEdit::textChanged, this, [applyPrevious, refresh] (const QString& text) {
	applyPrevious (text);
	refresh ();
    });

    applyPrevious (m_name->text ());
    refresh ();

    auto* normalLine = new QHBoxLayout;
    auto* select = new QPushButton ("Select Normal Map");
    auto* remove = new QPushButton ("Remove Normal Map");

    m_normal = new QLabel;
    remove->setEnabled (false);
    normalLine->addWidget (select);
    normalLine->addWidget (remove);
    normalLine->addWidget (m_normal, 1);
    layout->addLayout (normalLine);
    connect (select, &QPushButton::clicked, this, [this, remove] {
	const QString chosen
	    = QFileDialog::getOpenFileName (this, "Select Normal Map", {}, "Images (*.png *.jpg *.jpeg *.bmp *.tga)");

	if (!chosen.isEmpty ()) {
	    m_normalFile = chosen;
	    m_normal->setText (QFileInfo (chosen).fileName ());
	    remove->setEnabled (true);
	}
    });
    connect (remove, &QPushButton::clicked, this, [this, remove] {
	m_normalFile.clear ();
	m_normal->clear ();
	remove->setEnabled (false);
    });

    auto* buttons = okCancelBox (this);
    const auto named = [buttons] (const QString& name) {
	buttons->button (QDialogButtonBox::Ok)->setEnabled (!name.trimmed ().isEmpty ());
    };

    layout->addWidget (buttons);
    connect (m_name, &QLineEdit::textChanged, this, named);
    named (m_name->text ());
}

ImportImageDialog::Settings ImportImageDialog::settings () const {
    Settings out;

    out.name = m_name->text ().trimmed ();
    out.options = WallpaperEngine::Editor::importedImageOptions ();
    out.options.encoding = static_cast<TextureEncoding> (m_format->currentData ().toInt ());
    out.options.mipmaps = out.options.encoding != TextureEncoding::R8;
    out.options.pointFilter = m_pixelArt->isChecked ();
    out.crop = m_crop->isChecked ();
    out.cropPadding = m_padding->value ();
    out.normalMap = m_normalFile;

    return out;
}

std::optional<ImportImageDialog::Settings>
ImportImageDialog::ask (QWidget* parent, const QString& file, const QImage& picture, const Lookup& lookup) {
    ImportImageDialog dialog (file, picture, parent, lookup);

    if (dialog.exec () != QDialog::Accepted || dialog.settings ().name.isEmpty ()) {
	return std::nullopt;
    }

    return dialog.settings ();
}
}
