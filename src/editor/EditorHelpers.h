#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <QBuffer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QString>
#include <QWheelEvent>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Render/ImageDecoder.h"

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

inline QImage imageFromTexture (const WallpaperEngine::Editor::TextureImage& image) {
    return QImage (image.rgba.data (), image.width, image.height, image.width * 4, QImage::Format_RGBA8888).copy ();
}

template <typename Text> std::vector<uint8_t> bytesOf (const Text& text) { return { text.begin (), text.end () }; }

inline std::vector<uint8_t> fileBytes (const QString& path) {
    QFile file (path);

    return file.open (QIODevice::ReadOnly) ? bytesOf (file.readAll ()) : std::vector<uint8_t> {};
}

// the engine's decoder first (the pixels WE's gives), Qt's for the formats it does not know
inline std::optional<WallpaperEngine::Editor::TextureImage>
decodedPicture (const std::vector<uint8_t>& bytes, const QString& path = {}) {
    int width = 0, height = 0;

    if (stbi_uc* pixels = bytes.empty ()
	    ? nullptr
	    : WallpaperEngine::Render::decodeImageRGBA (bytes.data (), bytes.size (), width, height)) {
	WallpaperEngine::Editor::TextureImage decoded { width, height, {} };

	decoded.rgba.assign (pixels, pixels + static_cast<size_t> (width) * height * 4);
	stbi_image_free (pixels);

	return decoded;
    }

    const QImage picture
	= path.isEmpty () ? QImage::fromData (bytes.data (), static_cast<int> (bytes.size ())) : QImage (path);

    return picture.isNull () ? std::nullopt : std::optional (textureFromImage (picture));
}

// a picture as an import takes it: upright (Qt leaves a photo as the camera held it), and .tga, which Qt alone does not
// read
inline QImage importedPicture (const QString& path) {
    const auto decoded = decodedPicture (fileBytes (path), path);

    return decoded ? imageFromTexture (*decoded) : QImage ();
}

inline std::vector<uint8_t> pngOf (const QImage& image) {
    QByteArray bytes;
    QBuffer buffer (&bytes);

    buffer.open (QIODevice::WriteOnly);
    image.save (&buffer, "PNG");

    return bytesOf (bytes);
}

inline constexpr const char* PICTURES_FILTER = "Pictures (*.png *.jpg *.jpeg *.bmp *.tga *.gif)";

inline QString dataRoot () {
    return QStandardPaths::writableLocation (QStandardPaths::GenericDataLocation) + "/linux-wallpaperengine";
}

inline QSettings editorSettings () { return QSettings ("linux-wallpaperengine", "editor"); }

inline std::string imageName (const std::string& wanted) {
    const std::string name = WallpaperEngine::Editor::assetName (WallpaperEngine::Editor::fileNameChars (wanted));

    return name.empty () ? "image" : name;
}

// one that no texture of the project has yet (a second picture of the same name would replace the first one's)
inline std::string freeImageName (const std::string& wanted, const std::function<bool (const std::string&)>& taken) {
    const std::string base = imageName (wanted);
    std::string name = base;

    for (int n = 2; taken ("materials/" + name + ".tex"); n++) {
	name = base + "_" + std::to_string (n);
    }

    return name;
}

