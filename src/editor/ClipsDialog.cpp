#include "ClipsDialog.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "TimelineView.h"

namespace PuppetMotion = WallpaperEngine::Editor::PuppetMotion;

namespace Editor {
namespace {
    constexpr std::array<const char*, PuppetMotion::CHANNELS> CHANNEL_LABELS { "Origin X",  "Origin Y", "Angle",
									       "Scale X",   "Scale Y",  "Opacity",
									       "Draw order" };
}

ClipsDialog::ClipsDialog (
    const WallpaperEngine::Editor::TextureImage& image, Puppet puppet, Motion motion, QWidget* parent
) :
    QDialog (parent), m_puppet (std::move (puppet)), m_influences (PuppetMotion::influencesOf (m_puppet.samples)),
    m_motion (std::move (motion)) {
    setWindowTitle ("Clips and Poses");
    stayOnReturn (this);
    m_canvas = new MeshCanvas (imageFromTexture (image));
    m_canvas->setMesh (m_puppet.mesh);
    m_canvas->setMode (MeshCanvas::Mode::Joints);
    m_canvas->jointParents = m_puppet.skeleton.parents;
    m_timer = new QTimer (this);

    auto* side = new QVBoxLayout;

    buildClipControls (side);
    m_editBox = new QWidget;

    auto* edit = new QVBoxLayout (m_editBox);

    edit->setContentsMargins (0, 0, 0, 0);
    buildFrameControls (edit);
    buildJointControls (edit);
    buildPoseControls (edit);
    side->addWidget (m_editBox);
    side->addStretch (1);

    auto* scroll = sidePanel (side);
    auto* column = new QVBoxLayout;
    auto* layout = new QHBoxLayout (this);

    scroll->setFixedWidth (330);
    column->addWidget (scroll, 1);
    column->addWidget (okCancelBox (this));
    m_timeline = new TimelineView;
    m_timeline->setMinimumHeight (200);

    auto* shown = new QVBoxLayout;

    shown->addWidget (m_canvas, 1);
    shown->addWidget (m_timeline);
    layout->addLayout (shown, 1);
    layout->addLayout (column);
    connect (m_timeline, &TimelineView::frameChanged, this, &ClipsDialog::setFrame);
    connect (m_timeline, &TimelineView::edited, this, &ClipsDialog::takeTimeline);

    m_canvas->selectionChanged = [this] { selectJoint (m_canvas->joint); };
    m_canvas->dragStarted = [this] {
	if (clip () != nullptr && m_canvas->joint >= 0) {
	    m_dragged = PuppetMotion::poseAt (*clip (), m_canvas->joint, m_frame);
	    m_dragCentre = m_canvas->joints[static_cast<size_t> (m_canvas->joint)];
	}
    };
    m_canvas->jointDragged = [this] (QPointF from, QPointF to) { dragJoint (from, to); };
    connect (m_timer, &QTimer::timeout, this, [this] {
	if (clip () != nullptr) {
	    setFrame (m_frame >= clip ()->clock ().lastFrame () ? 0 : m_frame + 1);
	}
    });
    fillClips ();
    fillPoses ();
    selectClip (m_motion.clips.empty () ? -1 : 0);
    selectJoint (m_puppet.skeleton.joints.size () > 1 ? 1 : 0);
    resize (1120, 900);
}

void ClipsDialog::buildClipControls (QVBoxLayout* side) {
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton ("Add");
    auto* duplicate = new QPushButton ("Duplicate");
    auto* remove = new QPushButton ("Remove");

    buttons->addWidget (add);
    buttons->addWidget (duplicate);
    buttons->addWidget (remove);
    m_clips = new QListWidget;
    m_clips->setMaximumHeight (90);
    m_clipBox = new QWidget;
    m_name = new QLineEdit;
    m_mode = new QComboBox;
    m_mode->addItem ("Loop", "loop");
    m_mode->addItem ("Mirror", "mirror");
    m_mode->addItem ("Single", "single");
    m_wrap = new QCheckBox ("Create smooth animation loop");
    m_seconds = doubleSpin (0.001, 1000000.0, 3);
    m_fps = doubleSpin (0.001, 100000.0, 3);
    m_length = intSpin (1, 100000);
    m_smoothing = doubleSpin (0.0, 1.0, 2);
    m_smoothing->setSingleStep (0.1);
    m_stiffness = doubleSpin (0.0, 100000.0, 2);

    auto* form = new QFormLayout (m_clipBox);

    form->setContentsMargins (0, 0, 0, 0);
    form->addRow ("Mode", m_mode);
    form->addRow ("Seconds", m_seconds);
    form->addRow ("Frames", m_length);
    form->addRow ("FPS", m_fps);
    form->addRow ("Name", m_name);
    form->addRow ("Smoothness", m_smoothing);
    form->addRow ("Stiffness", m_stiffness);
    form->addRow (m_wrap);
    side->addWidget (formHeading ("Clips"));
    side->addWidget (m_clips);
    side->addLayout (buttons);
    side->addWidget (m_clipBox);

    connect (add, &QPushButton::clicked, this, &ClipsDialog::addClip);
    connect (duplicate, &QPushButton::clicked, this, &ClipsDialog::duplicateClip);
    connect (remove, &QPushButton::clicked, this, &ClipsDialog::removeClip);
    connect (m_clips, &QListWidget::currentRowChanged, this, [this] (int row) {
	if (!m_filling) {
	    selectClip (row);
	}
    });
    connect (m_name, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (clip () != nullptr) {
	    clip ()->name = text.toStdString ();
	    fillClips ();
	}
    });

