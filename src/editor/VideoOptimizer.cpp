#include "VideoOptimizer.h"

#include "EditorHelpers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include <memory>

namespace Editor {
namespace {
    QJsonObject errorObject (const QString& message) { return { { "event", "error" }, { "message", message } }; }

    QJsonObject firstObject (const QByteArray& output) {
	for (const QByteArray& line : output.split ('\n')) {
	    const auto document = QJsonDocument::fromJson (line.trimmed ());

	    if (document.isObject ()) {
		return document.object ();
	    }
	}

	return {};
    }
}

VideoOptimizer::VideoOptimizer (QObject* parent) : QObject (parent) { }

VideoOptimizer::~VideoOptimizer () {
    blockSignals (true);

    for (QProcess* process : { m_encode, m_statusProcess, m_download }) {
	if (process == nullptr) {
	    continue;
	}

	// asked first, so that it takes its ffmpeg along
	process->terminate ();

	if (!process->waitForFinished (3000)) {
	    process->kill ();
	    process->waitForFinished (2000);
	}
    }
}

QStringList VideoOptimizer::searchPaths () {
    QStringList paths;
    const QString environment = qEnvironmentVariable ("LWE_VIDEO_OPTIMIZER");
    const QString app = QCoreApplication::applicationDirPath ();
    const QString home = QDir::homePath ();

    if (!environment.isEmpty ()) {
	paths << environment;
    }

    const QString dataHome = qEnvironmentVariable ("XDG_DATA_HOME").isEmpty () ? home + "/.local/share"
									       : qEnvironmentVariable ("XDG_DATA_HOME");

    paths << dataHome + "/we-manager/tools/video-optimize-cli.mjs"
	  << home + "/.var/app/io.github.WallpaperEngineLover.we_manager/data/we-manager/tools/video-optimize-cli.mjs";
    paths << app + "/video-optimize-cli.mjs" << app + "/../share/we-manager/video-optimize-cli.mjs"
	  << QDir::cleanPath (app + "/../../../we_manager/out/cli/video-optimize-cli.mjs");

    return paths;
}

QString VideoOptimizer::script () {
    for (const QString& path : searchPaths ()) {
	if (QFileInfo::exists (path)) {
	    return QDir::cleanPath (path);
	}
    }

    return {};
}

QString VideoOptimizer::node () { return QStandardPaths::findExecutable ("node"); }

QString VideoOptimizer::problem () const {
    if (node ().isEmpty ()) {
	return "node is not installed (we_manager's video tools run on it)";
    }

    if (script ().isEmpty ()) {
	return "we_manager's video tools were not found: start we_manager once (it puts them in "
	       "~/.local/share/we-manager/tools), or build them with "
	       "`npm run build:video-cli` in we_manager; LWE_VIDEO_OPTIMIZER names the file";
    }

    return {};
}

QProcessEnvironment VideoOptimizer::environment () {
    auto environment = QProcessEnvironment::systemEnvironment ();

    if (!environment.contains ("WE_VIDEO_TOOLS_DATA")) {
	environment.insert ("WE_VIDEO_TOOLS_DATA", dataRoot () + "/editor/video-tools");
    }

    return environment;
}

QJsonObject VideoOptimizer::runQuick (const QStringList& arguments, int timeoutMs) const {
    if (const QString missing = problem (); !missing.isEmpty ()) {
	return errorObject (missing);
    }

    QProcess process;

    process.setProcessEnvironment (environment ());
    process.setProcessChannelMode (QProcess::SeparateChannels);
    process.start (node (), QStringList { script () } + arguments);

    if (!process.waitForStarted (5000)) {
	return errorObject ("node could not be started");
    }

    if (!process.waitForFinished (timeoutMs)) {
	process.kill ();

	return errorObject ("the video tools did not answer in time");
    }

    const QJsonObject answer = firstObject (process.readAllStandardOutput ());

    return answer.isEmpty ()
	? errorObject (
	      "no answer from the video tools: " + QString::fromUtf8 (process.readAllStandardError ()).right (300)
	  )
	: answer;
}

QJsonObject VideoOptimizer::describe () {
    if (m_description.isEmpty ()) {
	const QJsonObject answer = runQuick ({ "describe" }, 15000);

	if (answer.value ("event") == "describe") {
	    m_description = answer;
	}

	return answer;
    }

    return m_description;
}

QJsonObject VideoOptimizer::probe (const QString& file) { return runQuick ({ "probe", file }, 60000); }

QJsonObject VideoOptimizer::plan (const QString& file, const QJsonObject& settings) {
    return runQuick (
	{ "plan", file, QString::fromUtf8 (QJsonDocument (settings).toJson (QJsonDocument::Compact)) }, 60000
    );
}

QJsonObject VideoOptimizer::check (const QString& file, const QJsonObject& options) {
    return runQuick (
	{ "check", file, QString::fromUtf8 (QJsonDocument (options).toJson (QJsonDocument::Compact)) }, 60000
    );
}

void VideoOptimizer::requestStatus () {
    if (!m_status.isEmpty ()) {
	emit statusReady (m_status);

	return;
    }

    if (m_statusProcess != nullptr) {
	return;
    }

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit statusReady (errorObject (missing));

	return;
    }

