#include "ExportVideoDialog.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "PreviewRenderer.h"

using namespace WallpaperEngine::Editor;

namespace Editor {
namespace {
    QString frameName (const QString& directory, int index, const char* extension = "bmp") {
	// put together, a folder can have a "%2" in its own name
	return directory + "/frame_" + QString::number (index).rightJustified (6, '0') + "." + extension;
    }

    QString cacheRoot () {
	QString root = QStandardPaths::writableLocation (QStandardPaths::CacheLocation);

	if (root.isEmpty ()) {
	    root = QDir::tempPath () + "/lwe-editor-cache";
	}

	return root + "/export-frames";
    }

    // what ffmpeg says without the "key=value" lines of its progress
    QString messagesIn (const QByteArray& log) {
	static const QRegularExpression progress ("^[a-z0-9_]+=");
	QStringList lines;

	for (const QString& line : QString::fromUtf8 (log).split ('\n', Qt::SkipEmptyParts)) {
	    if (!progress.match (line).hasMatch ()) {
		lines << line.trimmed ();
	    }
	}

	return lines.join ('\n');
    }
}

QString ExportVideoDialog::findFfmpeg () {
    const QString chosen = editorSettings ().value ("externalpathffmpeg").toString ();

    if (!chosen.isEmpty () && QFileInfo (chosen).isExecutable ()) {
	return chosen;
    }

    if (const QString found = QStandardPaths::findExecutable ("ffmpeg"); !found.isEmpty ()) {
	return found;
    }

    const QString data = qEnvironmentVariable ("XDG_DATA_HOME", QDir::homePath () + "/.local/share");
    const QString downloaded = data + "/we-manager/ffmpeg/ffmpeg";

    return QFileInfo (downloaded).isExecutable () ? downloaded : QString ();
}

void ExportVideoDialog::rememberFfmpeg (const QString& path) {
    editorSettings ().setValue ("externalpathffmpeg", path);
}

ExportVideoDialog::ExportVideoDialog (PreviewRenderer* renderer, Starter start, QSize sceneSize, QWidget* parent) :
    QDialog (parent), m_renderer (renderer), m_start (std::move (start)), m_sceneSize (sceneSize) {
    setWindowTitle ("Export");
    setMinimumWidth (460);

    auto* column = new QVBoxLayout (this);

    m_pages = new QStackedWidget;
    column->addWidget (m_pages);

    auto* form = new QWidget;
    auto* formLayout = new QVBoxLayout (form);
    auto* hint = new QLabel (
	"This tool allows you to export a video without audio or interactive elements of the wallpaper.<br/><br/>If "
	"you want to record audio or "
	"interactive elements as well please follow this guide: <a "
	"href='https://help.wallpaperengine.io/functionality/export.html'>help.wallpaperengine.io</a>."
    );

    hint->setWordWrap (true);
    hint->setOpenExternalLinks (true);
    hint->setStyleSheet ("background: #2a2650; padding: 10px; border: 1px solid #4b42a8;");
    formLayout->addWidget (hint);

    auto* fields = new QFormLayout;

    m_format = new QComboBox;

    for (const auto& format : VideoExport::formats ()) {
	m_format->addItem (QString::fromStdString (format.label), QString::fromStdString (format.value));
    }

    m_width = intSpin (16, 16384);
    m_height = intSpin (16, 16384);
    m_fps = intSpin (1, 240);
    m_bitrate = intSpin (1000, 2000000000);
    m_bitrate->setSingleStep (500000);
    m_duration = doubleSpin (0.05, 3600.0, 2);
    m_blend = doubleSpin (0.0, 3600.0, 2);
    fields->addRow ("Format", m_format);
    fields->addRow ("Width", m_width);
    fields->addRow ("Height", m_height);
    fields->addRow ("FPS", m_fps);

    auto* bitrateLabel = new QLabel ("Bitrate");

    fields->addRow (bitrateLabel, m_bitrate);
    fields->addRow ("Duration (Seconds)", m_duration);
    fields->addRow ("Blend time (Seconds)", m_blend);
    formLayout->addLayout (fields);

    const auto bitrateMatters = [this, bitrateLabel] {
	const QString format = m_format->currentData ().toString ();
	const bool shown
	    = !(format == "ffmpeg_avi_raw" || format == "ffmpeg_avi_yuv422" || format == "ffmpeg_avi_yuv420"
		|| format == "ffmpeg_gif" || format == "png");

	bitrateLabel->setVisible (shown);
	m_bitrate->setVisible (shown);
    };

    connect (m_format, &QComboBox::currentIndexChanged, this, bitrateMatters);

    auto* buttons = new QHBoxLayout;
    auto* exportButton = new QPushButton ("Export");
    auto* closeButton = new QPushButton ("Cancel");

    exportButton->setProperty ("primary", true);
    exportButton->setDefault (true);
    buttons->addStretch (1);
    buttons->addWidget (exportButton);
    buttons->addWidget (closeButton);
    formLayout->addLayout (buttons);
    m_pages->addWidget (form);

    auto* progress = new QWidget;
    auto* progressLayout = new QVBoxLayout (progress);

    m_state = new QLabel ("Exporting video...");
    m_state->setWordWrap (true);
    m_bar = new QProgressBar;
    m_bar->setRange (0, 100);
    m_cancel = new QPushButton ("Cancel");
    progressLayout->addWidget (m_state);
    progressLayout->addWidget (m_bar);

    auto* progressButtons = new QHBoxLayout;

    progressButtons->addStretch (1);
    progressButtons->addWidget (m_cancel);
    progressLayout->addLayout (progressButtons);
    m_pages->addWidget (progress);

    QSettings settings = editorSettings ();
    VideoExport::Settings last;

    last.format = settings.value ("export/format", "mp4_h264").toString ().toStdString ();
    last.width = settings.value ("export/width", 1920).toInt ();
    last.height = settings.value ("export/height", 1080).toInt ();
    last.fps = settings.value ("export/fps", 30).toInt ();
    last.bitrate = settings.value ("export/bitrate", 8000000).toInt ();
    last.duration = settings.value ("export/duration", 5.0).toDouble ();
    last.blend = settings.value ("export/blend", 1.0).toDouble ();

    if (sceneSize.isValid ()
	&& QSize (settings.value ("export/sceneWidth", 0).toInt (), settings.value ("export/sceneHeight", 0).toInt ())
	    != sceneSize) {
	last.width = sceneSize.width ();
	last.height = sceneSize.height ();
    }

    setSettings (last);
    bitrateMatters ();

    connect (exportButton, &QPushButton::clicked, this, &ExportVideoDialog::exportClicked);
    connect (closeButton, &QPushButton::clicked, this, &QDialog::reject);
    connect (m_cancel, &QPushButton::clicked, this, &ExportVideoDialog::cancel);
    connect (m_renderer, &PreviewRenderer::sequenceProgress, this, [this] (int done, int total) {
	if (m_busy && total > 0) {
	    showProgress (done * 70 / total, QString ("Exporting video... picture %1 of %2").arg (done).arg (total));
	}
    });
    connect (m_renderer, &PreviewRenderer::sequenceFinished, this, [this] (bool ok, const QString& text) {
	if (m_busy) {
	    framesDone (ok, text);
	}
    });
}

ExportVideoDialog::~ExportVideoDialog () {
    if (m_busy) {
	cancel ();
    }
}

VideoExport::Settings ExportVideoDialog::settings () const {
    VideoExport::Settings settings;

    settings.format = m_format->currentData ().toString ().toStdString ();
    settings.width = m_width->value ();
    settings.height = m_height->value ();
    settings.fps = m_fps->value ();
    settings.bitrate = m_bitrate->value ();
    settings.duration = m_duration->value ();
    settings.blend = m_blend->value ();

    return settings;
}

void ExportVideoDialog::setSettings (const VideoExport::Settings& settings) {
    const int format = m_format->findData (QString::fromStdString (settings.format));

    m_format->setCurrentIndex (format >= 0 ? format : 0);
    m_width->setValue (settings.width);
    m_height->setValue (settings.height);
    m_fps->setValue (settings.fps);
    m_bitrate->setValue (settings.bitrate);
    m_duration->setValue (settings.duration);
    m_blend->setValue (settings.blend);
}

void ExportVideoDialog::saveSettings () const {
    QSettings settings = editorSettings ();
    const auto current = this->settings ();

    settings.setValue ("export/format", QString::fromStdString (current.format));
    settings.setValue ("export/width", current.width);
    settings.setValue ("export/height", current.height);
    settings.setValue ("export/fps", current.fps);
    settings.setValue ("export/bitrate", current.bitrate);
    settings.setValue ("export/duration", current.duration);
    settings.setValue ("export/blend", current.blend);
    settings.setValue ("export/sceneWidth", m_sceneSize.width ());
    settings.setValue ("export/sceneHeight", m_sceneSize.height ());
}

QString ExportVideoDialog::framesFolder () {
    return cacheRoot () + "/" + QString::number (QCoreApplication::applicationPid ());
}

void ExportVideoDialog::exportClicked () {
    const auto current = settings ();
    const auto mayReplace = [this] (const QString& what) {
	return QMessageBox::question (this, "Export", what + "\nDo you want to replace it?") == QMessageBox::Yes;
    };

    if (const std::string problem = VideoExport::problem (current); !problem.empty ()) {
	QMessageBox::warning (this, "Export", QString::fromStdString (problem));

	return;
    }

    const VideoExport::Format* format = VideoExport::findFormat (current.format);
    QString output;

    if (current.format == "png") {
	output = QFileDialog::getExistingDirectory (this, "Export the pictures into which folder?");

	if (!output.isEmpty () && QFileInfo::exists (frameName (output, 0, "png"))
	    && !mayReplace ("This folder has the pictures of an earlier export.")) {
	    return;
	}
    } else {
	const QString extension = QString::fromStdString (format->extension);

	output = QFileDialog::getSaveFileName (
	    this, "Export", "wallpaper." + extension,
	    QString ("%1 (*.%2)").arg (QString::fromStdString (format->label), extension)
	);

	if (!output.isEmpty () && QFileInfo (output).suffix ().compare (extension, Qt::CaseInsensitive) != 0) {
	    output += "." + extension;

	    // the file dialog asked for the name without the ending
	    if (QFileInfo::exists (output) && !mayReplace (QFileInfo (output).fileName () + " already exists.")) {
		return;
	    }
	}
    }

    if (output.isEmpty ()) {
	return;
    }

    if (current.format != "png" && findFfmpeg ().isEmpty ()) {
	const QString chosen = QFileDialog::getOpenFileName (
	    this, "FFmpeg is needed to encode the video: choose its program", QDir::homePath ()
	);

	if (chosen.isEmpty () || !QFileInfo (chosen).isExecutable ()) {
	    return;
	}

	rememberFfmpeg (chosen);
    }

    run (output);
}

void ExportVideoDialog::run (const QString& output) {
    m_settings = settings ();
    m_output = output;
    m_ok = false;
    m_cancelled = false;
    m_message.clear ();
    saveSettings ();

    if (const std::string problem = VideoExport::problem (m_settings); !problem.empty ()) {
	finish (false, QString::fromStdString (problem));

	return;
    }

    m_ffmpegPath.clear ();

    if (m_settings.format != "png") {
	m_ffmpegPath = findFfmpeg ();

	if (m_ffmpegPath.isEmpty ()) {
	    finish (false, "ffmpeg was not found: choose its program once (File > Export), or install it");

	    return;
	}
    }

    // what an editor that was killed during its export left behind can be some GB
    for (const QFileInfo& left : QDir (cacheRoot ()).entryInfoList (QDir::Dirs | QDir::NoDotAndDotDot)) {
	if (left.lastModified () < QDateTime::currentDateTime ().addDays (-1)) {
	    QDir (left.filePath ()).removeRecursively ();
	}
    }

    m_framesDir = framesFolder ();
    QDir (m_framesDir).removeRecursively ();

    if (!QDir ().mkpath (m_framesDir)) {
	finish (false, "cannot make the folder for the pictures: " + m_framesDir);

	return;
    }

    m_busy = true;
    m_pages->setCurrentIndex (1);
    showProgress (0, "Exporting video...");
    m_start (
	QSize (m_settings.width, m_settings.height), m_framesDir,
	VideoExport::frameCount (m_settings) + VideoExport::blendFrameCount (m_settings), m_settings.fps
    );
}

void ExportVideoDialog::showProgress (int percent, const QString& text) {
    m_bar->setValue (std::clamp (percent, 0, 100));
    m_state->setText (text);
    QCoreApplication::processEvents ();
}

void ExportVideoDialog::framesDone (bool ok, const QString& text) {
    if (m_cancelled) {
	return;
    }

    if (!ok) {
	finish (false, text.isEmpty () ? QString ("Failed encoding video frame.") : text);

	return;
    }

    blendFrames ();
}

void ExportVideoDialog::blendFrames () {
    const int total = VideoExport::frameCount (m_settings);
    const int blend = VideoExport::blendFrameCount (m_settings);

    for (int i = 0; i < blend && !m_cancelled; i++) {
	QImage early (frameName (m_framesDir, i));
	QImage after (frameName (m_framesDir, total + i));

	if (early.isNull () || after.isNull () || early.size () != after.size ()) {
	    finish (false, QString ("Failed encoding video frame %1.").arg (i));

	    return;
	}

	early = early.convertToFormat (QImage::Format_RGB888);
	after = after.convertToFormat (QImage::Format_RGB888);

	const double weight = VideoExport::blendWeight (i, blend);

	for (int y = 0; y < early.height (); y++) {
	    VideoExport::mixSamples (
		after.constScanLine (y), early.constScanLine (y), early.scanLine (y),
		static_cast<size_t> (early.width ()) * 3, weight
	    );
	}

	if (!early.save (frameName (m_framesDir, i), "BMP")) {
	    finish (false, QString ("Failed encoding video frame %1.").arg (i));

	    return;
	}

	QFile::remove (frameName (m_framesDir, total + i));

	if (i % 4 == 0) {
	    showProgress (
		70 + i * 10 / std::max (1, blend),
		QString ("Blending the end into the start... %1 of %2").arg (i + 1).arg (blend)
	    );
	}
    }

    if (m_cancelled) {
	return;
    }

    encode ();
}

void ExportVideoDialog::encode () {
    const int total = VideoExport::frameCount (m_settings);

    if (m_settings.format == "png") {
	const bool over = QFileInfo::exists (frameName (m_output, 0, "png"));

	QDir (m_output).mkpath (".");

	for (int i = 0; i < total && !m_cancelled; i++) {
	    if (!QImage (frameName (m_framesDir, i)).save (frameName (m_output, i, "png"), "PNG")) {
		finish (false, QString ("Failed encoding video frame %1.").arg (i));

		return;
	    }

	    if (i % 4 == 0) {
		showProgress (
		    80 + i * 20 / total, QString ("Writing the pictures... %1 of %2").arg (i + 1).arg (total)
		);
	    }
	}

	if (!m_cancelled) {
	    // a longer export that is replaced has more of them
	    for (int i = total; over && QFile::remove (frameName (m_output, i, "png")); i++) { }

	    finish (true, QString ("%1 pictures were written to %2").arg (total).arg (m_output));
	}

	return;
    }

    QProcess probe;

    probe.start (m_ffmpegPath, { "-hide_banner", "-encoders" });
    probe.waitForFinished (15000);

    const std::string encoder = VideoExport::pickEncoder (
	m_settings.format, VideoExport::parseEncoderList (probe.readAllStandardOutput ().toStdString ())
    );

    if (encoder.empty ()) {
	finish (false, "Unable to encode video format. This ffmpeg has no encoder for it.");

	return;
    }

    // an earlier video of this name stays until the new one is done
    const QFileInfo wanted (m_output);

    m_partial = wanted.path () + "/." + wanted.completeBaseName () + ".part." + wanted.suffix ();
    QFile::remove (m_partial);

    // ffmpeg reads a "%" of the folder's own name as another number
    const QString frames = QString (m_framesDir).replace ('%', "%%") + "/frame_%06d.bmp";
    std::vector<std::string> arguments
	= VideoExport::ffmpegArguments (m_settings, encoder, frames.toStdString (), total, m_partial.toStdString ());
    QStringList list { "-progress", "pipe:1", "-nostats" };

    for (const std::string& argument : arguments) {
	list << QString::fromStdString (argument);
    }

    m_ffmpeg = new QProcess (this);
    m_ffmpeg->setProcessChannelMode (QProcess::MergedChannels);
    m_log.clear ();
    connect (m_ffmpeg, &QProcess::readyRead, this, [this, total] {
	static const QByteArray key = "frame=";
	const QByteArray read = m_ffmpeg->readAll ();

	m_log = (m_log + read).right (8000);

	for (const QByteArray& line : read.split ('\n')) {
	    if (line.startsWith (key)) {
		const int done = line.mid (key.size ()).trimmed ().toInt ();

		showProgress (
		    80 + done * 20 / std::max (1, total), QString ("Encoding... %1 of %2").arg (done).arg (total)
		);
	    }
	}
    });
    connect (m_ffmpeg, &QProcess::finished, this, [this] (int code, QProcess::ExitStatus status) {
	if (m_cancelled) {
	    return;
	}

	m_log += m_ffmpeg->readAll ();
	m_ffmpeg->deleteLater ();
	m_ffmpeg = nullptr;

	if (status != QProcess::NormalExit || code != 0 || !QFileInfo::exists (m_partial)) {
	    finish (false, "Failed encoding video frame.\n" + messagesIn (m_log).right (600));

	    return;
	}

	std::error_code failure;

	std::filesystem::rename (m_partial.toStdString (), m_output.toStdString (), failure);
	finish (
	    !failure,
	    (failure ? QString ("The video could not be written to ") : QString ("The video was written to "))
		+ m_output
	);
    });
    m_ffmpeg->start (m_ffmpegPath, list);

    if (!m_ffmpeg->waitForStarted (5000)) {
	finish (false, "ffmpeg could not be started: " + m_ffmpegPath);
    }
}

void ExportVideoDialog::finish (bool ok, const QString& message) {
    m_busy = false;
    m_ok = ok;
    m_message = message;

    if (m_ffmpeg != nullptr) {
	m_ffmpeg->kill ();
	m_ffmpeg->waitForFinished (2000);
	m_ffmpeg->deleteLater ();
	m_ffmpeg = nullptr;
    }

    if (!m_framesDir.isEmpty ()) {
	QDir (m_framesDir).removeRecursively ();
    }

    if (!m_partial.isEmpty ()) {
	QFile::remove (std::exchange (m_partial, {}));
    }

    m_pages->setCurrentIndex (0);
    emit finished (ok, message);

    if (ok) {
	accept ();
    } else if (!m_cancelled && isVisible ()) {
	QMessageBox::warning (this, "Export", message);
    }
}

void ExportVideoDialog::reject () {
    if (m_busy) {
	cancel ();

	return;
    }

    QDialog::reject ();
}

void ExportVideoDialog::cancel () {
    if (!m_busy) {
	QDialog::reject ();

	return;
    }

    m_cancelled = true;
    m_renderer->cancelSequence ();

    if (m_ffmpeg != nullptr) {
	m_ffmpeg->kill ();
    }

    m_busy = false;
    finish (false, "Cancelled");
}
}
