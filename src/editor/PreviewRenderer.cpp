#include "PreviewRenderer.h"

#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Editor/FileIo.h"

#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdio>

#include <algorithm>
#include <fstream>
#include <sstream>

#include <csignal>

#include <sys/prctl.h>
#include <sys/resource.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

#include <nlohmann/json.hpp>

using WallpaperEngine::Editor::ProjectBuilder;

namespace Editor {
namespace {
    constexpr int POLL_MS = 100;
    constexpr int TIMEOUT_MS = 60000;

    bool writeFile (const std::filesystem::path& path, const void* data, size_t size) {
	std::error_code ignored;

	std::filesystem::create_directories (path.parent_path (), ignored);
	std::filesystem::remove (path, ignored);

	return WallpaperEngine::Editor::writeBytes (path, data, size);
    }

    std::string withoutCamera (const std::string& text) {
	nlohmann::json scene = nlohmann::json::parse (text, nullptr, false, true);

	if (scene.is_discarded () || !scene.is_object ()) {
	    return text;
	}

	bool changed = false;

	if (scene.contains ("objects") && scene["objects"].is_array ()) {
	    for (auto& object : scene["objects"]) {
		if (object.is_object () && object.contains ("camera")) {
		    object["visible"] = false;
		    changed = true;
		}
	    }
	}

	if (scene.contains ("general") && scene["general"].is_object ()) {
	    for (const char* key : { "camerashake", "cameraparallax" }) {
		auto& general = scene["general"];
		const bool on = general.contains (key)
		    && (general[key].is_object () || (general[key].is_boolean () && general[key].get<bool> ()));

		if (on) {
		    general[key] = false;
		    changed = true;
		}
	    }
	}

	return changed ? scene.dump () : text;
    }

    std::string withViewShift (const std::string& text, const ViewShift& shift) {
	if (shift.none ()) {
	    return text;
	}

	nlohmann::json scene = nlohmann::json::parse (text, nullptr, false, true);

	if (scene.is_discarded () || !scene.is_object () || !scene.contains ("camera")
	    || !scene["camera"].is_object ()) {
	    return text;
	}

	auto& camera = scene["camera"];

	for (const char* key : { "eye", "center" }) {
	    const QVector3D& offset = std::string_view (key) == "eye" ? shift.eye : shift.centre;

	    if (!camera.contains (key) || !camera[key].is_string ()) {
		return text;
	    }

	    float x = 0.0f;
	    float y = 0.0f;
	    float z = 0.0f;

	    if (std::sscanf (camera[key].get<std::string> ().c_str (), "%f %f %f", &x, &y, &z) != 3) {
		return text;
	    }

	    char moved[96];

	    std::snprintf (moved, sizeof (moved), "%.5f %.5f %.5f", x + offset.x (), y + offset.y (), z + offset.z ());
	    camera[key] = moved;
	}

	if (shift.up) {
	    char up[96];

	    std::snprintf (up, sizeof (up), "%.5f %.5f %.5f", shift.up->x (), shift.up->y (), shift.up->z ());
	    camera["up"] = up;
	}

	return scene.dump ();
    }

