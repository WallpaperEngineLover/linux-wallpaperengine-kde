#include <charconv>
#include <clocale>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>

#include "ForegroundSeparationDialog.h"
#include "PuppetWarpDialog.h"
#include "UiTranslation.h"
#include <functional>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cstdio>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "EditorWindow.h"
#include "ImportImageDialog.h"
#include "MaskPaintDialog.h"
#include "NewWallpaperDialog.h"
#include "ParticleEditorDialog.h"
#include "Steam/FileSystem/FileSystem.h"
#include "UserPropertyDialog.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Render/GpuVendor.h"
#include "WelcomeDialog.h"

using WallpaperEngine::Editor::hasInteger;

namespace {
struct Arguments {
    bool smoke = false;
    int stress = 0;
    unsigned stressSeed = 1;
    QString grab;
    QString windowSize;
    QString welcomePicture;
    QString particlePicture;
    QString maskPicture;
    QString warpPicture;
    QStringList overlays;
    QString separationPicture;
    QString newPicture;
    QString importImagePicture;
    bool selectAll = false;
    QString newMaterial;
    QString texturePicture;
    QString projectSettingsPicture;
    QString userPropertyPicture;
    bool addEffectsWindow = false;
    QString layerMenuPicture;
    int select = -1;
    int frame = -1;
    bool listLibrary = false;
    QString workspace = qEnvironmentVariable ("LWE_EDITOR_WORKSPACE");
    QStringList workshops;
    QString newName;
    QString exportTo;
    QString newVideo;
    QString newWeb;
    QString videoTitle;
    bool optimizeVideo = false;
    bool exportPublish = false;
    QString updateItem;
    int leftTab = -1;
    QString addAssetPicture;
    bool addAssetGallery = false;
    int bottomTab = -1;
    QStringList paths;
    bool saveAtEnd = false;
    QStringList addImages;
    QStringList addPuppets;
    QStringList addModels;
    QString warpChain;
    QStringList warpChannels;
    QString engine = QCoreApplication::applicationDirPath () + "/linux-wallpaperengine";
    bool engineGiven = false;
    QString assets = qEnvironmentVariable ("LWE_ASSETS_DIR");
    QString language;
};

using ValueSetter = std::function<void (Arguments&, const char*)>;
using FlagSetter = std::function<void (Arguments&)>;

ValueSetter setText (QString Arguments::* field) {
    return [field] (Arguments& args, const char* value) { args.*field = value; };
}

ValueSetter addText (QStringList Arguments::* field) {
    return [field] (Arguments& args, const char* value) { args.*field << value; };
}

template <typename T> ValueSetter setNumber (T Arguments::* field) {
    return [field] (Arguments& args, const char* value) {
	T number = 0;
	const char* end = value + std::strlen (value);
	const auto [at, error] = std::from_chars (value, end, number);

	if (error != std::errc () || at != end || at == value) {
	    std::fprintf (stderr, "lwe-editor: \"%s\" is not a whole number\n", value);
	    std::exit (2);
	}

	args.*field = number;
    };
}

FlagSetter setFlag (bool Arguments::* field) {
    return [field] (Arguments& args) { args.*field = true; };
}

const std::map<std::string, ValueSetter>& valueOptions () {
    static const std::map<std::string, ValueSetter> options = {
	{ "--stress", setNumber (&Arguments::stress) },
	{ "--seed", setNumber (&Arguments::stressSeed) },
	{ "--add-image", addText (&Arguments::addImages) },
	{ "--add-puppet", addText (&Arguments::addPuppets) },
	{ "--add-model", addText (&Arguments::addModels) },
	{ "--warp-chain", setText (&Arguments::warpChain) },
	{ "--warp-channel", addText (&Arguments::warpChannels) },
	{ "--overlay", addText (&Arguments::overlays) },
	{ "--workspace", setText (&Arguments::workspace) },
	{ "--workshop", addText (&Arguments::workshops) },
	{ "--new", setText (&Arguments::newName) },
	{ "--new-video", setText (&Arguments::newVideo) },
	{ "--new-web", setText (&Arguments::newWeb) },
	{ "--title", setText (&Arguments::videoTitle) },
	{ "--add-asset-picture", setText (&Arguments::addAssetPicture) },
	{ "--layer-menu-picture", setText (&Arguments::layerMenuPicture) },
	{ "--new-picture", setText (&Arguments::newPicture) },
	{ "--import-image-picture", setText (&Arguments::importImagePicture) },
	{ "--mask-picture", setText (&Arguments::maskPicture) },
	{ "--warp-picture", setText (&Arguments::warpPicture) },
	{ "--separation-picture", setText (&Arguments::separationPicture) },
	{ "--particle-picture", setText (&Arguments::particlePicture) },
	{ "--welcome-picture", setText (&Arguments::welcomePicture) },
	{ "--user-property-picture", setText (&Arguments::userPropertyPicture) },
	{ "--texture-picture", setText (&Arguments::texturePicture) },
	{ "--project-settings-picture", setText (&Arguments::projectSettingsPicture) },
	{ "--new-material", setText (&Arguments::newMaterial) },
	{ "--size", setText (&Arguments::windowSize) },
	{ "--left-tab", setNumber (&Arguments::leftTab) },
	{ "--bottom-tab", setNumber (&Arguments::bottomTab) },
	{ "--update-item", setText (&Arguments::updateItem) },
	{ "--export", setText (&Arguments::exportTo) },
	{ "--frame", setNumber (&Arguments::frame) },
	{ "--select", setNumber (&Arguments::select) },
	{ "--grab", setText (&Arguments::grab) },
	{ "--assets", setText (&Arguments::assets) },
	{ "--language", setText (&Arguments::language) },
	{ "--engine",
	  [] (Arguments& args, const char* value) {
	      args.engine = value;
	      args.engineGiven = true;
	  } },
    };

    return options;
}

const std::map<std::string, FlagSetter>& flagOptions () {
    static const std::map<std::string, FlagSetter> options = {
	{ "--smoke", setFlag (&Arguments::smoke) },
	{ "--save", setFlag (&Arguments::saveAtEnd) },
	{ "--select-all", setFlag (&Arguments::selectAll) },
	{ "--effects", setFlag (&Arguments::addEffectsWindow) },
	{ "--gallery", setFlag (&Arguments::addAssetGallery) },
	{ "--export-publish", setFlag (&Arguments::exportPublish) },
	{ "--optimize", setFlag (&Arguments::optimizeVideo) },
	{ "--list-library", setFlag (&Arguments::listLibrary) },
    };

    return options;
}

Arguments parseArguments (const int argc, char** argv) {
    Arguments args;

    for (int i = 1; i < argc; i++) {
	const std::string argument = argv[i];

	if (const auto flag = flagOptions ().find (argument); flag != flagOptions ().end ()) {
	    flag->second (args);
	} else if (
	    const auto option = valueOptions ().find (argument); option != valueOptions ().end () && i + 1 < argc
	) {
	    option->second (args, argv[++i]);
	} else {
	    args.paths << QString::fromStdString (argument);
	}
    }

    return args;
}

bool isScripted (const Arguments& args) {
    return args.selectAll || !args.texturePicture.isEmpty () || !args.projectSettingsPicture.isEmpty ()
	|| !args.newMaterial.isEmpty () || args.stress > 0 || !args.welcomePicture.isEmpty ()
	|| !args.particlePicture.isEmpty () || !args.maskPicture.isEmpty () || !args.separationPicture.isEmpty ()
	|| !args.warpPicture.isEmpty () || !args.newPicture.isEmpty () || !args.userPropertyPicture.isEmpty ()
	|| !args.importImagePicture.isEmpty () || args.smoke || !args.grab.isEmpty () || args.saveAtEnd
	|| !args.exportTo.isEmpty () || args.listLibrary || !args.newVideo.isEmpty () || !args.newWeb.isEmpty ()
	|| args.exportPublish || !args.layerMenuPicture.isEmpty () || !args.addAssetPicture.isEmpty ();
}

// an interactive run takes what Editor Settings saved, and looks for Wallpaper Engine's assets in the Steam libraries
// when nothing names them
void useStoredSettings (Arguments& args) {
    const QSettings stored = Editor::editorSettings ();

    if (args.assets.isEmpty ()) {
	args.assets = stored.value ("assets").toString ();
    }

    if (args.assets.isEmpty ()) {
	try {
	    args.assets
		= QString::fromStdString (Steam::FileSystem::appDirectory ("wallpaper_engine", "assets").string ());
	} catch (const std::exception&) { }
    }

    if (const QString saved = stored.value ("engine").toString ();
	!args.engineGiven && !saved.isEmpty () && QFileInfo (saved).isExecutable ()) {
	args.engine = saved;
    }

    if (args.workspace.isEmpty ()) {
	args.workspace = stored.value ("workspace").toString ();
    }
}

int pictureNewWallpaper (const Arguments& args) {
    QTemporaryDir folder;
    QImage drawn (1000, 700, QImage::Format_RGB32);

    drawn.fill (QColor (40, 140, 220));
    drawn.save (folder.filePath ("sunset.png"));

    Editor::NewWallpaperDialog dialog (folder.filePath ("sunset.png"), "sunset", true);

    dialog.show ();

    return dialog.grab ().save (args.newPicture) ? 0 : 3;
}

int pictureImportImage (const Arguments& args) {
    QImage drawn (400, 300, QImage::Format_RGBA8888);

    drawn.fill (Qt::transparent);

    for (int y = 100; y < 200; y++) {
	for (int x = 120; x < 280; x++) {
	    drawn.setPixelColor (x, y, QColor (220, 90, 40));
	}
    }

    Editor::ImportImageDialog dialog ("/pictures/sticker.png", drawn);

    dialog.show ();

    return dialog.grab ().save (args.importImagePicture) ? 0 : 3;
}

int pictureMaskPaint (const Arguments& args) {
    QImage picture (640, 360, QImage::Format_RGBA8888);

    picture.fill (QColor ("#3a5f8a"));

    Editor::MaskPaintDialog dialog (picture, QImage ());

    dialog.setBrush (80, 100, 60);
    dialog.beginStroke ();

    for (int x = 100; x < 400; x += 12) {
	dialog.dab ({ static_cast<double> (x), 120.0 + x * 0.3 });
    }

    dialog.show ();

    return dialog.grab ().save (args.maskPicture) ? 0 : 3;
}

int pictureWarp (const Arguments& args) {
    QImage picture (200, 420, QImage::Format_RGBA8888);

    picture.fill (Qt::transparent);

    {
	QPainter painter (&picture);

	painter.setPen (Qt::NoPen);

	for (int y = 10; y < 410; y += 20) {
	    painter.setBrush (QColor (230, 90 + y / 3, 60));
	    painter.drawRoundedRect (QRectF (70, y, 60, 18), 4, 4);
	}
    }

    if (const QString own = qEnvironmentVariable ("LWE_WARP_IMAGE"); !own.isEmpty ()) {
	const QImage loaded (own);

	if (!loaded.isNull ()) {
	    picture = loaded.scaled (420, 420, Qt::KeepAspectRatio).convertToFormat (QImage::Format_RGBA8888);
	}
    }

    WallpaperEngine::Editor::TextureImage image;

    image.width = picture.width ();
    image.height = picture.height ();
    image.rgba.assign (picture.constBits (), picture.constBits () + picture.sizeInBytes ());

    Editor::PuppetWarpDialog dialog (image, Editor::PuppetWarpDialog::defaultSettings (image.width, image.height));

    dialog.addJointAt ({ picture.width () / 2.0, picture.height () * 0.5 });
    dialog.selectJoint (1);
    dialog.setWeightsMode (true);
    dialog.paintAt ({ picture.width () / 2.0, picture.height () * 0.2 }, 0);
    dialog.show ();

    return dialog.grab ().save (args.warpPicture) ? 0 : 3;
}

int pictureSeparation (const Arguments& args) {
    QImage picture (480, 320, QImage::Format_RGBA8888);

    picture.fill (QColor (30, 90, 200));

    {
	QPainter painter (&picture);

	painter.setPen (Qt::NoPen);
	painter.setBrush (QColor (220, 60, 50));
	painter.drawEllipse (QPointF (240, 160), 90, 90);
	painter.setBrush (QColor (240, 200, 60));
	painter.drawEllipse (QPointF (110, 90), 30, 30);
    }

    if (const QString own = qEnvironmentVariable ("LWE_SEPARATION_IMAGE"); !own.isEmpty ()) {
	const QImage loaded (own);

	if (!loaded.isNull ()) {
	    picture = loaded.scaled (640, 420, Qt::KeepAspectRatio).convertToFormat (QImage::Format_RGBA8888);
	}
    }

    WallpaperEngine::Editor::TextureImage image;

    image.width = picture.width ();
    image.height = picture.height ();
    image.rgba.assign (picture.constBits (), picture.constBits () + picture.sizeInBytes ());

    Editor::ForegroundSeparationDialog dialog (image);
    const QPointF middle (picture.width () / 2.0, picture.height () / 2.0);

    dialog.markDisc (middle, picture.height () / 12.0, WallpaperEngine::Editor::SeparationMark::Foreground);

    for (const QPointF corner :
	 { QPointF (14, 14), QPointF (picture.width () - 14, 14), QPointF (14, picture.height () - 14),
	   QPointF (picture.width () - 14, picture.height () - 14) }) {
	dialog.markDisc (corner, 12, WallpaperEngine::Editor::SeparationMark::Background);
    }

    dialog.recalculate ();
    dialog.show ();

    return dialog.grab ().save (args.separationPicture) ? 0 : 3;
}

int pictureParticleEditor (const Arguments& args) {
    QFile example (args.assets + "/particles/example.json");
    const nlohmann::json particle = example.open (QIODevice::ReadOnly)
	? nlohmann::json::parse (example.readAll ().toStdString (), nullptr, false, true)
	: nlohmann::json::object ();
    Editor::ParticleEditorDialog dialog (particle, "example");

    dialog.setLocale (QDir (args.assets).filePath ("../locale/ui_en-us.json"));
    dialog.setPreview (QCoreApplication::applicationDirPath () + "/linux-wallpaperengine", args.assets);
    dialog.show ();

    QElapsedTimer waited;

    waited.start ();

    while (waited.elapsed () < 40000 && (!dialog.hasPicture () || waited.elapsed () < 8000)) {
	QCoreApplication::processEvents (QEventLoop::AllEvents, 50);
	QThread::msleep (20);
    }

    return dialog.grab ().save (args.particlePicture) ? 0 : 3;
}

int pictureWelcome (const Arguments& args) {
    Editor::WelcomeDialog welcome ({ "/home/user/wallpapers/keytest", "/home/user/wallpapers/second" });

    welcome.show ();

    return welcome.grab ().save (args.welcomePicture) ? 0 : 3;
}

int pictureUserProperty (const Arguments& args) {
    const nlohmann::json existing
	= { { "type", "combo" },
	    { "text", "Mode" },
	    { "value", "b" },
	    { "options", { { { "label", "A" }, { "value", "a" } }, { { "label", "B" }, { "value", "b" } } } } };
    Editor::UserPropertyDialog dialog ("mode", existing, {});

    dialog.show ();

    return dialog.grab ().save (args.userPropertyPicture) ? 0 : 3;
}

std::optional<int> showPicture (const Arguments& args) {
    if (!args.newPicture.isEmpty ()) {
	return pictureNewWallpaper (args);
    }

    if (!args.importImagePicture.isEmpty ()) {
	return pictureImportImage (args);
    }

    if (!args.maskPicture.isEmpty ()) {
	return pictureMaskPaint (args);
    }

    if (!args.warpPicture.isEmpty ()) {
	return pictureWarp (args);
    }

    if (!args.separationPicture.isEmpty ()) {
	return pictureSeparation (args);
    }

    if (!args.particlePicture.isEmpty ()) {
	return pictureParticleEditor (args);
    }

    if (!args.welcomePicture.isEmpty ()) {
	return pictureWelcome (args);
    }

    if (!args.userPropertyPicture.isEmpty ()) {
	return pictureUserProperty (args);
    }

    return std::nullopt;
}

void keepSettingsApart (const Arguments& args, QTemporaryDir& settingsFolder) {
    if (args.smoke || !args.grab.isEmpty () || args.saveAtEnd || !args.exportTo.isEmpty () || args.listLibrary
	|| !args.newVideo.isEmpty () || !args.newWeb.isEmpty () || args.exportPublish) {
	QSettings::setPath (QSettings::NativeFormat, QSettings::UserScope, settingsFolder.path ());
    }
}

std::optional<int> openRequested (Editor::EditorWindow& window, const Arguments& args) {
    if (!args.workspace.isEmpty ()) {
	window.setWorkspace (args.workspace.toStdString ());
    }

    for (const QString& root : args.workshops) {
	window.addLibraryRoot (root.toStdString ());
    }

    if (args.listLibrary) {
	for (const auto& root : window.libraryRoots ()) {
	    for (const auto& item : WallpaperEngine::Editor::WallpaperSource::listWallpapers (root)) {
		std::cout << item.id << "\t" << item.type << "\t" << (item.editable ? "editable" : item.reason) << "\t"
			  << item.title << std::endl;
	    }
	}

	return 0;
    }

    {
	QString error;

	if (!args.newVideo.isEmpty ()) {
	    if (!window.newVideoWallpaper (
		    args.newVideo,
		    args.videoTitle.isEmpty () ? QFileInfo (args.newVideo).completeBaseName () : args.videoTitle, &error
		)) {
		std::cerr << error.toStdString () << std::endl;

		return 1;
	    }

	    if (args.optimizeVideo) {
		bool skipped = false;

		if (!window.optimizeVideoQuick (&error, &skipped)) {
		    std::cerr << error.toStdString () << std::endl;

		    return 1;
		}

		std::cout << (skipped ? "the video is left as it is" : "the video was optimized") << std::endl;
	    }
	}

	if (!args.newWeb.isEmpty ()
	    && !window.newWebWallpaper (
		args.newWeb, args.videoTitle.isEmpty () ? QFileInfo (args.newWeb).dir ().dirName () : args.videoTitle,
		&error
	    )) {
	    std::cerr << error.toStdString () << std::endl;

	    return 1;
	}

	if (!args.newName.isEmpty () && !window.newWallpaper (args.newName, 1920, 1080, &error)) {
	    std::cerr << error.toStdString () << std::endl;

	    return 1;
	}

	for (const QString& path : args.paths) {
	    if (!window.openPath (path.toStdString (), &error)) {
		std::cerr << error.toStdString () << std::endl;

		return 1;
	    }
	}

	if (!args.updateItem.isEmpty () && !window.setUploadTarget (args.updateItem, &error)) {
	    std::cerr << error.toStdString () << std::endl;

	    return 1;
	}
    }

    return std::nullopt;
}

int fail (const QString& error) {
    std::cerr << error.toStdString () << std::endl;

    return 1;
}

void readWarpJoints (const QString& chain, Editor::PuppetWarpDialog::Settings& settings) {
    for (const QString& pair : chain.split (';', Qt::SkipEmptyParts)) {
	const QStringList parts = pair.split (',');

	if (parts.size () >= 2) {
	    settings.joints.emplace_back (parts[0].toFloat (), parts[1].toFloat ());
	    settings.parents.push_back (
		parts.size () >= 3 ? parts[2].toInt () : static_cast<int> (settings.joints.size ()) - 2
	    );
	    settings.physics.push_back (parts.size () >= 4 ? parts[3].toStdString () : std::string ());
	    settings.responsiveness.push_back (50);
	}
    }
}

std::optional<Editor::PuppetWarpDialog::Settings::Channel> readWarpChannel (const QString& entry, int id) {
    const QStringList parts = entry.split (',');
    QImage picture (parts[0]);

    if (picture.isNull ()) {
	std::cerr << "warp channel: cannot read " << parts[0].toStdString () << std::endl;

	return std::nullopt;
    }

    picture = picture.convertToFormat (QImage::Format_RGBA8888);

    Editor::PuppetWarpDialog::Settings::Channel channel;

    channel.id = id;
    channel.weight = parts.size () >= 2 ? parts[1].toDouble () : 1.0;
    channel.picture.width = picture.width ();
    channel.picture.height = picture.height ();
    channel.picture.rgba.resize (static_cast<size_t> (picture.width ()) * picture.height () * 4);

    for (int y = 0; y < picture.height (); y++) {
	std::copy_n (
	    picture.constScanLine (y), static_cast<size_t> (picture.width ()) * 4,
	    channel.picture.rgba.begin () + static_cast<std::ptrdiff_t> (y) * picture.width () * 4
	);
    }

    return channel;
}

std::optional<int> applyWarpChain (Editor::EditorWindow& window, const Arguments& args) {
    Editor::PuppetWarpDialog::Settings settings;

    readWarpJoints (args.warpChain, settings);

    for (const QString& entry : args.warpChannels) {
	auto channel = readWarpChannel (entry, static_cast<int> (settings.channels.size ()) + 1);

	if (!channel) {
	    return 1;
	}

	settings.channels.push_back (std::move (*channel));
    }

    QString error;
    const auto& objects = window.project ()->scene ().root ()["objects"];

    if (objects.empty () || !window.applyPuppetWarp (objects.back ().value ("id", 0), settings, &error)) {
	std::cerr << "warp chain: " << error.toStdString () << std::endl;

	return 1;
    }

    return std::nullopt;
}

std::optional<int> addScriptedContent (Editor::EditorWindow& window, const Arguments& args) {
    if (args.addImages.isEmpty () && args.addPuppets.isEmpty () && args.addModels.isEmpty ()
	&& args.warpChain.isEmpty ()) {
	return std::nullopt;
    }

    if (window.project () == nullptr) {
	window.newProject (1920, 1080);
    }

    QString error;

    for (const QString& path : args.addImages) {
	if (window.addImageFile (path, &error) < 0) {
	    return fail (error);
	}
    }

    for (const QString& path : args.addPuppets) {
	if (window.addPuppetFile (path, 2, 10.0, &error) < 0) {
	    return fail (error);
	}
    }

    if (!args.warpChain.isEmpty ()) {
	if (const auto done = applyWarpChain (window, args)) {
	    return done;
	}
    }

    for (const QString& path : args.addModels) {
	if (window.addModelFile (path, &error) < 0) {
	    return fail (error);
	}
    }

    return std::nullopt;
}

std::optional<int> finishScriptedEdits (Editor::EditorWindow& window, const Arguments& args) {
    QString error;

    if (!args.exportTo.isEmpty () && !window.exportWallpaperFolder (args.exportTo.toStdString (), &error)) {
	return fail (error);
    }

    if (args.exportPublish) {
	std::filesystem::path folder;

	if (!window.exportForPublishing (&folder, &error)) {
	    return fail (error);
	}

	std::cout << folder.string () << std::endl;
    }

    if (args.saveAtEnd && !window.save (&error)) {
	return fail (error);
    }

    return std::nullopt;
}

std::optional<int> applyScriptedEdits (Editor::EditorWindow& window, const Arguments& args) {
    if (const auto done = addScriptedContent (window, args)) {
	return done;
    }

    return finishScriptedEdits (window, args);
}

std::optional<int> runScriptedJob (Editor::EditorWindow& window, const Arguments& args) {
    if ((args.saveAtEnd || !args.exportTo.isEmpty () || !args.newVideo.isEmpty () || !args.newWeb.isEmpty ()
	 || args.exportPublish)
	&& args.grab.isEmpty () && !args.smoke) {
	return 0;
    }

    if (args.smoke) {
	return Editor::runSmokeCheck (window) ? 0 : 2;
    }

    if (args.stress > 0) {
	return Editor::runStressCheck (window, args.stressSeed, args.stress) ? 0 : 2;
    }

    return std::nullopt;
}

void showWindow (Editor::EditorWindow& window, const Arguments& args, bool scripted) {
    if (const QStringList parts = args.windowSize.split ('x');
	parts.size () == 2 && parts[0].toInt () > 0 && parts[1].toInt () > 0) {
	window.resize (parts[0].toInt (), parts[1].toInt ());
    }

    if (!scripted) {
	window.restoreLayout ();
    }

    window.show ();
    window.showTabs (args.leftTab, args.bottomTab);

    // the original opens with its welcome window; a start with something to open or a scripted run goes straight on
    if (!scripted) {
	QTimer::singleShot (0, &window, [&window, open = args.paths.isEmpty () && window.project () == nullptr] {
	    window.checkFirstRun ();

	    if (open) {
		window.showWelcome ();
	    }
	});
    }
}

// every object selected in turn, so each one's property panel is built (a check over real wallpapers: it must not
// crash)
int buildAllPanels (Editor::EditorWindow& window, QApplication& app) {
    int count = 0;

    for (const auto& object : window.project ()->scene ().root ().value ("objects", nlohmann::json::array ())) {
	if (hasInteger (object, "id")) {
	    window.selectObject (object["id"].get<int> ());
	    QApplication::processEvents ();
	    count++;
	}
    }

    std::cout << "panels built: " << count << std::endl;

    return 0;
}

int grabWindow (Editor::EditorWindow& window, const Arguments& args, QApplication& app) {
    QImage picture;
    QString error;

    window.setShowHitboxes (args.overlays.contains ("hitboxes"));
    window.setShowControlPoints (args.overlays.contains ("controlpoints"));
    window.setShowParticleCollision (args.overlays.contains ("collision"));
    window.setShowCapsules (args.overlays.contains ("capsules"));
    window.setShowPuppetOutline (args.overlays.contains ("outline"));
    window.setShowLightCones (args.overlays.contains ("cones"));

    if (!window.renderPreviewNow (&picture, &error)) {
	std::cerr << "preview: " << error.toStdString () << std::endl;
    }

    QApplication::processEvents ();

    return window.grab ().save (args.grab) ? 0 : 3;
}

std::optional<int> takeWindowPictures (Editor::EditorWindow& window, const Arguments& args, QApplication& app) {
    if (!args.texturePicture.isEmpty ()) {
	return window.texturePickerPicture ().save (args.texturePicture) ? 0 : 3;
    }

    if (!args.projectSettingsPicture.isEmpty ()) {
	return window.projectSettingsPicture ().save (args.projectSettingsPicture) ? 0 : 3;
    }

    if (!args.addAssetPicture.isEmpty ()) {
	return window.addAssetPicture (args.addAssetGallery, args.addEffectsWindow).save (args.addAssetPicture) ? 0 : 3;
    }

    if (args.select >= 0) {
	window.selectObject (args.select);
    }

    if (!args.newMaterial.isEmpty () && window.project () != nullptr) {
	window.newMaterial (args.newMaterial);
    }

    if (args.selectAll && window.project () != nullptr) {
	return buildAllPanels (window, app);
    }

    if (!args.layerMenuPicture.isEmpty ()) {
	return window.layerMenuPicture ().save (args.layerMenuPicture) ? 0 : 3;
    }

    if (!args.grab.isEmpty ()) {
	return grabWindow (window, args, app);
    }

    return std::nullopt;
}
}