    const auto changed = [this] {
	m_filling = true;
	showClock ();
	m_filling = false;
	setFrame (m_frame);
    };

    connect (m_mode, &QComboBox::activated, this, [this, changed] {
	if (clip () != nullptr) {
	    clip ()->mode = m_mode->currentData ().toString ().toStdString ();
	    changed ();
	}
    });
    connect (m_wrap, &QCheckBox::toggled, this, [this, changed] (bool on) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->wrapLoop = on;
	    PuppetMotion::dropKeysPastLoop (*clip ());
	    changed ();
	}
    });
    connect (m_length, &QSpinBox::valueChanged, this, [this, changed] (int frames) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->length = frames;
	    m_lengthTyped = true;
	    changed ();
	}
    });
    // not while the number is typed: a 6 on the way to 60 would take the keys along
    connect (m_length, &QSpinBox::editingFinished, this, [this] {
	if (std::exchange (m_lengthTyped, false) && clip () != nullptr) {
	    PuppetMotion::dropKeysPastLoop (*clip ());
	    refresh ();
	}
    });
    connect (m_fps, &QDoubleSpinBox::valueChanged, this, [this, changed] (double fps) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->fps = fps;
	    changed ();
	}
    });
    connect (m_seconds, &QDoubleSpinBox::valueChanged, this, [this, changed] (double seconds) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->fps = clip ()->length / seconds;
	    changed ();
	}
    });
    connect (m_smoothing, &QDoubleSpinBox::valueChanged, this, [this] (double smoothing) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->smoothing = smoothing;
	    refresh ();
	}
    });
    connect (m_stiffness, &QDoubleSpinBox::valueChanged, this, [this] (double stiffness) {
	if (clip () != nullptr && !m_filling) {
	    clip ()->stiffness = stiffness;
	    refresh ();
	}
    });
}

void ClipsDialog::showClock () {
    const auto show = [] (QDoubleSpinBox* box, double value) {
	if (!box->hasFocus ()) {
	    box->setValue (value);
	}
    };

    show (m_fps, clip ()->fps);
    show (m_seconds, clip ()->length / clip ()->fps);
    m_wrap->setVisible (clip ()->mode == "loop");
    m_timer->setInterval (static_cast<int> (1000.0 / clip ()->fps));
    m_timeline->setClock (clip ()->clock ());
}