    void keepCoreFilesOut () {
	const rlimit none { 0, 0 };

	setrlimit (RLIMIT_CORE, &none);
	// a live engine (and its page host) must not outlive an editor that was killed or crashed
	prctl (PR_SET_PDEATHSIG, SIGKILL);
    }
}

PreviewRenderer::PreviewRenderer (QObject* parent) :
    QObject (parent), m_runtime (QDir::tempPath () + "/lwe-editor-run-XXXXXX") {
    m_poll.setInterval (POLL_MS);
    connect (&m_poll, &QTimer::timeout, this, &PreviewRenderer::poll);
    QFile::setPermissions (m_runtime.path (), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

PreviewRenderer::~PreviewRenderer () {
    if (m_process != nullptr) {
	m_process->kill ();
	m_process->waitForFinished (2000);
    }

    if (m_bus != nullptr) {
	m_bus->kill ();
	m_bus->waitForFinished (2000);
    }
}

// the engine is a small stub, its code is in a library that has to sit in the same folder (a plain copy of the stub,
// e.g. in /usr/local/bin, cannot start)
static bool hasEngineLibrary (const QString& engine) {
    return QFileInfo::exists (QFileInfo (engine).absolutePath () + "/liblinux-wallpaperengine-lib.so");
}

void PreviewRenderer::setEngine (const QString& path) {
    if (path.isEmpty ()) {
	m_engine = path;
	return;
    }

    const QFileInfo info (path);
    m_engine = info.canonicalFilePath ().isEmpty () ? info.absoluteFilePath () : info.canonicalFilePath ();

    if (!hasEngineLibrary (m_engine)) {
	const QString own = QCoreApplication::applicationDirPath () + "/linux-wallpaperengine";

	if (QFileInfo (own).isExecutable () && hasEngineLibrary (own)) {
	    m_engine = own;
	}
    }
}

QString PreviewRenderer::problem () const {
    if (m_engine.isEmpty () || !QFileInfo (m_engine).isExecutable ()) {
	return "the engine binary was not found (--engine <linux-wallpaperengine>)";
    }

    if (!hasEngineLibrary (m_engine)) {
	return QString (
		   "%1 has no liblinux-wallpaperengine-lib.so next to it, point the engine setting at the installed "
		   "linux-wallpaperengine folder (not a copy of the binary)"
	)
	    .arg (m_engine);
    }

    if (m_assets.isEmpty () || !QFileInfo (m_assets).isDir ()) {
	return "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)";
    }

    if (!m_runtime.isValid () || !m_stage.isValid ()) {
	return "no temporary folder to stage the project in";
    }

    return {};
}

void PreviewRenderer::setLive (bool live) {
    if (m_live == live) {
	return;
    }

    m_live = live;
    stop ();
}

void PreviewRenderer::setCursor (QPointF fraction, bool leftDown) {
    if (!running ()) {
	return;
    }

    // the engine takes a new file by its modification time and inode: written aside and renamed over, never half read
    const std::string target = (m_runtime.path () + "/cursor").toStdString ();
    std::ostringstream text;

    text << fraction.x () << "," << fraction.y () << (leftDown ? ",d" : ",u") << "\n";
    WallpaperEngine::Data::Utils::writeFileAtomic (target, text.str ());
}

void PreviewRenderer::closeDmabuf () {
    if (m_dmabufSocket >= 0) {
	close (m_dmabufSocket);
	m_dmabufSocket = -1;
    }
}

void PreviewRenderer::holding (const quint64 sequence) const {
    if (m_dmabufSocket >= 0) {
	const uint64_t value = sequence;

	(void)send (m_dmabufSocket, &value, sizeof (value), MSG_DONTWAIT | MSG_NOSIGNAL);
    }
}

void PreviewRenderer::stop () {
    m_poll.stop ();
    m_mailbox.reset ();
    closeDmabuf ();
    m_runFolder.clear ();
    m_hasPending = false;
    m_pendingProject.reset ();

    if (m_process != nullptr) {
	QProcess* process = m_process;

	m_process = nullptr;
	process->kill ();
	process->waitForFinished (3000);
	process->deleteLater ();
    }
}

void PreviewRenderer::forget () {
    stop ();

    for (const char* output : { "/live.bmp.stats", "/preview.png.stats" }) {
	QFile::remove (m_runtime.path () + output);
    }
}

void PreviewRenderer::renderFolder (const std::filesystem::path& folder, QSize size) {
    stop ();

    QString error;

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit failed (missing);

	return;
    }

    if (!startBus (error)) {
	emit failed (error);

	return;
    }

    m_runFolder = folder;
    launch (size);
}

void PreviewRenderer::render (
    const ProjectBuilder& project, const std::optional<std::filesystem::path>& folder, QSize size
) {
    // a live engine is simply replaced by one that has the new project, but not the one that renders the pictures of an
    // export
    if (m_process != nullptr && running () && !m_sequence.active) {
	stop ();
    }

    m_runFolder.clear ();

    if (m_process != nullptr) {
	m_pendingProject = project.withoutHistory ();
	m_pendingFolder = folder;
	m_pendingSize = size;
	m_hasPending = true;

	return;
    }

    QString error;

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit failed (missing);

	return;
    }

    if (!stage (project, folder, error, m_cameraPreview) || !startBus (error)) {
	emit failed (error);

	return;
    }

    launch (size);
}

bool PreviewRenderer::stage (
    const ProjectBuilder& project, const std::optional<std::filesystem::path>& folder, QString& error,
    bool throughCamera
) {
    namespace fs = std::filesystem;

    const fs::path root = m_stage.path ().toStdString ();

    if (folder) {
	if (const auto problem = WallpaperEngine::Editor::mirrorFolder (*folder, root, "scene.json")) {
	    error = "could not stage " + QString::fromStdString (*problem);

	    return false;
	}
    } else {
	std::error_code ignored;

	for (const auto& entry : fs::directory_iterator (root, ignored)) {
	    fs::remove_all (entry.path (), ignored);
	}
    }

    const std::string original = project.scene ().text ();
    const std::string scene = throughCamera ? original : withViewShift (withoutCamera (original), m_viewShift);

    if (!writeFile (root / "scene.json", scene.data (), scene.size ())) {
	error = "could not stage scene.json";

	return false;
    }

    std::string failed;
    const auto write = [&root] (const std::string& name, const std::vector<uint8_t>& bytes) {
	return name == "scene.json" || writeFile (root / name, bytes.data (), bytes.size ());
    };

    if (!project.applyTo (root, failed, write)) {
	error = "could not stage " + QString::fromStdString (failed);

	return false;
    }

    return true;
}

bool PreviewRenderer::startBus (QString& error) {
    if (m_bus != nullptr && m_bus->state () == QProcess::Running) {
	return true;
    }

    delete m_bus;
    m_bus = new QProcess (this);

    const QString socket = m_runtime.path () + "/bus";

    QFile::remove (socket);
    m_bus->setProcessEnvironment (QProcessEnvironment::systemEnvironment ());
    m_bus->setChildProcessModifier (keepCoreFilesOut);

    // a configuration of its own: the distribution's session.conf may be missing (a Flatpak runtime) or not be the one
    // this dbus-daemon reads (a Nix build on another distribution)
    const QString configuration = m_runtime.path () + "/bus.conf";
    QFile configFile (configuration);

    if (!configFile.open (QIODevice::WriteOnly | QIODevice::Truncate)) {
	error = "the private D-Bus configuration cannot be written";

	return false;
    }

    configFile.write (
	"<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
	" \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
	"<busconfig>\n"
	"  <type>session</type>\n"
	"  <listen>unix:path="
	+ socket.toUtf8 ()
	+ "</listen>\n"
	  "  <auth>EXTERNAL</auth>\n"
	  "  <policy context=\"default\">\n"
	  "    <allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
	  "    <allow eavesdrop=\"true\"/>\n"
	  "    <allow own=\"*\"/>\n"
	  "  </policy>\n"
	  "</busconfig>\n"
    );
    configFile.close ();
    m_bus->setProgram ("dbus-daemon");
    m_bus->setArguments ({ "--nofork", "--config-file=" + configuration });
    m_bus->start ();

    if (!m_bus->waitForStarted (3000)) {
	// only dbus-broker installed (Fedora 44 GNOME): the engine runs without a bus and loses the media info
	return true;
    }

    for (int waited = 0; waited < 3000 && !QFileInfo::exists (socket); waited += 20) {
	m_bus->waitForReadyRead (20);
    }

    if (!QFileInfo::exists (socket)) {
	error = "the private D-Bus did not come up";

	return false;
    }

    return true;
}

void PreviewRenderer::launch (QSize size) {
    m_output = m_runtime.path () + (running () ? "/live.bmp" : "/preview.png");
    m_gotFrame = false;
    m_askedSize = {};
    m_timelineTold.invalidate ();
    QFile::remove (m_output);
    QFile::remove (m_output + ".partial");

    QProcessEnvironment environment;
    const auto keep = QProcessEnvironment::systemEnvironment ();

    for (const char* name : { "PATH", "HOME", "LD_LIBRARY_PATH" }) {
	if (keep.contains (name)) {
	    environment.insert (name, keep.value (name));
	}
    }

    for (const QString& name : keep.keys ()) {
	if (name.startsWith ("LWE_") && !name.startsWith ("LWE_EDITOR_")) {
	    environment.insert (name, keep.value (name));
	}
    }

    // a tiled buffer only imports on the GPU that made it, a linear one also on another: tiled only when the engine
    // renders on the editor's own GPU
    if (!environment.contains ("LWE_HEADLESS_DEVICE") && !m_renderNode.isEmpty ()) {
	environment.insert ("LWE_HEADLESS_DEVICE", m_renderNode);

	if (!environment.contains ("LWE_DMABUF_TILED")) {
	    environment.insert ("LWE_DMABUF_TILED", "1");
	}
    }

    // no desktop variables: the engine must not reach the user's display, session bus or sound server
    environment.insert ("XDG_SESSION_TYPE", "headless");
    environment.insert ("LWE_SCREENSHOT_STATS", "1");
    environment.insert ("LWE_HEADLESS_CURSOR_FILE", m_runtime.path () + "/cursor");
    environment.insert ("XDG_RUNTIME_DIR", m_runtime.path ());
    environment.insert ("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + m_runtime.path () + "/bus");
    environment.insert ("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent-system-bus");
    environment.insert ("PULSE_SERVER", "unix:/nonexistent-pulse");
    environment.insert ("PIPEWIRE_REMOTE", "/nonexistent-pipewire");

    if (!m_storageFolder.isEmpty ()) {
	environment.insert ("LWE_LOCALSTORAGE_DIR", m_storageFolder);
	environment.insert ("LWE_LOCALSTORAGE_IDENTITY", m_storageIdentity);
    }

    if (m_sequence.active) {
	environment.insert ("LWE_FIXED_TIMESTEP", QString::number (1.0 / m_sequence.fps, 'g', 12));
    }

    m_said.clear ();
    m_process = new QProcess (this);
    m_process->setProcessEnvironment (environment);
    m_process->setWorkingDirectory (QFileInfo (m_engine).absolutePath ());
    m_process->setProcessChannelMode (QProcess::MergedChannels);
    closeDmabuf ();

    int hostEnd = -1;

    if (m_dmabuf && running () && !m_sequence.active
	&& !WallpaperEngine::WebBrowser::IPC::makeDmabufSocketPair (m_dmabufSocket, hostEnd)) {
	m_dmabufSocket = -1;
	hostEnd = -1;
    }

    m_process->setChildProcessModifier ([hostEnd] {
	keepCoreFilesOut ();

	if (hostEnd >= 0) {
	    fcntl (hostEnd, F_SETFD, 0);
	}
    });
    m_process->setProgram (m_engine);
    const bool page = !m_runFolder.empty ();
    QStringList arguments { "--assets-dir",
			    m_assets,
			    "--window",
			    QString ("0x0x%1x%2").arg (size.width ()).arg (size.height ()),
			    "--screenshot",
			    m_sequence.active ? m_sequence.directory + "/frame_%06d.bmp" : m_output,
			    "--screenshot-delay",
			    m_sequence.active ? QString ("1")
				: running ()  ? QString (page ? "2" : "1")
					      : QString::number (std::clamp (m_delayFrames, 1, 5000)) };

    m_mailbox.reset ();

    if (m_sequence.active) {
	arguments << "--screenshot-sequence" << "--screenshot-count" << QString::number (m_sequence.count);
    } else if (running ()) {
	const QString mailbox = m_runtime.path () + "/live.frames";

	QFile::remove (mailbox);
	arguments << "--screenshot-repeat" << "--screenshot-mailbox" << mailbox << "--control-file" << controlFile ();

	if (hostEnd >= 0) {
	    arguments << "--screenshot-dmabuf-fd" << QString::number (hostEnd);
	}
	m_mailbox = std::make_unique<WallpaperEngine::Render::FrameMailboxReader> (mailbox.toStdString ());

	if (m_fpsLimit > 0) {
	    arguments << "--fps" << QString::number (m_fpsLimit);
	}
    }

    if (!page && !m_sequence.active && m_scriptMarks) {
	arguments << "--editor-draw";
    }

    if (!page && !m_sequence.active && m_floor) {
	arguments << "--editor-floor";
    }

    if (!page && !m_sequence.active && !m_timeline.isEmpty ()) {
	arguments << "--timeline" << m_timeline;
    }

    // a page's frames come through shared memory: the headless platform cannot make the dma-buf ones, and the engine
    // would wait six seconds before it found that out
    if (page) {
	arguments << "--web-frames" << "shm";
    }

    for (auto it = m_properties.constBegin (); it != m_properties.constEnd (); ++it) {
	arguments << "--set-property" << it.key () + "=" + it.value ();
    }

    arguments << (page ? QString::fromStdString (m_runFolder.string ()) : m_stage.path ());
    m_process->setArguments (arguments);

    m_process->start ();

    if (hostEnd >= 0) {
	close (hostEnd);
    }

    m_waited = 0;
    m_poll.setInterval (running () ? 8 : POLL_MS);
    m_poll.start ();
}

QString PreviewRenderer::controlFile () const { return m_runtime.path () + "/lwe-control"; }

bool PreviewRenderer::resizeLive (const QSize size) {
    if (!size.isValid ()) {
	return false;
    }

    m_askedSize = size;

    return tellLive ();
}

bool PreviewRenderer::setTimeline (const QString& value) {
    if (value == m_timeline) {
	return true;
    }

    m_timeline = value;
    m_timelineTold.start ();

    return tellLive ();
}

bool PreviewRenderer::tellLive () {
    if (!m_live || !m_gotFrame || !m_runFolder.empty () || m_sequence.active || m_process == nullptr
	|| m_process->state () != QProcess::Running) {
	return false;
    }

    constexpr int UNREAD_MS = 250;
    const QString target = controlFile ();
    const QString partial = target + ".partial";
    QString lines;

    if (m_askedSize.isValid ()) {
	lines += QString ("window-size=%1x%2\n").arg (m_askedSize.width ()).arg (m_askedSize.height ());
    }

    if (m_timelineTold.isValid () && m_timelineTold.elapsed () < UNREAD_MS) {
	lines += "timeline=" + (m_timeline.isEmpty () ? QString ("off") : m_timeline) + "\n";
    }

    {
	QFile file (partial);

	if (!file.open (QIODevice::WriteOnly | QIODevice::Truncate)) {
	    return false;
	}

	file.write (lines.toUtf8 ());
    }

    if (!QFile::remove (target) && QFile::exists (target)) {
	return false;
    }

    if (!QFile::rename (partial, target)) {
	return false;
    }

    return kill (static_cast<pid_t> (m_process->processId ()), SIGUSR1) == 0;
}

void PreviewRenderer::noteFrame () {
    if (!std::exchange (m_gotFrame, true)) {
	emit started ();
    }
}

void PreviewRenderer::hear () {
    if (m_process != nullptr && m_process->bytesAvailable () > 0) {
	m_said = (m_said + m_process->readAll ()).right (4000);
    }
}

QString PreviewRenderer::lastWords () {
    hear ();

    return QString::fromUtf8 (m_said).right (800);
}

void PreviewRenderer::poll () {
    m_waited += m_poll.interval ();

    // a live engine prints for hours, what nobody reads is kept in memory
    hear ();

    if (m_sequence.active) {
	pollSequence ();

	return;
    }

    const QFileInfo done (m_output);

    if (running ()) {
	std::vector<uint8_t> pixels;
	int width = 0;
	int height = 0;
	uint64_t frame = 0;

	if (m_dmabufSocket >= 0) {
	    bool closed = false;

	    if (auto picture
		= WallpaperEngine::WebBrowser::IPC::receiveLatestDmabufFrame (m_dmabufSocket, 16384, 16384, closed)) {
		noteFrame ();
		emit dmabufFrame (*picture);
	    }
	}

	if (m_mailbox != nullptr && m_mailbox->read (pixels, width, height, frame)) {
	    QImage image (width, height, QImage::Format_RGB32);

	    std::memcpy (
		image.bits (), pixels.data (), std::min (pixels.size (), static_cast<size_t> (image.sizeInBytes ()))
	    );
	    noteFrame ();
	    emit rendered (image);
	}

	if (m_process != nullptr && m_process->state () == QProcess::NotRunning) {
	    finish ({}, "the engine ended: " + lastWords ());
	} else if (!m_gotFrame && m_waited >= (m_runFolder.empty () ? TIMEOUT_MS : 3 * TIMEOUT_MS)) {
	    finish ({}, "the live preview timed out:\n" + lastWords ());
	}

	return;
    }

    if (done.exists () && done.size () > 0) {
	QImage image (m_output);

	if (!image.isNull ()) {
	    finish (image, {});

	    return;
	}
    }

    if (m_process->state () == QProcess::NotRunning) {
	finish ({}, "the engine ended without a picture:\n" + lastWords ());
    } else if (m_waited >= TIMEOUT_MS) {
	finish ({}, "the preview timed out:\n" + lastWords ());
    }
}

void PreviewRenderer::renderSequence (
    const ProjectBuilder& project, const std::optional<std::filesystem::path>& folder, QSize size,
    const QString& directory, int count, int fps
) {
    stop ();

    QString error;

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit sequenceFinished (false, missing);

	return;
    }

    if (count < 1 || fps < 1 || size.width () < 16 || size.height () < 16) {
	emit sequenceFinished (false, "nothing to render");

	return;
    }

    // frames of an earlier export would be taken for this one's
    QDir frames (directory);

    for (const QString& name : frames.entryList ({ "frame_*.bmp*" }, QDir::Files)) {
	frames.remove (name);
    }

    if (!stage (project, folder, error, true) || !startBus (error)) {
	emit sequenceFinished (false, error);

	return;
    }

    m_sequence.active = true;
    m_sequence.directory = directory;
    m_sequence.count = count;
    m_sequence.fps = fps;
    m_sequence.done = 0;
    launch (size);
    emit sequenceProgress (0, count);
}

void PreviewRenderer::cancelSequence () {
    if (!m_sequence.active) {
	return;
    }

    m_sequence.active = false;
    stop ();
}

void PreviewRenderer::pollSequence () {
    bool moved = false;

    // put together, the folder can have a "%2" in its own name
    const auto written = [this] {
	return m_sequence.done < m_sequence.count
	    && QFileInfo::exists (
		   m_sequence.directory + "/frame_" + QString::number (m_sequence.done).rightJustified (6, '0') + ".bmp"
	    );
    };

    while (written ()) {
	m_sequence.done++;
	moved = true;
    }

    if (moved) {
	m_waited = 0;
	emit sequenceProgress (m_sequence.done, m_sequence.count);
    }

    const bool ended = m_process == nullptr || m_process->state () == QProcess::NotRunning;

    if (ended) {
	while (written ()) {
	    m_sequence.done++;
	}

	if (m_sequence.done >= m_sequence.count) {
	    endSequence (true, {});
	} else {
	    endSequence (
		false,
		QString ("the engine ended after %1 of %2 pictures:\n").arg (m_sequence.done).arg (m_sequence.count)
		    + lastWords ()
	    );
	}

	return;
    }

    if (m_waited >= 120000) {
	endSequence (false, "the engine made no picture for two minutes:\n" + lastWords ());
    }
}

void PreviewRenderer::endSequence (bool ok, const QString& message) {
    m_poll.stop ();
    m_sequence.active = false;

    if (m_process != nullptr) {
	QProcess* process = m_process;

	m_process = nullptr;
	process->kill ();
	process->waitForFinished (3000);
	process->deleteLater ();
    }

    emit sequenceFinished (ok, message);

    if (m_hasPending && m_pendingProject) {
	m_hasPending = false;

	const ProjectBuilder project = std::move (*m_pendingProject);

	m_pendingProject.reset ();
	render (project, m_pendingFolder, m_pendingSize);
    }
}

PreviewRenderer::EngineStats PreviewRenderer::engineStats () const {
    EngineStats stats;
    QFile file (m_output + ".stats");

    if (m_output.isEmpty () || !file.open (QIODevice::ReadOnly)) {
	return stats;
    }

    const auto document = QJsonDocument::fromJson (file.readAll ());

    if (!document.isObject () || !document.object ().contains ("draws")) {
	return stats;
    }

    stats.valid = true;
    stats.draws = static_cast<quint64> (document.object ().value ("draws").toDouble ());
    stats.primitives = static_cast<quint64> (document.object ().value ("primitives").toDouble ());
    stats.programs = static_cast<quint64> (document.object ().value ("programs").toDouble ());
    stats.copies = static_cast<quint64> (document.object ().value ("copies").toDouble ());
    stats.targetChanges = static_cast<quint64> (document.object ().value ("targetChanges").toDouble ());
    stats.particles = static_cast<quint64> (document.object ().value ("particles").toDouble ());
    stats.particleCapacity = static_cast<quint64> (document.object ().value ("particleCapacity").toDouble ());
    stats.particleBytes = static_cast<quint64> (document.object ().value ("particleBytes").toDouble ());
    stats.particleMilliseconds = document.object ().value ("particleMs").toDouble ();
    stats.scriptMilliseconds = document.object ().value ("scriptMs").toDouble ();
    stats.clippingPasses = static_cast<quint64> (document.object ().value ("clippingPasses").toDouble ());

    for (const auto& entry : document.object ().value ("particleBoxes").toArray ()) {
	const QJsonArray numbers = entry.toArray ();
	EngineStats::ParticleBox box;

	if (numbers.size () != 7) {
	    continue;
	}

	box.layer = numbers[0].toInt (-1);

	for (int axis = 0; axis < 3; axis++) {
	    box.low[static_cast<size_t> (axis)] = numbers[1 + axis].toDouble ();
	    box.high[static_cast<size_t> (axis)] = numbers[4 + axis].toDouble ();
	}

	stats.particleBoxes.push_back (box);
    }

    return stats;
}

void PreviewRenderer::finish (const QImage& image, const QString& error) {
    m_poll.stop ();

    QProcess* process = m_process;

    m_process = nullptr;
    process->kill ();
    process->waitForFinished (3000);
    process->deleteLater ();

    if (error.isEmpty ()) {
	emit rendered (image);
    } else {
	emit failed (error);
    }

    if (m_hasPending && m_pendingProject) {
	m_hasPending = false;

	const ProjectBuilder project = std::move (*m_pendingProject);

	m_pendingProject.reset ();
	render (project, m_pendingFolder, m_pendingSize);
    }
}
}
