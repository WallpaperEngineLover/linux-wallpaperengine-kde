#include "NewWallpaperDialog.h"
#include "EditorHelpers.h"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/AssetJson.h"

using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace {
    const QSize USUAL[]
	= { { 1280, 720 },  { 1366, 768 },  { 1600, 900 },  { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 },
	    { 1280, 800 },  { 1440, 900 },  { 1680, 1050 }, { 1920, 1200 }, { 2560, 1600 }, { 1024, 768 },
	    { 1280, 1024 }, { 2560, 1080 }, { 3440, 1440 }, { 5120, 1440 }, { 1080, 1920 }, { 1440, 2560 } };
}

bool NewWallpaperDialog::isUsualResolution (QSize size) {
    return std::find (std::begin (USUAL), std::end (USUAL), size) != std::end (USUAL);
}

QList<QSize> NewWallpaperDialog::recommendations (QSize picture) {
    QList<QSize> found;

    if (picture.isEmpty ()) {
	return found;
    }

    const double shape = static_cast<double> (picture.width ()) / picture.height ();

    for (const QSize& size : USUAL) {
	const double other = static_cast<double> (size.width ()) / size.height ();

	if (std::abs (other - shape) / shape < 0.1) {
	    found << size;
	}
    }

    const double area = static_cast<double> (picture.width ()) * picture.height ();

    std::stable_sort (found.begin (), found.end (), [shape, area] (const QSize& a, const QSize& b) {
	const double da = std::round (std::abs (static_cast<double> (a.width ()) / a.height () - shape) * 1000.0);
	const double db = std::round (std::abs (static_cast<double> (b.width ()) / b.height () - shape) * 1000.0);

	if (da != db) {
	    return da < db;
	}

	return std::abs (static_cast<double> (a.width ()) * a.height () - area)
	    < std::abs (static_cast<double> (b.width ()) * b.height () - area);
    });

    return found;
}

