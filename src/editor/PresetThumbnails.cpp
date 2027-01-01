#include "PresetThumbnails.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QSaveFile>
#include <QStandardPaths>

#include "PreviewRenderer.h"
#include "WallpaperEngine/Editor/FileIo.h"

namespace Editor {
namespace {
    constexpr int FRAMES = 180;
    const QSize SOURCE (320, 180);
}

PresetThumbnails::PresetThumbnails (const QString& engine, const QString& assets, QObject* parent) :
    QObject (parent), m_assets (assets) {
    m_cache = QStandardPaths::writableLocation (QStandardPaths::CacheLocation) + "/presets";
    m_renderer = std::make_unique<PreviewRenderer> ();
    m_renderer->setEngine (engine);
    m_renderer->setAssets (assets);
    m_renderer->setDelayFrames (FRAMES);

    connect (m_renderer.get (), &PreviewRenderer::rendered, this, [this] (const QImage& image) {
	if (m_current.isEmpty ()) {
	    return;
	}

	const QString folder = std::exchange (m_current, QString ());
	const QString path = pathOf (folder);

	QDir ().mkpath (QFileInfo (path).absolutePath ());

	// a tile that is there is never drawn again, so none is left half written
	if (QSaveFile file (path); file.open (QIODevice::WriteOnly)
	    && image.scaled (SOURCE, Qt::KeepAspectRatio, Qt::SmoothTransformation).save (&file, "PNG")
	    && file.commit ()) {
	    emit ready (folder, path);
	}

	next ();
    });
    connect (m_renderer.get (), &PreviewRenderer::failed, this, [this] (const QString& reason) {
	m_current.clear ();
	next ();
    });
}

PresetThumbnails::~PresetThumbnails () = default;

QString PresetThumbnails::pathOf (const QString& previewFolder) const {
    QString name = previewFolder;

    name.replace ('/', '_');

    return m_cache + "/" + name + ".png";
}

void PresetThumbnails::request (const QStringList& previewFolders) {
    for (const QString& folder : previewFolders) {
	if (!QFile::exists (pathOf (folder)) && !m_queue.contains (folder) && folder != m_current) {
	    m_queue << folder;
	}
    }

    if (m_current.isEmpty ()) {
	next ();
    }
}

void PresetThumbnails::cancel () {
    m_queue.clear ();
    m_renderer->stop ();
    m_current.clear ();
}

void PresetThumbnails::next () {
    while (!m_queue.isEmpty ()) {
	const QString folder = m_queue.takeFirst ();
	const std::filesystem::path path = std::filesystem::path (m_assets.toStdString ()) / folder.toStdString ();

	try {
	    const auto sceneText = WallpaperEngine::Editor::tryReadText (path / "scene.json");
	    const auto projectText = WallpaperEngine::Editor::tryReadText (path / "project.json");

	    if (!sceneText || !projectText) {
		continue;
	    }

	    const auto builder = WallpaperEngine::Editor::ProjectBuilder::open (*sceneText, *projectText);

	    m_current = folder;
	    m_renderer->render (builder, path, SOURCE);

	    return;
	} catch (const std::exception& failure) {
	    m_current.clear ();
	}
    }

    emit finished ();
}
}
