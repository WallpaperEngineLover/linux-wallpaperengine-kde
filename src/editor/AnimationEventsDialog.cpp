#include "AnimationEventsDialog.h"
#include "EditorHelpers.h"

#include <algorithm>

#include "WallpaperEngine/Editor/AssetJson.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::hasString;

namespace Editor {
using nlohmann::json;

namespace {
    QString frameText (double frame) { return QString::number (frame, 'g', 8); }
}

AnimationEventsDialog::AnimationEventsDialog (const json& events, QWidget* parent) : QDialog (parent) {
    setWindowTitle ("SceneScript Animation Events");
    resize (420, 360);

    auto* layout = new QVBoxLayout (this);

    m_table = new QTableWidget (0, 2);
    m_table->setHorizontalHeaderLabels ({ "Name", "Frame" });
    m_table->horizontalHeader ()->setSectionResizeMode (QHeaderView::Stretch);
    layout->addWidget (m_table, 1);

    const auto add = [this] (json event) {
	const int row = m_table->rowCount ();

	m_table->insertRow (row);
	m_table->setItem (row, 0, new QTableWidgetItem (QString::fromStdString (event["name"].get<std::string> ())));
	m_table->setItem (row, 1, new QTableWidgetItem (frameText (event["frame"].get<double> ())));
	m_table->item (row, 0)->setData (Qt::UserRole, static_cast<int> (m_events.size ()));
	m_events.push_back (std::move (event));
    };

    if (events.is_array ()) {
	for (const json& event : events) {
	    if (hasString (event, "name") && hasNumber (event, "frame")) {
		add (event);
	    } else {
		m_unknown.push_back (event);
	    }
	}
    }

    auto* buttons = new QHBoxLayout;
    auto* plus = new QPushButton ("Add Event");
    auto* minus = new QPushButton ("Remove");

    buttons->addWidget (plus);
    buttons->addWidget (minus);
    buttons->addStretch (1);
    layout->addLayout (buttons);
    connect (plus, &QPushButton::clicked, this, [add] { add ({ { "frame", 0.0 }, { "name", "event" } }); });
    connect (minus, &QPushButton::clicked, this, [this] {
	if (m_table->currentRow () >= 0) {
	    m_table->removeRow (m_table->currentRow ());
	}
    });

    auto* box = okCancelBox (this);

    layout->addWidget (box);
}

// an event keeps what else the file says about it, and its frame unless another number was typed
json AnimationEventsDialog::events () const {
    std::vector<json> out;

    for (int row = 0; row < m_table->rowCount (); row++) {
	json event = m_events[m_table->item (row, 0)->data (Qt::UserRole).toUInt ()];
	const std::string name = m_table->item (row, 0)->text ().trimmed ().toStdString ();
	const QString text = m_table->item (row, 1)->text ();
	bool ok = false;
	const double frame = text.trimmed ().replace (',', '.').toDouble (&ok);

	if (name.empty ()) {
	    continue;
	}

	event["name"] = name;

	if (ok && text != frameText (event["frame"].get<double> ())) {
	    event["frame"] = frame;
	}

	out.push_back (std::move (event));
    }

    std::ranges::stable_sort (out, {}, [] (const json& event) { return event["frame"].get<double> (); });
    out.insert (out.end (), m_unknown.begin (), m_unknown.end ());

    return json (std::move (out));
}

std::optional<json> AnimationEventsDialog::ask (QWidget* parent, const json& events) {
    AnimationEventsDialog dialog (events, parent);

    askBeforeLosing (&dialog, [&dialog] { return dialog.events (); });

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.events ();
}
}
