#pragma once

#include <algorithm>

#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QImage>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QString>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace Editor {
inline const std::string INSTANCE_PREFIX = "instanceoverride.";

inline nlohmann::json instanceOverrides (const nlohmann::json& object) {
    if (object.is_object () && object.contains ("instanceoverride") && object["instanceoverride"].is_object ()) {
	return object["instanceoverride"];
    }

    return nlohmann::json::object ();
}

inline bool shownOf (const nlohmann::json& object) {
    return !(
	object.is_object () && object.contains ("visible") && object["visible"].is_boolean ()
	&& !object["visible"].get<bool> ()
    );
}

inline WallpaperEngine::Editor::TextureImage textureFromImage (const QImage& picture) {
    const QImage converted = picture.convertToFormat (QImage::Format_RGBA8888);
    WallpaperEngine::Editor::TextureImage image;

    image.width = converted.width ();
    image.height = converted.height ();
    image.rgba.resize (static_cast<size_t> (image.width) * image.height * 4);

    for (int y = 0; y < image.height; y++) {
	std::copy_n (
	    converted.constScanLine (y), static_cast<size_t> (image.width) * 4,
	    image.rgba.begin () + static_cast<std::ptrdiff_t> (y) * image.width * 4
	);
    }

    return image;
}

inline constexpr const char* PICTURES_FILTER = "Pictures (*.png *.jpg *.jpeg *.bmp *.tga *.gif)";

inline QString dataRoot () {
    return QStandardPaths::writableLocation (QStandardPaths::GenericDataLocation) + "/linux-wallpaperengine";
}

inline QSettings editorSettings () { return QSettings ("linux-wallpaperengine", "editor"); }

inline QDialogButtonBox* okCancelBox (QDialog* dialog) {
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    QObject::connect (buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect (buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);

    return buttons;
}

inline QSpinBox* intSpin (int low, int high) {
    auto* box = new QSpinBox;

    box->setRange (low, high);

    return box;
}

inline QSpinBox* intSpin (int low, int high, int value) {
    auto* box = intSpin (low, high);

    box->setValue (value);

    return box;
}

inline QDoubleSpinBox* doubleSpin (double low, double high, int decimals = 2) {
    auto* box = new QDoubleSpinBox;

    box->setRange (low, high);
    box->setDecimals (decimals);

    return box;
}

inline QDoubleSpinBox* doubleSpin (double low, double high, int decimals, double value) {
    auto* box = doubleSpin (low, high, decimals);

    box->setValue (value);

    return box;
}
}
