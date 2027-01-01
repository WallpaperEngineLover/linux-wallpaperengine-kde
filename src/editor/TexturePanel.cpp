#include "TexturePanel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "EditorTheme.h"

namespace Editor {
using WallpaperEngine::Editor::TextureEncoding;

namespace {
    struct Choice {
	TextureEncoding encoding;
	const char* key;
	const char* plain;
    };

    const Choice CHOICES[] = { { TextureEncoding::R8, "ui_editor_importer_texture_format_r8",
				 "High Quality - Uncompressed Single Channel (R 8)" },
			       { TextureEncoding::Rg88, "ui_editor_importer_texture_format_rg88",
				 "High Quality - Uncompressed Dual Channel (RG 88)" },
			       { TextureEncoding::Rgba8888, "ui_editor_importer_texture_format_rgba8888",
				 "High Quality - Uncompressed (RGBA 8888)" },
			       { TextureEncoding::Dxt5, "ui_editor_importer_texture_format_dxt5",
				 "Good Performance - Minor Compression (DXT5)" },
			       { TextureEncoding::Dxt1, "ui_editor_importer_texture_format_dxt1",
				 "High Performance - Medium Compression (DXT1)" } };
}

TexturePanel::TexturePanel (QWidget* parent) : QWidget (parent) {
    auto* column = new QVBoxLayout (this);

    column->setContentsMargins (8, 8, 8, 8);
    m_title = new QLabel ("Texture");
    m_title->setStyleSheet ("font-size: 20px;");
    column->addWidget (m_title);
    m_picture = new QLabel;
    m_picture->setMinimumHeight (150);
    m_picture->setAlignment (Qt::AlignCenter);
    m_picture->setStyleSheet ("background-color: #14161a;");
    column->addWidget (m_picture);
    m_resolution = new QLabel;
    m_memory = new QLabel;
    column->addWidget (new QLabel ("Resolution"));
    column->addWidget (m_resolution);
    column->addWidget (new QLabel ("Resolution in memory"));
    column->addWidget (m_memory);
    column->addWidget (new QLabel ("Format"));
    m_format = new QComboBox;
    column->addWidget (m_format);

    auto* advanced = new QLabel ("Advanced Texture Settings");

    advanced->setStyleSheet ("font-size: 16px; padding-top: 8px;");
    column->addWidget (advanced);
    m_clamp = new QComboBox;
    m_clamp->setObjectName ("clampmode");
    m_mirrorU = new QCheckBox ("Mirror U");
    m_mirrorU->setObjectName ("mirroru");
    m_mirrorV = new QCheckBox ("Mirror V");
    m_mirrorV->setObjectName ("mirrorv");

    for (const auto& [value, label] : { std::pair { "", "None" }, std::pair { "clampuvs", "Clamp UV" },
					std::pair { "clampu", "Clamp U" }, std::pair { "clampv", "Clamp V" } }) {
	m_clamp->addItem (label, QString (value));
    }

    m_mipmaps = new QCheckBox ("Mipmaps");
    m_point = new QCheckBox ("Point filter");
    column->addWidget (m_point);
    column->addWidget (m_mipmaps);
    column->addWidget (new QLabel ("Clamp UVs"));
    column->addWidget (m_clamp);
    column->addWidget (m_mirrorU);
    column->addWidget (m_mirrorV);

    auto* exported = new QPushButton (Icons::icon ("file-export", Colours::text, 12), " Export Texture File");
    auto* replaced = new QPushButton (Icons::icon ("image", Colours::text, 12, true), " Replace Texture");

    m_duplicate = new QPushButton (Icons::icon ("clone", Colours::text, 12), " Duplicate Texture");
    m_duplicate->setToolTip ("Gives this layer a copy of the texture that no other layer shares");
    m_duplicate->setEnabled (false);
    column->addWidget (exported);
    column->addWidget (replaced);
    column->addWidget (m_duplicate);
    auto* noise = new QPushButton (Icons::icon ("tint", Colours::text, 12), " Reduce Noise...");

    noise->setToolTip ("Smooths the picture without blurring its edges (the compiler's bilateral filter)");
    column->addWidget (noise);
    auto* variants = new QPushButton (Icons::icon ("layer-group", Colours::text, 12), " Variants...");

    variants->setToolTip ("Groups of pictures of the same size that replace this one while a property holds");
    column->addWidget (variants);
    connect (variants, &QPushButton::clicked, this, &TexturePanel::variantsRequested);
    connect (noise, &QPushButton::clicked, this, &TexturePanel::noiseRequested);
    connect (m_duplicate, &QPushButton::clicked, this, &TexturePanel::duplicateRequested);
    column->addStretch (1);
    connect (exported, &QPushButton::clicked, this, &TexturePanel::exportRequested);
    connect (replaced, &QPushButton::clicked, this, &TexturePanel::replaceRequested);

    const auto changed = [this] {
	if (!m_filling) {
	    lockMirrors ();
	    emit optionsChanged ();
	}
    };

    connect (m_format, &QComboBox::activated, this, changed);
    connect (m_clamp, &QComboBox::activated, this, changed);
    connect (m_mirrorU, &QCheckBox::toggled, this, changed);
    connect (m_mirrorV, &QCheckBox::toggled, this, changed);
    connect (m_mipmaps, &QCheckBox::toggled, this, changed);
    connect (m_point, &QCheckBox::toggled, this, changed);
}

void TexturePanel::setTexture (
    const QString& path, const QPixmap& picture, const WallpaperEngine::Editor::TextureInfo& info,
    const nlohmann::json& strings
) {
    m_filling = true;
    m_path = path;
    m_title->setText ("Texture");
    m_picture->setPixmap (
	picture.isNull () ? QPixmap ()
			  : picture.scaled (QSize (260, 150), Qt::KeepAspectRatio, Qt::SmoothTransformation)
    );
    m_picture->setText (picture.isNull () ? "no picture" : QString ());
    m_resolution->setText (QString ("%1 x %2").arg (info.width).arg (info.height));
    m_memory->setText (QString ("%1 x %2").arg (info.paddedWidth).arg (info.paddedHeight));
    m_format->clear ();

    for (const Choice& choice : CHOICES) {
	const auto known = strings.is_object () ? strings.find (choice.key) : strings.end ();

	m_format->addItem (
	    known != strings.end () && known->is_string () ? QString::fromStdString (known->get<std::string> ())
							   : QString (choice.plain),
	    static_cast<int> (choice.encoding)
	);
    }

    // formats the importer does not offer: changing another setting keeps them
    for (const auto& [encoding, name] : { std::pair { TextureEncoding::Bc7, "High Quality - Compressed (BC7)" },
					  std::pair { TextureEncoding::Dxt3, "Compressed (DXT3)" } }) {
	if (info.encoding == encoding) {
	    m_format->addItem (name, static_cast<int> (encoding));
	}
    }

    m_format->setCurrentIndex (m_format->findData (static_cast<int> (info.encoding)));

    const bool both = info.clampUvs || (info.clampU && info.clampV);

    m_clamp->setCurrentIndex (m_clamp->findData (QString (
	both              ? "clampuvs"
	    : info.clampU ? "clampu"
	    : info.clampV ? "clampv"
			  : ""
    )));
    m_mirrorU->setChecked (info.mirrorU);
    m_mirrorV->setChecked (info.mirrorV);
    m_mipmaps->setChecked (info.mipmaps > 1);
    m_point->setChecked (info.pointFilter);

    m_editable = info.writable && !info.animated;
    m_format->setEnabled (m_editable);
    m_clamp->setEnabled (m_editable);
    m_mipmaps->setEnabled (m_editable);
    m_point->setEnabled (m_editable);
    lockMirrors ();
    m_filling = false;
}

void TexturePanel::lockMirrors () {
    const QString clamp = m_clamp->currentData ().toString ();

    m_mirrorU->setEnabled (m_editable && clamp != "clampuvs" && clamp != "clampu");
    m_mirrorV->setEnabled (m_editable && clamp != "clampuvs" && clamp != "clampv");
}

void TexturePanel::apply (WallpaperEngine::Editor::TextureOptions& options) const {
    options.encoding = static_cast<TextureEncoding> (m_format->currentData ().toInt ());
    options.mipmaps = m_mipmaps->isChecked ();

    const QString clamp = m_clamp->currentData ().toString ();

    options.clampUvs = clamp == "clampuvs";
    options.clampU = clamp == "clampu";
    options.clampV = clamp == "clampv";
    options.mirrorU = m_mirrorU->isChecked ();
    options.mirrorV = m_mirrorV->isChecked ();
    options.pointFilter = m_point->isChecked ();
}

void TexturePanel::setDuplicateEnabled (bool on) { m_duplicate->setEnabled (on); }
}
