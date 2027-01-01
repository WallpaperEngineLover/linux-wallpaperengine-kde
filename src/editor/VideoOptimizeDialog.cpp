#include "VideoOptimizeDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QStringList>

#include <QGuiApplication>
#include <QHeaderView>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <utility>

#include "VideoOptimizer.h"

namespace Editor {
namespace {
    std::optional<double> parseTime (const QString& text) {
	const QStringList parts = text.trimmed ().split (':');

	if (parts.isEmpty () || parts.size () > 3) {
	    return std::nullopt;
	}

	double seconds = 0.0;

	for (const QString& part : parts) {
	    bool ok = false;
	    const double value = part.trimmed ().replace (',', '.').toDouble (&ok);

	    if (!ok || value < 0.0) {
		return std::nullopt;
	    }

	    seconds = seconds * 60.0 + value;
	}

	return seconds;
    }

    QString timeText (double seconds) {
	const auto total = static_cast<qint64> (std::floor (seconds * 1000.0 + 1e-6));
	const int whole = static_cast<int> (total / 1000);
	const int millis = static_cast<int> (total % 1000);
	const int hours = whole / 3600;
	const int minutes = whole / 60 % 60;
	const QString rest = QString ("%1.%2").arg (whole % 60, 2, 10, QChar ('0')).arg (millis, 3, 10, QChar ('0'));

	return hours > 0 ? QString ("%1:%2:%3").arg (hours).arg (minutes, 2, 10, QChar ('0')).arg (rest)
			 : QString ("%1:%2").arg (minutes).arg (rest);
    }