void ClipsDialog::buildFrameControls (QVBoxLayout* side) {
    auto* row = new QHBoxLayout;
    auto* steps = new QHBoxLayout;
    auto* before = new QPushButton ("Previous Key");
    auto* after = new QPushButton ("Next Key");
    auto* remove = new QPushButton ("Remove Keys of the Joint");
    auto* removeAll = new QPushButton ("Remove All Keys at This Frame");

    m_slider = new QSlider (Qt::Horizontal);
    m_frameBox = intSpin (0, 100000);
    m_play = new QPushButton ("Play");
    m_play->setCheckable (true);
    m_keys = new QLabel;
    m_keys->setWordWrap (true);
    m_keys->setStyleSheet ("color: #9aa0ab;");
    row->addWidget (m_play);
    row->addWidget (m_slider, 1);
    row->addWidget (m_frameBox);
    steps->addWidget (before);
    steps->addWidget (after);
    side->addWidget (formHeading ("Frame"));
    side->addLayout (row);
    side->addLayout (steps);
    side->addWidget (m_keys);
    side->addWidget (remove);
    side->addWidget (removeAll);

    connect (m_slider, &QSlider::valueChanged, this, &ClipsDialog::setFrame);
    connect (m_frameBox, &QSpinBox::valueChanged, this, &ClipsDialog::setFrame);
    connect (before, &QPushButton::clicked, this, [this] { stepToKey (-1); });
    connect (after, &QPushButton::clicked, this, [this] { stepToKey (1); });
    connect (remove, &QPushButton::clicked, this, [this] { removeKeys (false); });
    connect (removeAll, &QPushButton::clicked, this, [this] { removeKeys (true); });
    connect (m_play, &QPushButton::toggled, this, [this] (bool on) {
	if (on && clip () != nullptr) {
	    m_timer->start (static_cast<int> (1000.0 / clip ()->fps));
	} else {
	    m_timer->stop ();
	}
    });
}

void ClipsDialog::buildJointControls (QVBoxLayout* side) {
    auto* form = new QFormLayout;
    auto* tools = new QHBoxLayout;
    auto* moves = new QRadioButton ("Move");

    m_turns = new QRadioButton ("Turn");
    m_turns->setChecked (true);
    tools->addWidget (m_turns);
    tools->addWidget (moves);
    m_joint = new QComboBox;
    m_joint->addItems (m_puppet.names);
    form->addRow ("Joint", m_joint);
    form->addRow ("Dragging", tools);

    for (size_t channel = 0; channel < CHANNEL_LABELS.size (); channel++) {
	const bool scale = channel == PuppetMotion::ScaleX || channel == PuppetMotion::ScaleY;
	const int decimals = scale ? 3 : channel == PuppetMotion::DrawOrder ? 0 : 2;

	m_channels[channel]
	    = channel == PuppetMotion::Opacity ? doubleSpin (0.0, 1.0, 2) : doubleSpin (-100000.0, 100000.0, decimals);
	m_channels[channel]->setSingleStep (scale || channel == PuppetMotion::Opacity ? 0.1 : 1.0);
	form->addRow (CHANNEL_LABELS[channel], m_channels[channel]);
	connect (m_channels[channel], &QDoubleSpinBox::valueChanged, this, [this, channel] (double value) {
	    if (!m_filling) {
		setChannel (static_cast<PuppetMotion::Channel> (channel), value);
	    }
	});
    }

    side->addWidget (formHeading ("Joint at this frame"));
    side->addLayout (form);
    connect (m_joint, &QComboBox::activated, this, &ClipsDialog::selectJoint);

    const auto addNumber = [this] (QFormLayout* to, const QString& label, double low, double high, const auto& set) {
	auto* number = doubleSpin (low, high, 2);

	number->setSingleStep (0.1);
	to->addRow (label, number);
	connect (number, &QDoubleSpinBox::valueChanged, this, [this, set] (double value) {
	    if (!m_filling) {
		set (value);
	    }
	});

	return number;
    };

    if (!m_puppet.rules.empty ()) {
	auto* weights = new QFormLayout;

	for (size_t i = 0; i < m_puppet.rules.size (); i++) {
	    const auto& [from, to] = m_puppet.rules[i];

	    m_rules.push_back (addNumber (
		weights, m_puppet.names.value (from) + " to " + m_puppet.names.value (to), 0.0, 1.0,
		[this, i] (double value) { setRule (i, value); }
	    ));
	}

	side->addWidget (formHeading ("Blend rules at this frame"));
	side->addLayout (weights);
    }

    if (m_motion.expressions.empty ()) {
	return;
    }

    auto* values = new QFormLayout;

    for (size_t i = 0; i < m_motion.expressions.size (); i++) {
	const auto& expression = m_motion.expressions[i];

	m_expressions.push_back (addNumber (
	    values, QString::fromStdString (expression.name), expression.low, expression.high,
	    [this, i] (double value) { setExpression (i, value); }
	));
    }

    side->addWidget (formHeading ("Expressions at this frame"));
    side->addLayout (values);
}