namespace {
// the files the editor opens are other people's: a key of the wrong kind makes the JSON library throw somewhere deep in
// a panel. An action that throws is dropped with a message instead of ending the editor
class GuardedApplication : public QApplication {
public:
    using QApplication::QApplication;

    bool notify (QObject* receiver, QEvent* event) override {
	try {
	    return QApplication::notify (receiver, event);
	} catch (const std::exception& failure) {
	    std::fprintf (stderr, "editor: an action failed on damaged data and was dropped: %s\n", failure.what ());

	    if (onFailure) {
		onFailure (QString::fromUtf8 (failure.what ()));
	    }

	    return false;
	}
    }

    std::function<void (const QString&)> onFailure;
};
}

namespace {
// Qt picks GLX on X11, which cannot take the engine's dma-buf frames: EGL can, so the preview skips the CPU copy. Not
// with NVIDIA's driver loaded (GPU sharing stays on AMD and Intel) or when the user chose an integration
void preferEglOnX11 () {
    if (qEnvironmentVariableIsSet ("QT_XCB_GL_INTEGRATION")
	|| WallpaperEngine::Render::GpuVendor::nvidiaDriverLoaded ()) {
	return;
    }

    qputenv ("QT_XCB_GL_INTEGRATION", "xcb_egl");
}
}