    QString sizeText (double bytes) { return QLocale ().formattedDataSize (static_cast<qint64> (bytes), 1); }
}

VideoOptimizeDialog::VideoOptimizeDialog (
    VideoOptimizer* optimizer, QString folder, const QString& videoFile, QWidget* parent
) : QDialog (parent), m_optimizer (optimizer), m_folder (std::move (folder)), m_videoFile (videoFile) {
    setWindowTitle ("Optimize the video");
    setMinimumWidth (440);
    resize (460, 0);

    m_description = optimizer->describe ();
    m_info = optimizer->probe (videoFile);

    auto* layout = new QVBoxLayout (this);

    m_infoLabel = new QLabel;
    m_infoLabel->setWordWrap (true);

    if (m_info.value ("event") == "probe") {
	m_infoLabel->setText (QString ("%1, %2 x %3, %4 fps, %5 s, %6")
				  .arg (m_info.value ("codec").toString ())
				  .arg (m_info.value ("width").toInt ())
				  .arg (m_info.value ("height").toInt ())
				  .arg (m_info.value ("fps").toDouble (), 0, 'f', 1)
				  .arg (m_info.value ("duration").toDouble (), 0, 'f', 1)
				  .arg (sizeText (m_info.value ("size").toDouble ())));
    } else {
	m_infoLabel->setText (m_info.value ("message").toString ());
    }

    layout->addWidget (m_infoLabel);

    auto* form = new QFormLayout;

    m_encoder = new QComboBox;
    m_encoder->addItem ("Auto (the fastest that works)", "auto");
    m_quality = new QSlider (Qt::Horizontal);

    const QJsonObject crf = m_description.value ("crf").toObject ();

    m_quality->setRange (crf.value ("min").toInt (22), crf.value ("max").toInt (31));
    m_quality->setValue (crf.value ("default").toInt (26));
    m_qualityLabel = new QLabel;
    m_quality->setToolTip ("Lower is sharper and larger");
    connect (m_quality, &QSlider::valueChanged, this, [this] (int value) {
	m_qualityLabel->setText (QString::number (value));
    });
    m_qualityLabel->setText (QString::number (m_quality->value ()));

    auto* qualityRow = new QHBoxLayout;

    qualityRow->addWidget (m_quality, 1);
    qualityRow->addWidget (m_qualityLabel);

    m_scale = new QComboBox;
    m_scale->addItem ("Keep the size", QJsonValue ());

    const QJsonObject targets = m_description.value ("scaleTargets").toObject ();

    for (const QString& key : { "4k", "1440p", "1080p", "720p" }) {
	if (targets.contains (key)) {
	    const QJsonObject target = targets.value (key).toObject ();

	    m_scale->addItem (
		target.value ("label").toString ()
		    + QString (" (%1 x %2)")
			  .arg (target.value ("width").toInt ())
			  .arg (target.value ("height").toInt ()),
		QJsonObject { { "width", target.value ("width").toInt () },
			      { "height", target.value ("height").toInt () } }
	    );
	}
    }

    // the connected screens (their real pixels), as the app offers them
    QList<QSize> seen;

    for (const QScreen* screen : QGuiApplication::screens ()) {
	const QSize size = screen->size () * screen->devicePixelRatio ();

	if (size.isValid () && !seen.contains (size)) {
	    seen << size;
	    m_scale->addItem (
		QString ("This screen: %1 (%2 x %3)").arg (screen->name ()).arg (size.width ()).arg (size.height ()),
		QJsonObject { { "width", size.width () }, { "height", size.height () } }
	    );
	}
    }

    m_scale->addItem ("Custom size...", QJsonObject { { "custom", true } });

    m_customWidth = new QSpinBox;
    m_customHeight = new QSpinBox;

    for (auto* box : { m_customWidth, m_customHeight }) {
	box->setRange (16, 7680);
	box->setEnabled (false);
    }

    m_customWidth->setValue (1920);
    m_customHeight->setValue (1080);
    connect (m_scale, &QComboBox::currentIndexChanged, this, [this] {
	const bool custom = m_scale->currentData ().toJsonObject ().contains ("custom");

	m_customWidth->setEnabled (custom);
	m_customHeight->setEnabled (custom);
    });

    m_scaleMode = new QComboBox;
    m_scaleMode->addItem ("Fit inside (keeps the shape)", "fit");
    m_scaleMode->addItem ("Fill and crop", "fill");

    m_fps = new QComboBox;
    m_fps->addItem ("Keep the frame rate", 0);

    for (const QJsonValue& value : m_description.value ("fpsTargets").toArray ()) {
	m_fps->addItem (QString ("At most %1 fps").arg (value.toInt ()), value.toInt ());
    }

    const double duration = m_info.value ("duration").toDouble ();

    m_cut = new QCheckBox ("Keep only parts of the video");
    m_cutParts = new QTableWidget (0, 2);
    m_cutParts->setHorizontalHeaderLabels ({ "From", "To" });
    m_cutParts->horizontalHeader ()->setSectionResizeMode (QHeaderView::Stretch);
    m_cutParts->setMaximumHeight (110);
    m_cutParts->setEnabled (false);
    m_cutAdd = new QPushButton ("Add part");
    m_cutRemove = new QPushButton ("Remove part");
    m_cutAdd->setEnabled (false);
    m_cutRemove->setEnabled (false);
    addCutPart (0.0, duration);
    connect (m_cutAdd, &QPushButton::clicked, this, [this, duration] {
	const auto ranges = cutRanges ();
	const double from = ranges && !ranges->empty () ? ranges->back ().second : 0.0;

	addCutPart (std::min (from, duration), duration);
    });
    connect (m_cutRemove, &QPushButton::clicked, this, [this] {
	if (m_cutParts->rowCount () > 1 && m_cutParts->currentRow () >= 0) {
	    m_cutParts->removeRow (m_cutParts->currentRow ());
	}
    });
    m_cutCopy = new QCheckBox ("Fast cut (no re-encode, starts at a keyframe)");
    m_cutCopy->setToolTip ("Only for one part, without downscaling or a frame rate cap");
    m_cutCopy->setEnabled (false);
    connect (m_cut, &QCheckBox::toggled, this, [this] (bool on) {
	m_cutParts->setEnabled (on);
	m_cutAdd->setEnabled (on);
	m_cutRemove->setEnabled (on);
	m_cutCopy->setEnabled (on);
    });

    m_backup = new QCheckBox ("Keep a copy of the original video next to it");
    m_force = new QCheckBox ("Encode again although it already is H.265");
    m_force->setVisible (m_info.value ("codec").toString () == "hevc");
    m_removeAudio = new QCheckBox ("Remove the audio");

    const bool hasAudio = m_info.value ("hasAudio").toBool ();

    m_removeAudio->setEnabled (hasAudio);
    m_removeAudio->setToolTip (
	hasAudio ? "Takes the sound track out of the video. An H.265 video keeps its picture as it is unless another "
		   "option here re-encodes it."
		 : "This video has no audio track"
    );

    form->addRow ("Encoder", m_encoder);
    form->addRow ("Quality", qualityRow);
    form->addRow ("Downscale to", m_scale);
    form->addRow ("Custom width", m_customWidth);
    form->addRow ("Custom height", m_customHeight);
    form->addRow ("", m_scaleMode);
    form->addRow ("Frame rate", m_fps);
    form->addRow (m_cut);
    form->addRow (m_cutParts);

    auto* cutButtons = new QHBoxLayout;

    cutButtons->addWidget (m_cutAdd);
    cutButtons->addWidget (m_cutRemove);
    cutButtons->addStretch ();
    form->addRow (cutButtons);
    form->addRow (m_cutCopy);
    form->addRow (m_removeAudio);
    form->addRow (m_force);
    form->addRow (m_backup);
    layout->addLayout (form);

    m_state = new QLabel ("checking which encoders work...");
    m_state->setWordWrap (true);
    m_progress = new QProgressBar;
    m_progress->setRange (0, 100);
    m_progress->hide ();
    layout->addWidget (m_state);
    layout->addWidget (m_progress);

    auto* buttons = new QHBoxLayout;

    m_download = new QPushButton ("Download ffmpeg");
    m_download->setToolTip (
	"The system has no ffmpeg: we_manager offers a build that is kept in ~/.local/share/we-manager/ffmpeg"
    );
    m_download->hide ();
    m_quick = new QPushButton ("Quick settings");
    m_quick->setToolTip ("What \"Quick optimize\" does to this video with we_manager's defaults");
    m_start = new QPushButton ("Start");
    m_replace = new QPushButton ("Replace the video");
    m_discard = new QPushButton ("Discard the result");
    m_close = new QPushButton ("Close");
    m_replace->hide ();
    m_discard->hide ();
    buttons->addWidget (m_download);
    buttons->addWidget (m_quick);
    buttons->addStretch (1);
    buttons->addWidget (m_start);
    buttons->addWidget (m_replace);
    buttons->addWidget (m_discard);
    buttons->addWidget (m_close);
    layout->addLayout (buttons);

    connect (m_quick, &QPushButton::clicked, this, [this] { applyQuickPlan (); });
    connect (m_download, &QPushButton::clicked, this, [this] {
	m_download->setEnabled (false);
	m_progress->setValue (0);
	m_progress->show ();
	m_optimizer->downloadFfmpeg ();
    });
    connect (m_optimizer, &VideoOptimizer::downloadProgress, this, [this] (int percent, const QString& message) {
	m_progress->setValue (percent);
	m_state->setText (message.isEmpty () ? QString ("Downloading ffmpeg...") : message);
    });
    connect (m_optimizer, &VideoOptimizer::downloadFinished, this, [this] (bool ok, const QString& message) {
	m_progress->hide ();
	m_download->setEnabled (true);

	if (ok) {
	    m_download->hide ();
	    m_state->setText ("ffmpeg is downloaded, checking which encoders work...");
	    m_optimizer->requestStatus ();
	} else {
	    m_state->setText ("The download failed: " + message);
	}
    });
    connect (m_start, &QPushButton::clicked, this, &VideoOptimizeDialog::start);
    connect (m_replace, &QPushButton::clicked, this, [this] {
	m_replace->setEnabled (false);
	m_discard->setEnabled (false);
	m_close->setEnabled (false);
	m_replaced = true;
	m_optimizer->answer (true);
    });
    connect (m_discard, &QPushButton::clicked, this, [this] {
	m_replace->setEnabled (false);
	m_discard->setEnabled (false);
	m_optimizer->answer (false);
    });
    connect (m_close, &QPushButton::clicked, this, &VideoOptimizeDialog::reject);

    connect (m_optimizer, &VideoOptimizer::statusReady, this, &VideoOptimizeDialog::fillEncoders);
    connect (m_optimizer, &VideoOptimizer::progress, this, [this] (int percent) {
	m_progress->setValue (percent);
	m_state->setText ("Encoding...");
    });
    connect (m_optimizer, &VideoOptimizer::resultReady, this, &VideoOptimizeDialog::showResult);
    connect (m_optimizer, &VideoOptimizer::finished, this, [this] (bool kept) {
	setBusy (false);
	m_close->setEnabled (true);
	m_replace->hide ();
	m_discard->hide ();
	m_state->setText (kept ? "The video was replaced." : "Discarded, the video is as it was.");

	if (kept) {
	    accept ();
	}
    });
    connect (m_optimizer, &VideoOptimizer::failed, this, [this] (const QString& message) {
	setBusy (false);
	m_close->setEnabled (true);
	m_replace->hide ();
	m_discard->hide ();
	m_progress->hide ();
	m_replaced = false;
	m_state->setText (message == "cancelled" ? QString ("Stopped.") : "It did not work: " + message);
    });

    m_optimizer->requestStatus ();

    if (m_optimizer->problem ().isEmpty () == false) {
	m_start->setEnabled (false);
	m_state->setText (m_optimizer->problem ());
    }
}

void VideoOptimizeDialog::reject () {
    // the video is being replaced right now
    if (!m_close->isEnabled ()) {
	return;
    }

    if (m_optimizer->running ()) {
	m_optimizer->cancel ();
    }

    QDialog::reject ();
}

void VideoOptimizeDialog::fillEncoders (const QJsonObject& status) {
    if (status.value ("event") != "status") {
	m_state->setText ("The encoders could not be checked: " + status.value ("message").toString ());

	return;
    }

    const QJsonObject labels = m_description.value ("encoderLabels").toObject ();

    for (const QJsonValue& value : status.value ("encoders").toArray ()) {
	const QString name = value.toObject ().value ("encoder").toString ();

	m_encoder->addItem (labels.value (name).toString (name), name);
    }

    const int wrong = status.value ("wrong").toArray ().size ();

    m_download->setVisible (
	!status.value ("hasSystemFfmpeg").toBool (true) && !status.value ("downloaded").toBool ()
	&& status.value ("canDownload").toBool ()
    );

    m_state->setText (
	m_encoder->count () <= 1 ? "No H.265 encoder works on this machine."
				 : QString ("%1 encoder(s) work here.").arg (m_encoder->count () - 1)
		+ (wrong > 0 ? QString (" %1 draw a wrong picture and are not offered.").arg (wrong) : QString ())
    );
}

std::optional<QSize> VideoOptimizeDialog::scaleBox () const {
    const QJsonValue data = m_scale->currentData ().toJsonValue ();

    if (!data.isObject ()) {
	return std::nullopt;
    }

    const QJsonObject box = data.toObject ();

    if (box.contains ("custom")) {
	return QSize (m_customWidth->value (), m_customHeight->value ());
    }

    return QSize (box.value ("width").toInt (), box.value ("height").toInt ());
}

QJsonObject VideoOptimizeDialog::settings () const {
    QJsonObject settings;

    settings.insert ("backupOriginal", m_backup->isChecked ());
    settings.insert ("encoder", m_encoder->currentData ().toString ());
    settings.insert ("crf", m_quality->value ());

    return settings;
}

QJsonObject VideoOptimizeDialog::options () const {
    QJsonObject options;

    options.insert ("encoder", m_encoder->currentData ().toString ());
    options.insert ("crf", m_quality->value ());

    if (const auto box = scaleBox ()) {
	options.insert (
	    "scale",
	    QJsonObject { { "width", box->width () },
			  { "height", box->height () },
			  { "mode", m_scaleMode->currentData ().toString () } }
	);
    }

    if (m_fps->currentData ().toInt () > 0) {
	options.insert ("fps", m_fps->currentData ().toInt ());
    }

    if (m_cut->isChecked ()) {
	const auto ranges = cutRanges ();

	if (!ranges || ranges->empty ()) {
	    return options;
	}

	QJsonObject cut { { "start", ranges->front ().first }, { "end", ranges->front ().second } };
	QJsonArray more;

	for (size_t i = 1; i < ranges->size (); i++) {
	    more.append (QJsonObject { { "start", (*ranges)[i].first }, { "end", (*ranges)[i].second } });
	}

	if (!more.isEmpty ()) {
	    cut.insert ("more", more);
	}

	if (m_cutCopy->isChecked () && ranges->size () == 1 && !options.contains ("scale")
	    && !options.contains ("fps")) {
	    cut.insert ("copy", true);
	}

	options.insert ("cut", cut);
    }

    if (m_force->isVisible () && m_force->isChecked ()) {
	options.insert ("force", true);
    }

    if (m_removeAudio->isChecked () && m_info.value ("hasAudio").toBool ()) {
	options.insert ("removeAudio", true);
    }

    return options;
}

bool VideoOptimizeDialog::applyQuickPlan () {
    const QJsonObject plan = m_optimizer->plan (
	m_videoFile,
	QJsonObject { { "removeAudio", m_removeAudio->isChecked () && m_info.value ("hasAudio").toBool () } }
    );

    if (plan.value ("event") != "plan") {
	m_state->setText (plan.value ("message").toString ());

	return false;
    }

    if (plan.contains ("skip")) {
	m_state->setText (
	    "Quick optimize leaves this video alone: it already is H.265 and not larger than the target."
	);

	return false;
    }

    const QJsonObject planned = plan.value ("options").toObject ();

    m_quality->setValue (planned.value ("crf").toInt (m_quality->value ()));

    if (planned.contains ("scale")) {
	const QJsonObject scale = planned.value ("scale").toObject ();

	for (int i = 0; i < m_scale->count (); i++) {
	    const QJsonObject box = m_scale->itemData (i).toJsonObject ();

	    if (!box.contains ("custom") && box.value ("width").toInt () == scale.value ("width").toInt ()
		&& box.value ("height").toInt () == scale.value ("height").toInt ()) {
		m_scale->setCurrentIndex (i);

		break;
	    }
	}
    }

    if (planned.contains ("fps")) {
	const int index = m_fps->findData (planned.value ("fps").toInt ());

	if (index >= 0) {
	    m_fps->setCurrentIndex (index);
	}
    }

    m_state->setText ("Set to what Quick optimize does with we_manager's defaults.");

    return true;
}

void VideoOptimizeDialog::setBusy (bool busy) {
    for (QWidget* widget :
	 { static_cast<QWidget*> (m_encoder), static_cast<QWidget*> (m_quality), static_cast<QWidget*> (m_scale),
	   static_cast<QWidget*> (m_scaleMode), static_cast<QWidget*> (m_backup), static_cast<QWidget*> (m_fps),
	   static_cast<QWidget*> (m_cut), static_cast<QWidget*> (m_force), static_cast<QWidget*> (m_start),
	   static_cast<QWidget*> (m_quick) }) {
	widget->setEnabled (!busy);
    }

    m_removeAudio->setEnabled (!busy && m_info.value ("hasAudio").toBool ());
    m_cutParts->setEnabled (!busy && m_cut->isChecked ());
    m_cutAdd->setEnabled (!busy && m_cut->isChecked ());
    m_cutRemove->setEnabled (!busy && m_cut->isChecked ());
    m_cutCopy->setEnabled (!busy && m_cut->isChecked ());
}

void VideoOptimizeDialog::addCutPart (double start, double end) {
    const int row = m_cutParts->rowCount ();

    m_cutParts->insertRow (row);
    m_cutParts->setItem (row, 0, new QTableWidgetItem (timeText (start)));
    m_cutParts->setItem (row, 1, new QTableWidgetItem (timeText (end)));
    m_cutParts->setCurrentCell (row, 0);
}

void VideoOptimizeDialog::setCutParts (const std::vector<std::pair<double, double>>& ranges, bool fastCut) {
    m_cutParts->setRowCount (0);

    for (const auto& [start, end] : ranges) {
	addCutPart (start, end);
    }

    m_cutCopy->setChecked (fastCut);
    m_cut->setChecked (!ranges.empty ());
}

std::optional<std::vector<std::pair<double, double>>> VideoOptimizeDialog::cutRanges () const {
    std::vector<std::pair<double, double>> ranges;

    for (int row = 0; row < m_cutParts->rowCount (); row++) {
	const auto from
	    = m_cutParts->item (row, 0) != nullptr ? parseTime (m_cutParts->item (row, 0)->text ()) : std::nullopt;
	const auto to
	    = m_cutParts->item (row, 1) != nullptr ? parseTime (m_cutParts->item (row, 1)->text ()) : std::nullopt;

	if (!from || !to) {
	    return std::nullopt;
	}

	ranges.emplace_back (*from, *to);
    }

    return ranges;
}

void VideoOptimizeDialog::start () {
    if (m_cut->isChecked () && !cutRanges ()) {
	m_state->setText ("A part to keep has a start or an end that is not a time (like 83.5 or 1:23.5).");

	return;
    }

    const QJsonObject chosen = options ();
    const QJsonObject verdict = m_optimizer->check (m_videoFile, chosen);

    if (verdict.value ("event") != "check") {
	m_state->setText (verdict.value ("message").toString ());

	return;
    }

    m_replaced = false;
    m_progress->setValue (0);
    m_progress->show ();
    m_state->setText ("Starting...");
    setBusy (true);
    m_optimizer->optimize (m_folder, chosen, settings ());
}

void VideoOptimizeDialog::showResult (qint64 originalSize, qint64 newSize, const QString& encoder) {
    m_progress->setValue (100);

    const double saved = originalSize > 0
	? 100.0 * static_cast<double> (originalSize - newSize) / static_cast<double> (originalSize)
	: 0.0;

    m_state->setText (QString ("%1 -> %2 (%3%4) with %5. The video is replaced only when you say so.")
			  .arg (sizeText (static_cast<double> (originalSize)), sizeText (static_cast<double> (newSize)))
			  .arg (saved >= 0 ? "-" : "+")
			  .arg (std::abs (saved), 0, 'f', 0)
			  .arg (encoder.isEmpty () ? QString ("no re-encode") : encoder));
    m_replace->show ();
    m_discard->show ();
    m_replace->setEnabled (true);
    m_discard->setEnabled (true);
}
}