void ClipsDialog::buildPoseControls (QVBoxLayout* side) {
    auto* buttons = new QHBoxLayout;
    auto* save = new QPushButton ("Save...");
    auto* apply = new QPushButton ("Apply");
    auto* remove = new QPushButton ("Remove");

    buttons->addWidget (save);
    buttons->addWidget (apply);
    buttons->addWidget (remove);
    apply->setToolTip ("Puts the pose into the clip at this frame");
    m_poses = new QListWidget;
    m_poses->setMaximumHeight (90);
    side->addWidget (formHeading ("Poses"));
    side->addWidget (m_poses);
    side->addLayout (buttons);

    connect (save, &QPushButton::clicked, this, [this] {
	// the clip would play on behind the question, to another pose
	m_play->setChecked (false);

	const int row = m_poses->currentRow ();
	const bool over = row >= 0 && static_cast<size_t> (row) < m_motion.poses.size ();
	const QString start = over ? QString::fromStdString (m_motion.poses[static_cast<size_t> (row)].name)
				   : QString ("Pose %1").arg (m_motion.poses.size () + 1);
	bool ok = false;
	const QString name = QInputDialog::getText (
	    this, "Save pose", "Name (an existing name is overwritten):", QLineEdit::Normal, start, &ok
	);

	if (ok && !name.trimmed ().isEmpty ()) {
	    savePose (name.trimmed ());
	}
    });
    connect (apply, &QPushButton::clicked, this, [this] { applyPose (m_poses->currentRow ()); });
    connect (remove, &QPushButton::clicked, this, [this] { removePose (m_poses->currentRow ()); });
    connect (m_poses, &QListWidget::itemDoubleClicked, this, [this] { applyPose (m_poses->currentRow ()); });
}

PuppetMotion::Clip* ClipsDialog::clip () {
    return m_clip >= 0 && static_cast<size_t> (m_clip) < m_motion.clips.size ()
	? &m_motion.clips[static_cast<size_t> (m_clip)]
	: nullptr;
}

void ClipsDialog::addClip () {
    m_motion.clips.push_back ({ .name = "Animation " + std::to_string (m_motion.clips.size () + 1), .smoothing = 0.3 });
    fillClips ();
    selectClip (static_cast<int> (m_motion.clips.size ()) - 1);
}

void ClipsDialog::duplicateClip () {
    if (clip () == nullptr) {
	return;
    }

    PuppetMotion::Clip copy = *clip ();

    copy.id = 0;

    copy.name += " copy";
    m_motion.clips.push_back (std::move (copy));
    fillClips ();
    selectClip (static_cast<int> (m_motion.clips.size ()) - 1);
}

void ClipsDialog::removeClip () {
    if (clip () != nullptr) {
	m_motion.clips.erase (m_motion.clips.begin () + m_clip);
	fillClips ();
	selectClip (std::min (m_clip, static_cast<int> (m_motion.clips.size ()) - 1));
    }
}

void ClipsDialog::selectClip (int index) {
    m_clip = index;
    m_frame = 0;
    m_play->setChecked (false);
    m_filling = true;
    m_clips->setCurrentRow (index);
    m_clipBox->setEnabled (clip () != nullptr);
    m_editBox->setEnabled (clip () != nullptr);

    if (clip () != nullptr) {
	m_name->setText (QString::fromStdString (clip ()->name));
	m_mode->setCurrentIndex (m_mode->findData (QString::fromStdString (clip ()->mode)));
	m_wrap->setChecked (clip ()->wrapLoop);
	m_length->setValue (clip ()->length);
	m_smoothing->setValue (clip ()->smoothing);
	m_stiffness->setValue (clip ()->stiffness);
	m_timeline->setTracks ({});
	showClock ();
	m_timeline->setFrame (0);
    }

    m_filling = false;
    refresh ();
}

void ClipsDialog::selectJoint (int index) {
    if (index >= 0 && static_cast<size_t> (index) < m_puppet.skeleton.joints.size ()) {
	m_canvas->joint = index;
	refresh ();
    }
}

