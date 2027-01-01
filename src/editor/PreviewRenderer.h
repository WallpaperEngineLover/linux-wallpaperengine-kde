#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <vector>

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QMap>
#include <QObject>
#include <QPointF>
#include <QProcess>
#include <QSize>
#include <QString>
#include <QTemporaryDir>
#include <QTimer>
#include <QVector3D>

#include <memory>

#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Render/FrameMailbox.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

#include "ViewShift.h"

namespace Editor {
class PreviewRenderer : public QObject {
    Q_OBJECT

public:
    explicit PreviewRenderer (QObject* parent = nullptr);
    ~PreviewRenderer () override;

    void setEngine (const QString& path);
    [[nodiscard]] QString engine () const { return m_engine; }
    void setAssets (const QString& path) { m_assets = path; }
    void setDelayFrames (int frames) { m_delayFrames = frames; }
    [[nodiscard]] int delayFrames () const { return m_delayFrames; }
    void setLive (bool live);
    [[nodiscard]] bool live () const { return m_live; }
    // stops a running engine (live mode) without a result
    void stop ();
    // the next pictures are of another project: the running engine ends and its numbers go
    void forget ();
    // a live scene preview drawn at another size: the running engine is asked to resize its window (`window-size` in
    // its control file, then SIGUSR1) and keeps its state; false when there is no such engine and the caller renders
    // again instead
    bool resizeLive (QSize size);
    // the engine's `--timeline`: "1.5" holds every timeline at that second, "play:1.5" plays from there, empty lets
    // them run. False when no live engine took it and the caller renders again
    bool setTimeline (const QString& value);
    [[nodiscard]] QString timeline () const { return m_timeline; }
    [[nodiscard]] qint64 processId () const { return m_process != nullptr ? m_process->processId () : 0; }
    void setCursor (QPointF fraction, bool leftDown);
    // values of the wallpaper's user properties for the next pictures (`--set-property name=value`), what the
    // original's User Properties pane previews
    void setProperties (const QMap<QString, QString>& values) { m_properties = values; }
    [[nodiscard]] const QMap<QString, QString>& properties () const { return m_properties; }
    // the engine's frame rate limit for the next runs (`--fps`), 0 for none: the original's Low FPS Simulation of the
    // live preview
    void setFpsLimit (int fps) { m_fpsLimit = fps; }
    [[nodiscard]] int fpsLimit () const { return m_fpsLimit; }
    void setCameraPreview (bool on) { m_cameraPreview = on; }
    // what only the editor shows: what scripts draw with editorDraw and the floor of a 3D scene
    void setMarks (bool scripts, bool floor) {
	m_scriptMarks = scripts;
	m_floor = floor;
    }
    void setViewShift (const ViewShift& shift) { m_viewShift = shift; }
    [[nodiscard]] const ViewShift& viewShift () const { return m_viewShift; }
    void setLocalStorage (const QString& folder, const QString& identity) {
	m_storageFolder = folder;
	m_storageIdentity = identity;
    }
    [[nodiscard]] QString problem () const;
    [[nodiscard]] bool busy () const { return m_process != nullptr; }

    void render (
	const WallpaperEngine::Editor::ProjectBuilder& project, const std::optional<std::filesystem::path>& folder,
	QSize size
    );

    void renderSequence (
	const WallpaperEngine::Editor::ProjectBuilder& project, const std::optional<std::filesystem::path>& folder,
	QSize size, const QString& directory, int count, int fps
    );
    void cancelSequence ();

    // a web page: the engine runs on the folder itself (nothing is staged, so the page's files are what it reads) and
    // keeps running, like a live preview; a new call replaces the running engine, which is how an edit of the page
    // shows up. Stopped by stop ()
    void renderFolder (const std::filesystem::path& folder, QSize size);