int main (int argc, char** argv) {
    preferEglOnX11 ();

    GuardedApplication app (argc, argv);

    std::setlocale (LC_NUMERIC, "C");

    Arguments args = parseArguments (argc, argv);
    const bool scripted = isScripted (args);

    if (!scripted) {
	useStoredSettings (args);
    }

    // the look of the original editor, with its icon font when the Wallpaper Engine installation is found
    Editor::applyTheme (app);
    Editor::Icons::load ();

    Editor::UiTranslation::install (
	args.assets,
	!args.language.isEmpty () ? args.language : (scripted ? QString () : Editor::UiTranslation::saved ())
    );

    if (const auto done = showPicture (args)) {
	return *done;
    }

    Editor::EditorWindow window;
    QTemporaryDir settingsFolder;

    app.onFailure = [&window] (const QString& what) { window.reportFailure (what); };

    keepSettingsApart (args, settingsFolder);

    // before anything is opened: opening schedules the preview, which needs both
    window.setEngine (args.engine);
    if (args.frame > 0) {
	window.setPreviewFrame (args.frame);
    }
    window.setAssets (args.assets);

    if (const auto done = openRequested (window, args)) {
	return *done;
    }

    try {
	if (const auto done = applyScriptedEdits (window, args)) {
	    return *done;
	}
    } catch (const std::exception& failure) {
	std::fprintf (stderr, "editor: the scripted edits stopped on damaged data: %s\n", failure.what ());

	return 1;
    }

    if (const auto done = runScriptedJob (window, args)) {
	return *done;
    }

    showWindow (window, args, scripted);

    if (const auto done = takeWindowPictures (window, args, app)) {
	return *done;
    }

    return GuardedApplication::exec ();
}