inline QDialogButtonBox* okCancelBox (QDialog* dialog) {
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    QObject::connect (buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect (buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);

    return buttons;
}

// Escape and the window's close button are hit by accident, Cancel is not: a window with changes asks before they are
// gone, in the words of the original's script window
inline void askBeforeLeaving (QDialog* dialog, std::function<bool ()> changed) {
    class Guard : public QObject {
    public:
	Guard (QDialog* dialog, std::function<bool ()> changed) :
	    QObject (dialog), m_dialog (dialog), m_changed (std::move (changed)) {
	    dialog->installEventFilter (this);
	}

    protected:
	bool eventFilter (QObject* watched, QEvent* event) override {
	    const bool closes = event->type () == QEvent::Close && m_dialog->isVisible ();
	    const bool escapes = event->type () == QEvent::KeyPress
		&& static_cast<const QKeyEvent*> (event)->matches (QKeySequence::Cancel);

	    if (watched != m_dialog || !(closes || escapes)) {
		return false;
	    }

	    // a field or cell that is typed in gives its value when it loses the focus
	    const QPointer<QWidget> field = m_dialog->focusWidget ();

	    if (field != nullptr) {
		field->clearFocus ();
	    }

	    if (!m_changed ()) {
		return false;
	    }

	    const auto answer = QMessageBox::question (
		m_dialog, "Unsaved Changes", "There are unsaved changes. Do you want to keep them?",
		QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel
	    );

	    if (answer == QMessageBox::No) {
		return false;
	    }

	    event->ignore ();

	    if (answer == QMessageBox::Yes) {
		m_dialog->findChild<QDialogButtonBox*> ()->button (QDialogButtonBox::Ok)->click ();
	    } else if (field != nullptr && field->isVisible ()) {
		field->setFocus ();
	    }

	    return true;
	}

    private:
	QDialog* m_dialog;
	std::function<bool ()> m_changed;
    };

    new Guard (dialog, std::move (changed));
}

// the same, changed is what gives another `result` than now
template <typename Result> void askBeforeLosing (QDialog* dialog, Result result) {
    askBeforeLeaving (dialog, [result, before = result ()] { return !(result () == before); });
}

// Return after a number only takes the number: OK would close a window that is open for an hour of work
inline void stayOnReturn (QDialog* dialog) {
    class Filter : public QObject {
    public:
	using QObject::QObject;

    protected:
	bool eventFilter (QObject* watched, QEvent* event) override {
	    const int key = event->type () == QEvent::KeyPress ? static_cast<const QKeyEvent*> (event)->key () : 0;

	    return watched == parent () && (key == Qt::Key_Return || key == Qt::Key_Enter);
	}
    };

    dialog->installEventFilter (new Filter (dialog));
}

inline QString snippetFile (const QString& path) {
    QFile file (path);

    return file.open (QIODevice::ReadOnly) ? QString::fromUtf8 (file.readAll ()).remove ('\r') : QString ();
}

// one step for Ctrl+Z, setPlainText would forget the others
inline void replaceText (QPlainTextEdit* edit, const std::string& text) {
    QTextCursor cursor (edit->document ());

    cursor.select (QTextCursor::Document);
    cursor.insertText (QString::fromStdString (text));
    edit->setFocus ();
}

// what one notch of a mouse wheel zooms by: a touchpad sends small parts of one, sideways steps and an empty one at the
// end of a swipe
inline double wheelZoom (const QWheelEvent& event, double notch) {
    return std::pow (notch, event.angleDelta ().y () / 120.0);
}

inline QScrollArea* sidePanel (QLayout* side) {
    auto* controls = new QWidget;
    auto* scroll = new QScrollArea;

    controls->setLayout (side);
    scroll->setWidget (controls);
    scroll->setWidgetResizable (true);
    scroll->setFrameShape (QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy (Qt::ScrollBarAlwaysOff);

    return scroll;
}

inline void fillNames (QListWidget* list, const auto& entries) {
    list->clear ();

    for (const auto& entry : entries) {
	list->addItem (QString::fromStdString (entry.name));
    }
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

// a box shows a rounded number: the stored one stays until another is entered
inline double enteredNumber (const QDoubleSpinBox* box, double stored) {
    const double shown
	= std::clamp (QString::number (stored, 'f', box->decimals ()).toDouble (), box->minimum (), box->maximum ());

    return box->value () == shown ? stored : box->value ();
}

// writes only another value: the same one again would turn the "0." someone is typing into "0.00"
inline void showNumber (QDoubleSpinBox* box, double value) {
    if (std::abs (box->value () - value) >= 0.5 * std::pow (10.0, -box->decimals ())) {
	box->setValue (value);
    }
}
}