void ClipsDialog::setFrame (int frame) {
    if (m_filling) {
	return;
    }

    m_frame = std::clamp (frame, 0, clip () != nullptr ? clip ()->clock ().lastFrame () : 0);
    refresh (false);
}

void ClipsDialog::setChannel (PuppetMotion::Channel channel, double value) {
    if (clip () != nullptr && m_canvas->joint >= 0) {
	PuppetMotion::setKey (
	    clip ()->joints[m_canvas->joint][channel], m_frame, value, clip ()->clock (),
	    channel == PuppetMotion::DrawOrder
	);
	refresh ();
    }
}

void ClipsDialog::setExpression (size_t expression, double value) {
    if (clip () != nullptr && expression < m_motion.expressions.size ()) {
	PuppetMotion::setKey (
	    clip ()->expressions[m_motion.expressions[expression].id], m_frame, value, clip ()->clock ()
	);
	refresh ();
    }
}

void ClipsDialog::setRule (size_t rule, double value) {
    if (clip () != nullptr && rule < m_puppet.rules.size ()) {
	PuppetMotion::setKey (clip ()->rules[m_puppet.rules[rule]], m_frame, value, clip ()->clock ());
	refresh ();
    }
}

void ClipsDialog::fillTimeline () {
    std::vector<TimelineView::Track> tracks;
    const auto add
	= [&] (Line line, const QString& group, const QString& label, const PuppetMotion::Track* track, double rest) {
	      TimelineView::Track made { .group = group, .label = label, .values = { rest } };

	      made.id = QString ("%1/%2/%3").arg (static_cast<int> (line.kind)).arg (line.id).arg (line.channel);

	      if (track != nullptr && !track->empty ()) {
		  made.animation = { { "c0", PuppetMotion::keysOf (*track) } };
	      } else {
		  made.animation = { { "c0", nlohmann::json::array () } };
	      }

	      m_lines.push_back (line);
	      tracks.push_back (std::move (made));
	  };

    m_lines.clear ();

    for (int joint = 0; clip () != nullptr && joint < m_puppet.names.size (); joint++) {
	const auto own = clip ()->joints.find (joint);

	for (size_t channel = 0; channel < CHANNEL_LABELS.size (); channel++) {
	    const auto* track = own != clip ()->joints.end () ? &own->second[channel] : nullptr;

	    if (joint == m_canvas->joint || (track != nullptr && !track->empty ())) {
		add (
		    { Line::Kind::Joint, joint, channel }, m_puppet.names[joint], CHANNEL_LABELS[channel], track,
		    PuppetMotion::AT_REST[channel]
		);
	    }
	}
    }

    for (size_t i = 0; clip () != nullptr && i < m_motion.expressions.size (); i++) {
	const auto own = clip ()->expressions.find (m_motion.expressions[i].id);

	add (
	    { Line::Kind::Expression, m_motion.expressions[i].id, 0 }, "Expressions",
	    QString::fromStdString (m_motion.expressions[i].name),
	    own != clip ()->expressions.end () ? &own->second : nullptr, 0.0
	);
    }

    for (size_t i = 0; clip () != nullptr && i < m_puppet.rules.size (); i++) {
	const auto own = clip ()->rules.find (m_puppet.rules[i]);

	add (
	    { Line::Kind::Rule, static_cast<int> (i), 0 }, "Blend rules",
	    m_puppet.names.value (m_puppet.rules[i].first) + " to " + m_puppet.names.value (m_puppet.rules[i].second),
	    own != clip ()->rules.end () ? &own->second : nullptr, 1.0
	);
    }

    m_timeline->setTracks (std::move (tracks));
}

void ClipsDialog::takeTimeline (const std::vector<int>& changed) {
    if (clip () == nullptr) {
	return;
    }

    for (const int index : changed) {
	const Line& line = m_lines[static_cast<size_t> (index)];
	auto track = PuppetMotion::trackOf (m_timeline->tracks ()[static_cast<size_t> (index)].animation.at ("c0"));

	if (line.kind == Line::Kind::Expression) {
	    clip ()->expressions[line.id] = std::move (track);
	} else if (line.kind == Line::Kind::Rule) {
	    clip ()->rules[m_puppet.rules[static_cast<size_t> (line.id)]] = std::move (track);
	} else {
	    if (line.channel == PuppetMotion::DrawOrder) {
		for (auto& key : track) {
		    key.value = std::round (key.value);

		    if (!key.curve.is_object ()) {
			key.curve = nlohmann::json::object ();
		    }

		    key.curve["step"] = true;
		}
	    }

	    clip ()->joints[line.id][line.channel] = std::move (track);
	}
    }

    refresh ();
}