QColor NewWallpaperDialog::dominantColour (const QImage& picture) {
    if (picture.isNull ()) {
	return QColor (0, 0, 0);
    }

    const QImage small = picture.scaled (24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
			     .convertToFormat (QImage::Format_RGB32);
    double best = -1.0;
    QColor colour (0, 0, 0);

    for (int y = 0; y < small.height (); y++) {
	for (int x = 0; x < small.width (); x++) {
	    const QColor pixel = small.pixelColor (x, y);
	    const double score = pixel.hsvSaturationF () * pixel.valueF ();

	    if (score > best) {
		best = score;
		colour = pixel;
	    }
	}
    }

    return colour;
}

namespace {
    // the data of the 3D Scene entry of the template list (a folder path can never be this)
    const QString SCENE_3D = QStringLiteral ("scene3d:");
}

NewWallpaperDialog::NewWallpaperDialog (
    const QString& file, const QString& defaultName, bool resizeByDefault, QWidget* parent,
    const QList<Template>& templates
) : QDialog (parent), m_file (file) {
    const bool fromPicture = !file.isEmpty ();

    setWindowTitle (fromPicture ? "New Scene Wallpaper" : "New Wallpaper from Template");
    setMinimumWidth (520);

    auto* layout = new QVBoxLayout (this);
    auto* form = new QFormLayout;

    layout->addLayout (form);
    m_name = new QLineEdit (defaultName);

    if (fromPicture) {
	m_picture = importedPicture (file);
	m_scheme = dominantColour (m_picture);

	auto* source = new QLabel (QFileInfo (file).fileName ());

	source->setToolTip (file);
	form->addRow ("Image", source);
	form->addRow ("Project name", m_name);

	const QList<QSize> fits = recommendations (m_picture.size ());
	const bool portrait = m_picture.height () > m_picture.width ();
	const bool unusual = !m_picture.isNull () && !isUsualResolution (m_picture.size ());

	m_resize = new QCheckBox ("Resize to");
	m_resize->setChecked (unusual && resizeByDefault);
	m_resolutions = new QComboBox;

	for (int i = 0; i < fits.size (); i++) {
	    m_resolutions->addItem (
		QString ("%1 x %2%3")
		    .arg (fits[i].width ())
		    .arg (fits[i].height ())
		    .arg (i == 0 ? " (recommended)" : ""),
		fits[i]
	    );
	}

	if (fits.isEmpty ()) {
	    m_resolutions->addItem (
		QString ("%1 x %2").arg (m_picture.width ()).arg (m_picture.height ()), m_picture.size ()
	    );
	}

	auto* sizeLine = new QHBoxLayout;
	auto* size = new QWidget;

	sizeLine->setContentsMargins (0, 0, 0, 0);
	sizeLine->addWidget (m_resize);
	sizeLine->addWidget (m_resolutions, 1);
	size->setLayout (sizeLine);
	form->addRow ("Size", size);

	if (unusual) {
	    auto* hint = new QLabel (
		portrait ? QString (
			       "Your image is a portrait image with a resolution of %1 x %2 pixels. Unless you have a "
			       "portrait monitor, a lot of the image will be cut off."
			   )
			       .arg (m_picture.width ())
			       .arg (m_picture.height ())
			 : QString (
			       "Your image has a resolution of %1 x %2 pixels which is not a common display "
			       "resolution. It's recommended to let the editor resize it for you."
			   )
			       .arg (m_picture.width ())
			       .arg (m_picture.height ())
	    );

	    hint->setWordWrap (true);
	    form->addRow ("", hint);
	}

	m_colour = new QPushButton;
	form->addRow ("Scheme color", m_colour);
	paintColour ();
	connect (m_colour, &QPushButton::clicked, this, [this] {
	    const QColor picked = QColorDialog::getColor (m_scheme, this, "Scheme color");

	    if (picked.isValid ()) {
		m_scheme = picked;
		paintColour ();
	    }
	});

	m_resolutions->setEnabled (m_resize->isChecked ());
	connect (m_resize, &QCheckBox::toggled, m_resolutions, &QWidget::setEnabled);
    } else {
	form->addRow ("Project name", m_name);

	// the original's template list: 2D Scene (with a resolution), 3D Scene, then the install's templates
	m_templates = new QComboBox;
	m_templates->addItem ("2D Scene", QString ());
	m_templates->addItem ("3D Scene", SCENE_3D);

	for (const Template& entry : templates) {
	    m_templates->addItem (entry.name, entry.folder);
	}

	form->addRow ("Template", m_templates);

	m_width = intSpin (16, 16384, 1920);
	m_height = intSpin (16, 16384, 1080);

	auto* line = new QHBoxLayout;
	auto* resolution = new QWidget;

	line->setContentsMargins (0, 0, 0, 0);
	line->addWidget (m_width);
	line->addWidget (new QLabel ("X"));
	line->addWidget (m_height);
	resolution->setLayout (line);
	form->addRow ("Resolution", resolution);
	connect (m_templates, &QComboBox::currentIndexChanged, this, [this, form, resolution] {
	    form->setRowVisible (resolution, m_templates->currentData ().toString ().isEmpty ());
	});
    }

    auto* buttons = okCancelBox (this);
    // a picture nobody can read would leave an empty wallpaper in place of the open one
    const bool readable = !fromPicture || !m_picture.isNull ();
    const auto named = [buttons, readable] (const QString& name) {
	buttons->button (QDialogButtonBox::Ok)->setEnabled (readable && !name.trimmed ().isEmpty ());
    };

    if (!readable) {
	form->addRow ("", new QLabel ("This picture could not be read."));
    }

    layout->addWidget (buttons);
    connect (m_name, &QLineEdit::textChanged, this, named);
    named (m_name->text ());
}

void NewWallpaperDialog::paintColour () {
    m_colour->setText (m_scheme.name ());
    m_colour->setStyleSheet (
	QString ("QPushButton { background-color: %1; color: %2; border: 1px solid #2e323b; padding: 4px 12px; }")
	    .arg (m_scheme.name (), m_scheme.lightnessF () > 0.5 ? "#000" : "#fff")
    );
}

NewWallpaperDialog::Result NewWallpaperDialog::result () const {
    Result out;

    out.name = m_name->text ().trimmed ();

    if (m_file.isEmpty ()) {
	out.resolution = QSize (m_width->value (), m_height->value ());
	out.templateFolder = m_templates != nullptr ? m_templates->currentData ().toString () : QString ();
	out.scene3d = out.templateFolder == SCENE_3D;

	if (out.scene3d) {
	    out.templateFolder.clear ();
	}

	return out;
    }

    out.hasScheme = true;
    out.scheme = m_scheme;
    out.resizeImage = m_resize->isChecked () && m_resolutions->currentData ().toSize ().isValid ();
    out.resolution = out.resizeImage ? m_resolutions->currentData ().toSize ()
				     : QSize (std::max (m_picture.width (), 64), std::max (m_picture.height (), 64));

    return out;
}

QList<NewWallpaperDialog::Template> NewWallpaperDialog::listTemplates (const QString& installFolder) {
    QList<Template> found;
    const QDir templates (QDir (installFolder).filePath ("projects/templates"));

    for (const QFileInfo& entry : templates.entryInfoList (QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
	QFile description (entry.filePath () + "/template.json");

	if (!QFileInfo::exists (entry.filePath () + "/scene.json") || !description.open (QIODevice::ReadOnly)) {
	    continue;
	}

	const auto json = nlohmann::json::parse (description.readAll ().toStdString (), nullptr, false, true);

	if (stringField (json, "type") == "scene2d") {
	    found.push_back (
		{ QString::fromStdString (stringField (json, "name", entry.fileName ().toStdString ())),
		  entry.filePath () }
	    );
	}
    }

    return found;
}

std::optional<NewWallpaperDialog::Result> NewWallpaperDialog::ask (
    QWidget* parent, const QString& file, const QString& defaultName, bool resizeByDefault,
    const QList<Template>& templates
) {
    NewWallpaperDialog dialog (file, defaultName, resizeByDefault, parent, templates);

    if (dialog.exec () != QDialog::Accepted || dialog.result ().name.isEmpty ()) {
	return std::nullopt;
    }

    return dialog.result ();
}
}
