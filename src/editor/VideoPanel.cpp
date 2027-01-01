#include "VideoPanel.h"

#include <QColorDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

#include "PropertyEditors.h"

namespace Editor {
namespace {
    std::vector<std::string> splitTags (const QString& text) {
	std::vector<std::string> tags;

	for (const QString& part : text.split (',', Qt::SkipEmptyParts)) {
	    const QString tag = part.trimmed ();

	    if (!tag.isEmpty ()) {
		tags.push_back (tag.toStdString ());
	    }
	}

	return tags;
    }
}

VideoPanel::VideoPanel (QWidget* parent) : QWidget (parent), m_ratings (this) {
    auto* layout = new QVBoxLayout (this);
    auto* form = new QFormLayout;

    m_title = new QLineEdit;
    m_description = new QPlainTextEdit;
    m_description->setFixedHeight (96);
    m_tags = new QLineEdit;
    m_tags->setPlaceholderText ("Anime, Nature, Abstract");
    m_color = new QPushButton;
    m_info = new QLabel;
    m_info->setWordWrap (true);
    m_frame = new QSlider (Qt::Horizontal);
    m_frame->setRange (0, 100);
    m_frame->setValue (10);

    form->addRow ("Title", m_title);
    form->addRow ("Description", m_description);
    form->addRow ("Tags", m_tags);
    form->addRow ("Violence", m_ratings.violence);
    form->addRow ("Sexual content", m_ratings.sexualContent);
    form->addRow ("Content rating", m_ratings.age);
    form->addRow ("Scheme colour", m_color);
    layout->addLayout (form);
    m_kind = new QLabel ("Video");
    layout->addWidget (m_kind);
    layout->addWidget (m_info);

    auto* replace = new QPushButton ("Replace the video...");
    auto* optimize = new QPushButton ("Optimize the video (H.265, size, frame rate, cut)...");
    auto* frameLabel = new QLabel ("Preview picture: frame at");
    auto* use = new QPushButton ("Use this frame as the preview picture");
    auto* choosePreview = new QPushButton ("Choose the preview picture...");
    auto* useLive = new QPushButton ("Use the preview as the preview picture");
    auto* properties = new QPushButton ("User properties...");

    properties->setToolTip (
	"The options the page reads through wallpaperPropertyListener, shown in Wallpaper Engine's property panel"
    );

    for (QWidget* widget :
	 { static_cast<QWidget*> (replace), static_cast<QWidget*> (optimize), static_cast<QWidget*> (frameLabel),
	   static_cast<QWidget*> (m_frame), static_cast<QWidget*> (use) }) {
	m_videoOnly << widget;
    }

    for (QWidget* widget : { static_cast<QWidget*> (useLive), static_cast<QWidget*> (choosePreview) }) {
	m_previewPickers << widget;
	widget->hide ();
    }

    m_properties = properties;
    m_properties->hide ();

    layout->addWidget (replace);
    layout->addWidget (optimize);
    layout->addWidget (frameLabel);
    layout->addWidget (m_frame);
    layout->addWidget (use);
    layout->addWidget (useLive);
    layout->addWidget (choosePreview);
    layout->addWidget (properties);
    layout->addStretch (1);

    connect (useLive, &QPushButton::clicked, this, &VideoPanel::usePreviewRequested);
    connect (choosePreview, &QPushButton::clicked, this, &VideoPanel::choosePreviewRequested);
    connect (properties, &QPushButton::clicked, this, &VideoPanel::propertiesRequested);

    connect (m_title, &QLineEdit::textEdited, this, [this] {
	if (!m_filling) {
	    emit changed ();
	}
    });
    connect (m_description, &QPlainTextEdit::textChanged, this, [this] {
	if (!m_filling) {
	    emit changed ();
	}
    });
    connect (m_tags, &QLineEdit::textEdited, this, [this] {
	if (!m_filling) {
	    emit changed ();
	}
    });

    for (QComboBox* box : { m_ratings.violence, m_ratings.sexualContent, m_ratings.age }) {
	connect (box, &QComboBox::currentIndexChanged, this, [this] {
	    if (!m_filling) {
		emit changed ();
	    }
	});
    }

    connect (m_color, &QPushButton::clicked, this, &VideoPanel::chooseColor);
    connect (m_frame, &QSlider::valueChanged, this, [this] (int value) {
	emit previewFractionChanged (value / 100.0);
    });
    connect (use, &QPushButton::clicked, this, &VideoPanel::usePreviewRequested);
    connect (replace, &QPushButton::clicked, this, &VideoPanel::replaceVideoRequested);
    connect (optimize, &QPushButton::clicked, this, &VideoPanel::optimizeRequested);
}

void VideoPanel::setSettings (const WallpaperEngine::Editor::VideoWallpaper::Settings& settings) {
    m_filling = true;
    m_settings = settings;
    m_title->setText (QString::fromStdString (settings.title));
    m_description->setPlainText (QString::fromStdString (settings.description));

    QStringList tags;

    for (const auto& tag : settings.tags) {
	tags << QString::fromStdString (tag);
    }

    m_tags->setText (tags.join (", "));

    m_ratings.set (
	QString::fromStdString (settings.contentRating), QString::fromStdString (settings.violence),
	QString::fromStdString (settings.sexualContent)
    );
    showColor ();
    showType (settings.type);
    m_filling = false;
}

WallpaperEngine::Editor::VideoWallpaper::Settings VideoPanel::settings () const {
    auto result = m_settings;

    result.title = m_title->text ().trimmed ().toStdString ();

    if (m_description->document ()->isModified ()) {
	result.description = m_description->toPlainText ().toStdString ();
    }

    result.tags = splitTags (m_tags->text ());
    result.contentRating = m_ratings.age->currentText ().toStdString ();
    result.violence = m_ratings.violenceValue ().toStdString ();
    result.sexualContent = m_ratings.sexualContentValue ().toStdString ();

    return result;
}

void VideoPanel::showType (const WallpaperEngine::Editor::VideoWallpaper::ProjectType type) {
    using WallpaperEngine::Editor::VideoWallpaper::ProjectType;

    m_kind->setText (type == ProjectType::Web ? "Web page" : type == ProjectType::Image ? "Picture" : "Video");

    for (QWidget* widget : m_videoOnly) {
	widget->setVisible (type == ProjectType::Video);
    }

    // a picture takes its preview from the picture or the engine's picture like a page, it has no user properties
    for (QWidget* widget : m_previewPickers) {
	widget->setVisible (type != ProjectType::Video);
    }

    m_properties->setVisible (type == ProjectType::Web);
}

void VideoPanel::setInfo (const QString& text) { m_info->setText (text); }

void VideoPanel::showColor () {
    const QColor color = PropertyEditors::colourFromText (m_settings.schemeColor, Qt::black);

    m_color->setText (color.name ());
    m_color->setStyleSheet (
	QString ("background-color: %1; color: %2;").arg (color.name (), color.lightness () > 128 ? "black" : "white")
    );
}

void VideoPanel::chooseColor () {
    const QColor start = PropertyEditors::colourFromText (m_settings.schemeColor, Qt::black);
    const QColor chosen = QColorDialog::getColor (start, this, "Scheme colour");

    if (!chosen.isValid ()) {
	return;
    }

    m_settings.schemeColor = PropertyEditors::formatColour (chosen);
    showColor ();
    emit changed ();
}
}