    m_statusProcess = new QProcess (this);
    m_statusProcess->setProcessEnvironment (environment ());
    connect (m_statusProcess, &QProcess::finished, this, [this] {
	const QJsonObject answer = firstObject (m_statusProcess->readAllStandardOutput ());

	m_statusProcess->deleteLater ();
	m_statusProcess = nullptr;

	if (answer.value ("event") == "status") {
	    m_status = answer;
	}

	emit statusReady (answer.isEmpty () ? errorObject ("the encoder check gave no answer") : answer);
    });
    // a process that never started has no `finished`
    connect (m_statusProcess, &QProcess::errorOccurred, this, [this] (QProcess::ProcessError error) {
	if (error == QProcess::FailedToStart) {
	    m_statusProcess->deleteLater ();
	    m_statusProcess = nullptr;
	    emit statusReady (errorObject ("node could not be started"));
	}
    });
    m_statusProcess->start (node (), { script (), "status" });
}

void VideoOptimizer::downloadFfmpeg () {
    if (m_download != nullptr) {
	return;
    }

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit downloadFinished (false, missing);

	return;
    }

    m_downloadBuffer.clear ();
    m_download = new QProcess (this);
    m_download->setProcessEnvironment (environment ());

    auto lastError = std::make_shared<QString> ();
    auto finishedOk = std::make_shared<bool> (false);
    const auto read = [this, lastError, finishedOk] {
	m_downloadBuffer += m_download->readAllStandardOutput ();

	int end;

	while ((end = m_downloadBuffer.indexOf ('\n')) >= 0) {
	    const auto document = QJsonDocument::fromJson (m_downloadBuffer.left (end));

	    m_downloadBuffer.remove (0, end + 1);

	    if (!document.isObject ()) {
		continue;
	    }

	    const QString event = document.object ().value ("event").toString ();

	    if (event == "progress") {
		if (document.object ().value ("stage").toString () == "error") {
		    *lastError = document.object ().value ("message").toString ();
		}

		emit downloadProgress (
		    document.object ().value ("percentage").toInt (), document.object ().value ("message").toString ()
		);
	    } else if (event == "finished") {
		*finishedOk = true;
	    } else if (event == "error") {
		*lastError = document.object ().value ("message").toString ();
	    }
	}
    };

    connect (m_download, &QProcess::readyReadStandardOutput, this, read);
    connect (m_download, &QProcess::finished, this, [this, read, lastError, finishedOk] {
	read ();
	m_download->deleteLater ();
	m_download = nullptr;
	m_status = QJsonObject ();
	emit downloadFinished (
	    *finishedOk,
	    *finishedOk ? QString () : (lastError->isEmpty () ? QString ("the download did not finish") : *lastError)
	);
    });
    connect (m_download, &QProcess::errorOccurred, this, [this] (QProcess::ProcessError error) {
	if (error == QProcess::FailedToStart) {
	    m_download->deleteLater ();
	    m_download = nullptr;
	    emit downloadFinished (false, "node could not be started");
	}
    });
    m_download->start (node (), { script (), "download-ffmpeg" });
}