void ClipsDialog::removeKeys (bool everyJoint) {
    if (clip () == nullptr) {
	return;
    }

    for (auto& [joint, tracks] : clip ()->joints) {
	for (auto& track : tracks) {
	    if (everyJoint || joint == m_canvas->joint) {
		PuppetMotion::removeKey (track, m_frame);
	    }
	}
    }

    for (auto& [expression, track] : clip ()->expressions) {
	if (everyJoint) {
	    PuppetMotion::removeKey (track, m_frame);
	}
    }

    for (auto& [ends, track] : clip ()->rules) {
	if (everyJoint || ends.first == m_canvas->joint) {
	    PuppetMotion::removeKey (track, m_frame);
	}
    }

    refresh ();
}

void ClipsDialog::savePose (const QString& name) {
    if (clip () == nullptr) {
	return;
    }

    PuppetMotion::Pose pose = PuppetMotion::poseOf (*clip (), m_frame, m_puppet.skeleton.joints.size ());

    pose.name = name.toStdString ();

    const auto found = std::ranges::find (m_motion.poses, pose.name, &PuppetMotion::Pose::name);

    if (found != m_motion.poses.end ()) {
	*found = std::move (pose);
    } else {
	m_motion.poses.push_back (std::move (pose));
    }

    fillPoses ();
}

void ClipsDialog::applyPose (int index) {
    if (clip () != nullptr && index >= 0 && static_cast<size_t> (index) < m_motion.poses.size ()) {
	PuppetMotion::keyPose (*clip (), m_motion.poses[static_cast<size_t> (index)], m_frame);
	refresh ();
    }
}

void ClipsDialog::removePose (int index) {
    if (index >= 0 && static_cast<size_t> (index) < m_motion.poses.size ()) {
	m_motion.poses.erase (m_motion.poses.begin () + index);
	fillPoses ();
    }
}

void ClipsDialog::dragJoint (QPointF from, QPointF to) {
    if (clip () == nullptr || m_canvas->joint < 0) {
	return;
    }

    auto& tracks = clip ()->joints[m_canvas->joint];

    if (m_turns->isChecked ()) {
	const QPointF a = from - m_dragCentre, b = to - m_dragCentre;

	// on the joint itself there is no direction to turn from
	if (std::hypot (a.x (), a.y ()) < 1.0 || std::hypot (b.x (), b.y ()) < 1.0) {
	    return;
	}

	const double swept = std::atan2 (a.x () * b.y () - a.y () * b.x (), QPointF::dotProduct (a, b));

	PuppetMotion::setKey (
	    tracks[PuppetMotion::Turn], m_frame, m_dragged[PuppetMotion::Turn] - swept * 180.0 / std::numbers::pi,
	    clip ()->clock ()
	);
    } else {
	double turn = 0.0;

	for (int at = m_puppet.skeleton.parents[static_cast<size_t> (m_canvas->joint)], last = m_canvas->joint; at >= 0;
	     last = at, at = m_puppet.skeleton.parents[static_cast<size_t> (at)]) {
	    turn += PuppetMotion::poseAt (*clip (), at, m_frame)[PuppetMotion::Turn];

	    if (last == m_canvas->joint && static_cast<size_t> (at) < m_puppet.skeleton.turns.size ()) {
		turn += m_puppet.skeleton.turns[static_cast<size_t> (at)];
	    }
	}

	const double angle = turn * std::numbers::pi / 180.0;
	const double x = to.x () - from.x (), y = from.y () - to.y ();

	PuppetMotion::setKey (
	    tracks[PuppetMotion::MoveX], m_frame,
	    m_dragged[PuppetMotion::MoveX] + x * std::cos (angle) + y * std::sin (angle), clip ()->clock ()
	);
	PuppetMotion::setKey (
	    tracks[PuppetMotion::MoveY], m_frame,
	    m_dragged[PuppetMotion::MoveY] - x * std::sin (angle) + y * std::cos (angle), clip ()->clock ()
	);
    }

    refresh ();
}