    struct EngineStats {
	bool valid = false;
	quint64 draws = 0;
	quint64 primitives = 0;
	quint64 programs = 0;
	quint64 copies = 0;
	quint64 targetChanges = 0;
	quint64 particles = 0;
	quint64 particleCapacity = 0;
	quint64 particleBytes = 0;
	double particleMilliseconds = 0.0;
	double scriptMilliseconds = 0.0;
	quint64 clippingPasses = 0;
	struct ParticleBox {
	    int layer = -1;
	    std::array<double, 3> low {};
	    std::array<double, 3> high {};
	};
	std::vector<ParticleBox> particleBoxes;
    };

    [[nodiscard]] EngineStats engineStats () const;
    // the live preview's pictures also come as dma-buf over a socket (the viewport draws them with the GPU,
    // `dmabufFrame`); the mailbox stays as the fallback for an engine that cannot export (no render node, no libgbm, a
    // driver without it). Takes effect when the engine is started next
    void setDmabuf (bool on) { m_dmabuf = on; }
    [[nodiscard]] bool dmabuf () const { return m_dmabuf; }
    // the GPU the editor draws on; the engine renders there too unless LWE_HEADLESS_DEVICE says otherwise, a buffer
    // from another GPU could not be imported
    void setRenderNode (const QString& node) { m_renderNode = node; }
    // the picture whose buffer the viewport draws from now on (the engine does not write it); 0 lets go
    void holding (quint64 sequence) const;
signals:
    void rendered (const QImage& image);
    // the first picture of an engine that keeps running, it takes changes from now on
    void started ();
    // a live picture as a dma-buf: the receiver owns the descriptors and closes them
    void dmabufFrame (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame);
    void failed (const QString& reason);
    void sequenceProgress (int done, int total);
    void sequenceFinished (bool ok, const QString& message);

private:
    struct Sequence {
	bool active = false;
	QString directory;
	int count = 0;
	int fps = 30;
	int done = 0;
    } m_sequence;
    bool m_cameraPreview = false;
    bool m_scriptMarks = true;
    bool m_floor = false;
    ViewShift m_viewShift;
    QString m_storageFolder;
    QString m_storageIdentity;
    void pollSequence ();
    void endSequence (bool ok, const QString& message);

    // the engine reads its control file at the next frame, so a message that replaces one not read yet repeats it
    bool tellLive ();
    void noteFrame ();
    QString m_timeline;
    QElapsedTimer m_timelineTold;
    QSize m_askedSize;
    QMap<QString, QString> m_properties;
    int m_fpsLimit = 0;
    struct Request {
	std::filesystem::path scenePath;
	QSize size;
    };

    bool stage (
	const WallpaperEngine::Editor::ProjectBuilder& project, const std::optional<std::filesystem::path>& folder,
	QString& error, bool throughCamera
    );
    bool startBus (QString& error);
    void launch (QSize size);
    // the engine keeps running and its pictures follow: the live preview, and always for a page
    [[nodiscard]] bool running () const { return m_live || !m_runFolder.empty (); }
    [[nodiscard]] QString controlFile () const;
    void poll ();
    void finish (const QImage& image, const QString& error);

    QString m_engine;
    QString m_assets;
    QTemporaryDir m_runtime;
    QTemporaryDir m_stage;
    QProcess* m_bus = nullptr;
    QProcess* m_process = nullptr;
    QByteArray m_said;
    void hear ();
    [[nodiscard]] QString lastWords ();
    QTimer m_poll;
    int m_waited = 0;
    int m_delayFrames = 5;
    bool m_live = false;
    bool m_gotFrame = false;
    // a live scene's pictures: the engine's memory mapped frame mailbox, read as often as the timer fires
    std::unique_ptr<WallpaperEngine::Render::FrameMailboxReader> m_mailbox;
    bool m_dmabuf = false;
    QString m_renderNode;
    int m_dmabufSocket = -1;
    void closeDmabuf ();
    QString m_output;
    std::filesystem::path m_runFolder;
    bool m_hasPending = false;
    QSize m_pendingSize;
    std::optional<WallpaperEngine::Editor::ProjectBuilder> m_pendingProject;
    std::optional<std::filesystem::path> m_pendingFolder;
};
}
