#include "ImportModelDialog.h"
#include "EditorHelpers.h"
#include "EditorTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

using WallpaperEngine::Editor::TextureEncoding;

namespace Editor {
struct ImportModelDialog::Row {
    QLabel* name = nullptr;
    QLabel* picture = nullptr;
    QLabel* normalName = nullptr;
    QLabel* normalPicture = nullptr;
    QPushButton* removeNormal = nullptr;
    QComboBox* format = nullptr;
    QCheckBox* pixelArt = nullptr;
    QCheckBox* noMip = nullptr;
    QCheckBox* clamp = nullptr;
};

namespace {
    const char* PICTURES = "Textures (*.png *.jpg *.jpeg *.bmp *.tga *.gif)";

    void showPicture (QLabel* label, const QString& file) {
	const QImage picture = file.isEmpty () ? QImage () : importedPicture (file);

	label->setPixmap (
	    picture.isNull ()
		? QPixmap ()
		: QPixmap::fromImage (picture.scaled (164, 164, Qt::KeepAspectRatio, Qt::SmoothTransformation))
	);
    }
}

ImportModelDialog::ImportModelDialog (
    const QString& file, const std::vector<Material>& materials, const Offer& offer, QWidget* parent
) : QDialog (parent), m_materials (materials), m_texture (materials.size ()), m_normal (materials.size ()) {
    setWindowTitle ("Import Model " + QFileInfo (file).fileName ());
    setMinimumWidth (560);

    for (size_t i = 0; i < materials.size (); i++) {
	m_texture[i] = materials[i].picture;
    }

    auto* layout = new QVBoxLayout (this);

    if (offer.placement || offer.vertexColors) {
	layout->addWidget (formHeading ("Layer settings"));
    }

    if (offer.placement) {
	m_autoScale = new QCheckBox ("Auto scale");
	m_placeInView = new QCheckBox ("Place in view");

	for (QCheckBox* box : { m_autoScale, m_placeInView }) {
	    box->setChecked (true);
	    layout->addWidget (box);
	}

	auto* place = new QWidget;
	auto* fields = new QHBoxLayout (place);

	fields->setContentsMargins (0, 0, 0, 0);
	fields->addWidget (new QLabel ("Origin"));

	for (QDoubleSpinBox*& field : m_origin) {
	    field = new QDoubleSpinBox;
	    field->setRange (-1e6, 1e6);
	    field->setDecimals (3);
	    fields->addWidget (field, 1);
	}

	place->setVisible (false);
	layout->addWidget (place);
	connect (m_placeInView, &QCheckBox::toggled, place, [place] (bool on) { place->setVisible (!on); });
    }

    if (offer.vertexColors) {
	m_vertexColors = new QCheckBox (offer.vertexAlpha ? "Import vertex colors and alpha" : "Import vertex colors");
	m_vertexColors->setChecked (true);
	layout->addWidget (m_vertexColors);
    }

    auto* list = new QWidget;
    auto* grid = new QGridLayout (list);
    auto* scroll = new QScrollArea;

    grid->addWidget (formHeading ("Material name"), 0, 0);
    grid->addWidget (formHeading ("Settings"), 0, 1);
    grid->setColumnStretch (0, 1);
    grid->setColumnStretch (1, 2);

    for (size_t i = 0; i < materials.size (); i++) {
	grid->addLayout (pictureColumn (i), static_cast<int> (i) + 1, 0);
	grid->addLayout (settingsColumn (i), static_cast<int> (i) + 1, 1);
	refresh (i);
    }

    grid->setRowStretch (static_cast<int> (materials.size ()) + 1, 1);
    scroll->setWidgetResizable (true);
    scroll->setFrameShape (QFrame::NoFrame);
    scroll->setWidget (list);
    scroll->setMinimumHeight (std::min (list->sizeHint ().height (), 460));
    layout->addWidget (scroll, 1);

    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Close);

    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QLayout* ImportModelDialog::pictureColumn (size_t material) {
    auto* column = new QVBoxLayout;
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

    for (QWidget* widget : std::initializer_list<QWidget*> {
	     row->name, row->picture, row->normalName, row->normalPicture, select, selectNormal, row->removeNormal }) {
	column->addWidget (widget);
    }

    column->addStretch (1);
    connect (select, &QPushButton::clicked, this, [this, material] {
	const QString chosen = QFileDialog::getOpenFileName (this, "Select Texture", {}, PICTURES);

	if (!chosen.isEmpty ()) {
	    pickTexture (material, chosen);
	}
    });
    connect (selectNormal, &QPushButton::clicked, this, [this, material] {
	const QString chosen = QFileDialog::getOpenFileName (this, "Select Normal Map", {}, PICTURES);

	if (!chosen.isEmpty ()) {
	    pickNormalMap (material, chosen);
	}
    });
    connect (row->removeNormal, &QPushButton::clicked, this, [this, material] {
	pickNormalMap (material, QString ());
    });

    return column;
}

QLayout* ImportModelDialog::settingsColumn (size_t material) {
    auto* column = new QVBoxLayout;
    Row* row = m_rows[material];

    row->format = new QComboBox;
    row->format->addItem ("Good Performance - Minor Compression (DXT5)", static_cast<int> (TextureEncoding::Dxt5));
    row->format->addItem ("High Performance - Medium Compression (DXT1)", static_cast<int> (TextureEncoding::Dxt1));
    row->format->addItem ("High Quality - Uncompressed (RGBA 8888)", static_cast<int> (TextureEncoding::Rgba8888));
    row->format->addItem ("High Quality - Uncompressed Dual Channel (RG 88)", static_cast<int> (TextureEncoding::Rg88));
    row->format->addItem ("High Quality - Uncompressed Single Channel (R 8)", static_cast<int> (TextureEncoding::R8));
    row->pixelArt = new QCheckBox ("Pixel Art Optimization - (Disable Bilinear Filtering)");
    row->noMip = new QCheckBox ("No mip maps");
    row->clamp = new QCheckBox ("Clamp UVs");

    for (QWidget* widget : std::initializer_list<QWidget*> { row->format, row->pixelArt, row->noMip, row->clamp }) {
	column->addWidget (widget);
    }

    column->addStretch (1);

    return column;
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

WallpaperEngine::Editor::TextureOptions ImportModelDialog::options (size_t material) const {
    WallpaperEngine::Editor::TextureOptions out;
    const Row* row = m_rows[material];

    out.encoding = static_cast<TextureEncoding> (row->format->currentData ().toInt ());
    out.pointFilter = row->pixelArt->isChecked ();
    out.mipmaps = !row->noMip->isChecked ();
    out.clampUvs = row->clamp->isChecked ();

    return out;
}

ImportModelDialog::Result ImportModelDialog::result () const {
    Result out;

    out.vertexColors = m_vertexColors != nullptr && m_vertexColors->isChecked ();
    out.autoScale = m_autoScale == nullptr || m_autoScale->isChecked ();
    out.placeInView = m_placeInView == nullptr || m_placeInView->isChecked ();

    if (!out.placeInView) {
	out.origin = { static_cast<float> (m_origin[0]->value ()), static_cast<float> (m_origin[1]->value ()),
		       static_cast<float> (m_origin[2]->value ()) };
    }

    for (size_t i = 0; i < m_materials.size (); i++) {
	out.picks[m_materials[i].name]
	    = { m_texture[i] != m_materials[i].picture ? m_texture[i] : QString (), m_normal[i], options (i) };
    }

    return out;
}

std::optional<ImportModelDialog::Result> ImportModelDialog::ask (
    QWidget* parent, const QString& file, const std::vector<Material>& materials, const Offer& offer
) {
    ImportModelDialog dialog (file, materials, offer, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.result ();
}
}