std::vector<int> ClipsDialog::keyedFrames () {
    std::set<int> frames;

    if (clip () != nullptr) {
	if (const auto found = clip ()->joints.find (m_canvas->joint); found != clip ()->joints.end ()) {
	    for (const auto& track : found->second) {
		for (const auto& key : track) {
		    frames.insert (key.frame);
		}
	    }
	}

	for (const auto& [expression, track] : clip ()->expressions) {
	    for (const auto& key : track) {
		frames.insert (key.frame);
	    }
	}

	for (const auto& [ends, track] : clip ()->rules) {
	    for (const auto& key : track) {
		if (ends.first == m_canvas->joint) {
		    frames.insert (key.frame);
		}
	    }
	}
    }

    return { frames.begin (), frames.end () };
}

void ClipsDialog::stepToKey (int direction) {
    const std::vector<int> frames = keyedFrames ();

    if (direction > 0) {
	if (const auto next = std::ranges::upper_bound (frames, m_frame); next != frames.end ()) {
	    setFrame (*next);
	}
    } else if (const auto at = std::ranges::lower_bound (frames, m_frame); at != frames.begin ()) {
	setFrame (*(at - 1));
    }
}

void ClipsDialog::fillClips () {
    m_filling = true;
    fillNames (m_clips, m_motion.clips);

    m_clips->setCurrentRow (m_clip);
    m_filling = false;
}

void ClipsDialog::fillPoses () { fillNames (m_poses, m_motion.poses); }

void ClipsDialog::refresh (bool withTracks) {
    const PuppetMotion::Clip still;
    const PuppetMotion::Clip* chosen = clip ();
    const PuppetMotion::Clip& shown = chosen != nullptr ? *chosen : still;
    const size_t count = m_puppet.skeleton.joints.size ();
    const auto pose = PuppetMotion::poseOf (shown, m_frame, count);
    const auto shaped = PuppetMotion::shapedPoints (
	m_puppet.mesh, m_motion.shapes, PuppetMotion::weightsAt (m_motion, shown, m_frame)
    );
    const auto now = PuppetMotion::posed (m_puppet.skeleton, pose, shaped, m_influences);
    std::vector<QPointF> points;

    points.reserve (now.points.size ());
    for (const auto& point : now.points) {
	points.push_back (m_canvas->pixelOf (point));
    }

    m_canvas->joints.clear ();

    for (const auto& [x, y] : now.joints) {
	m_canvas->joints.push_back (m_canvas->pixelOf ({ x, y }));
    }

    m_canvas->setMoved (std::move (points));
    m_filling = true;
    m_slider->setRange (0, shown.clock ().lastFrame ());
    m_slider->setValue (m_frame);
    m_frameBox->setMaximum (shown.clock ().lastFrame ());
    m_frameBox->setValue (m_frame);
    m_joint->setCurrentIndex (m_canvas->joint);

    if (m_canvas->joint >= 0) {
	const auto& values = pose.joints.at (m_canvas->joint);

	for (size_t channel = 0; channel < values.size (); channel++) {
	    showNumber (m_channels[channel], values[channel]);
	}
    }

    for (size_t i = 0; i < m_expressions.size (); i++) {
	const auto track = shown.expressions.find (m_motion.expressions[i].id);

	showNumber (
	    m_expressions[i],
	    track != shown.expressions.end () ? PuppetMotion::valueAt (track->second, m_frame, 0.0, shown.clock ())
					      : 0.0
	);
    }

    for (size_t i = 0; i < m_rules.size (); i++) {
	const auto track = shown.rules.find (m_puppet.rules[i]);

	showNumber (
	    m_rules[i],
	    track != shown.rules.end () ? PuppetMotion::valueAt (track->second, m_frame, 1.0, shown.clock ()) : 1.0
	);
    }

    if (withTracks) {
	fillTimeline ();
    }

    m_timeline->setFrame (m_frame);

    QStringList frames;

    for (const int frame : keyedFrames ()) {
	frames << QString::number (frame);
    }

    m_keys->setText (frames.empty () ? QString ("No keys") : "Keys: " + frames.join (", "));
    m_filling = false;
}
}