void VideoOptimizer::optimize (const QString& folder, const QJsonObject& options, const QJsonObject& settings) {
    if (m_encode != nullptr) {
	emit failed ("an optimization is already running");

	return;
    }

    if (const QString missing = problem (); !missing.isEmpty ()) {
	emit failed (missing);

	return;
    }

    m_gotResult = false;
    m_gotFinished = false;
    m_cancelled = false;
    m_lastError.clear ();
    m_buffer.clear ();
    m_encode = new QProcess (this);
    m_encode->setProcessEnvironment (environment ());
    connect (m_encode, &QProcess::readyReadStandardOutput, this, &VideoOptimizer::readEncode);
    connect (m_encode, &QProcess::finished, this, [this] {
	readEncode ();
	endEncode (
	    m_gotFinished ? QString ()
			  : (m_lastError.isEmpty ()
				 ? QString (m_cancelled ? "cancelled" : "the optimization ended without a result")
				 : m_lastError)
	);
    });
    connect (m_encode, &QProcess::errorOccurred, this, [this] (QProcess::ProcessError error) {
	if (error == QProcess::FailedToStart) {
	    endEncode ("node could not be started");
	}
    });
    m_encode->start (
	node (),
	{ script (), "optimize", folder, QString::fromUtf8 (QJsonDocument (options).toJson (QJsonDocument::Compact)),
	  QString::fromUtf8 (QJsonDocument (settings).toJson (QJsonDocument::Compact)) }
    );
}

void VideoOptimizer::readEncode () {
    if (m_encode == nullptr) {
	return;
    }

    m_buffer += m_encode->readAllStandardOutput ();

    int end;

    while ((end = m_buffer.indexOf ('\n')) >= 0) {
	const QByteArray line = m_buffer.left (end);

	m_buffer.remove (0, end + 1);

	const auto document = QJsonDocument::fromJson (line);

	if (!document.isObject ()) {
	    continue;
	}

	const QJsonObject object = document.object ();
	const QString event = object.value ("event").toString ();

	if (event == "progress") {
	    emit progress (object.value ("percentage").toInt ());
	} else if (event == "result") {
	    m_gotResult = true;
	    emit resultReady (
		static_cast<qint64> (object.value ("originalSize").toDouble ()),
		static_cast<qint64> (object.value ("newSize").toDouble ()), object.value ("encoder").toString ()
	    );
	} else if (event == "finished") {
	    m_gotFinished = true;
	    m_lastError.clear ();
	    m_finishedKept = object.value ("kept").toBool ();
	} else if (event == "error") {
	    m_lastError = object.value ("message").toString ();
	}
    }
}

void VideoOptimizer::endEncode (const QString& error) {
    QProcess* process = m_encode;
    const bool kept = m_finishedKept;

    m_encode = nullptr;
    m_finishedKept = false;
    process->deleteLater ();

    if (error.isEmpty ()) {
	emit finished (kept);
    } else {
	emit failed (error);
    }
}

void VideoOptimizer::answer (bool keep) {
    if (m_encode != nullptr && m_gotResult) {
	m_encode->write (keep ? "keep\n" : "discard\n");
	m_encode->closeWriteChannel ();
    }
}

void VideoOptimizer::cancel () {
    if (m_encode == nullptr) {
	return;
    }

    m_cancelled = true;
    m_encode->terminate ();
}
}
