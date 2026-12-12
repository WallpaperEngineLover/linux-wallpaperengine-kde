#include "ImportModelDialog.h"
#include "EditorTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

using WallpaperEngine::Editor::TextureEncoding;

namespace Editor {
struct ImportModelDialog::Row {
    QLabel* name = nullptr;
    QLabel* picture = nullptr;
    QLabel* normalName = nullptr;
    QLabel* normalPicture = nullptr;
    QPushButton* removeNormal = nullptr;
};

namespace {
    const char* PICTURES = "Textures (*.png *.jpg *.jpeg *.bmp *.tga *.gif)";

    void showPicture (QLabel* label, const QString& file) {
	const QImage picture (file);

	label->setPixmap (
	    picture.isNull ()
		? QPixmap ()
		: QPixmap::fromImage (picture.scaled (164, 164, Qt::KeepAspectRatio, Qt::SmoothTransformation))
	);
    }
}

ImportModelDialog::ImportModelDialog (const QString& file, const std::vector<Material>& materials, QWidget* parent) :
    QDialog (parent), m_materials (materials), m_texture (materials.size ()), m_normal (materials.size ()) {
    setWindowTitle ("Import Model " + QFileInfo (file).fileName ());
    setMinimumWidth (560);

    for (size_t i = 0; i < materials.size (); i++) {
	m_texture[i] = materials[i].picture;
    }

    auto* layout = new QVBoxLayout (this);
    auto* columns = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;

    left->addWidget (formHeading ("Materials"));

    for (size_t i = 0; i < materials.size (); i++) {
	auto* row = new Row;
	auto* select = new QPushButton ("Select Texture");
	auto* selectNormal = new QPushButton ("Select Normal Map");

	row->name = new QLabel;
	row->picture = new QLabel;
	row->normalName = new QLabel;
	row->normalPicture = new QLabel;
	row->removeNormal = new QPushButton ("Remove Normal Map");
	row->removeNormal->setProperty ("danger", true);
	m_rows.push_back (row);
	left->addWidget (row->name);
	left->addWidget (row->picture);
	left->addWidget (row->normalName);
	left->addWidget (row->normalPicture);
	left->addWidget (select);
	left->addWidget (selectNormal);
	left->addWidget (row->removeNormal);
	connect (select, &QPushButton::clicked, this, [this, i] {
	    const QString chosen = QFileDialog::getOpenFileName (this, "Select Texture", {}, PICTURES);

	    if (!chosen.isEmpty ()) {
		pickTexture (i, chosen);
	    }
	});
	connect (selectNormal, &QPushButton::clicked, this, [this, i] {
	    const QString chosen = QFileDialog::getOpenFileName (this, "Select Normal Map", {}, PICTURES);

	    if (!chosen.isEmpty ()) {
		pickNormalMap (i, chosen);
	    }
	});
	connect (row->removeNormal, &QPushButton::clicked, this, [this, i] { pickNormalMap (i, QString ()); });
	refresh (i);
    }

    left->addStretch (1);
    right->addWidget (formHeading ("Settings"));
    m_format = new QComboBox;
    m_format->addItem ("Good Performance - Minor Compression (DXT5)", static_cast<int> (TextureEncoding::Dxt5));
    m_format->addItem ("High Performance - Medium Compression (DXT1)", static_cast<int> (TextureEncoding::Dxt1));
    m_format->addItem ("High Quality - Uncompressed (RGBA 8888)", static_cast<int> (TextureEncoding::Rgba8888));
    m_format->addItem ("High Quality - Uncompressed Dual Channel (RG 88)", static_cast<int> (TextureEncoding::Rg88));
    m_format->addItem ("High Quality - Uncompressed Single Channel (R 8)", static_cast<int> (TextureEncoding::R8));
    m_pixelArt = new QCheckBox ("Pixel Art Optimization - (Disable Bilinear Filtering)");
    m_noMip = new QCheckBox ("No mip maps");
    m_clamp = new QCheckBox ("Clamp UVs");
    right->addWidget (m_format);
    right->addWidget (m_pixelArt);
    right->addWidget (m_noMip);
    right->addWidget (m_clamp);
    right->addStretch (1);
    columns->addLayout (left, 1);
    columns->addLayout (right, 2);
    layout->addLayout (columns);

    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Close);

    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void ImportModelDialog::refresh (size_t material) {
    Row* row = m_rows[material];
    const bool textured = !m_texture[material].isEmpty ();

    row->name->setText (
	textured ? QFileInfo (m_texture[material]).fileName ()
		 : QString::fromStdString (
		       m_materials[material].name.empty () ? "DefaultMaterial" : m_materials[material].name
		   )
    );
    showPicture (row->picture, m_texture[material]);
    row->picture->setVisible (textured);
    row->normalName->setText (QFileInfo (m_normal[material]).fileName ());
    showPicture (row->normalPicture, m_normal[material]);

    for (QWidget* widget : { static_cast<QWidget*> (row->normalName), static_cast<QWidget*> (row->normalPicture),
			     static_cast<QWidget*> (row->removeNormal) }) {
	widget->setVisible (!m_normal[material].isEmpty ());
    }
}

void ImportModelDialog::pickTexture (size_t material, const QString& file) {
    if (material < m_texture.size ()) {
	m_texture[material] = file;
	refresh (material);
    }
}

void ImportModelDialog::pickNormalMap (size_t material, const QString& file) {
    if (material < m_normal.size ()) {
	m_normal[material] = file;
	refresh (material);
    }
}

ImportModelDialog::Result ImportModelDialog::result () const {
    Result out;

    out.options.encoding = static_cast<TextureEncoding> (m_format->currentData ().toInt ());
    out.options.pointFilter = m_pixelArt->isChecked ();
    out.options.mipmaps = !m_noMip->isChecked ();
    out.options.clampUvs = m_clamp->isChecked ();

    for (size_t i = 0; i < m_materials.size (); i++) {
	out.picks[m_materials[i].name]
	    = { m_texture[i] != m_materials[i].picture ? m_texture[i] : QString (), m_normal[i] };
    }

    return out;
}

std::optional<ImportModelDialog::Result>
ImportModelDialog::ask (QWidget* parent, const QString& file, const std::vector<Material>& materials) {
    ImportModelDialog dialog (file, materials, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.result ();
}
}
