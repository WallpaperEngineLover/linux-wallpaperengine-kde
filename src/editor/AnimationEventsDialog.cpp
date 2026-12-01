#include "AnimationEventsDialog.h"
#include "EditorHelpers.h"

#include <algorithm>

#include "WallpaperEngine/Editor/AssetJson.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

using WallpaperEngine::Editor::hasString;

namespace Editor {
using nlohmann::json;

AnimationEventsDialog::AnimationEventsDialog (const json& events, QWidget* parent) : QDialog (parent) {
    setWindowTitle ("SceneScript Animation Events");
    resize (420, 360);

    auto* layout = new QVBoxLayout (this);

    m_table = new QTableWidget (0, 2);
    m_table->setHorizontalHeaderLabels ({ "Name", "Frame" });
    m_table->horizontalHeader ()->setSectionResizeMode (QHeaderView::Stretch);
    layout->addWidget (m_table, 1);

    const auto add = [this] (const QString& name, double frame) {
	const int row = m_table->rowCount ();

	m_table->insertRow (row);
	m_table->setItem (row, 0, new QTableWidgetItem (name));
	m_table->setItem (row, 1, new QTableWidgetItem (QString::number (frame, 'g', 8)));
    };

    if (events.is_array ()) {
	for (const json& event : events) {
	    if (hasString (event, "name") && event.contains ("frame") && event["frame"].is_number ()) {
		add (QString::fromStdString (event["name"].get<std::string> ()), event["frame"].get<double> ());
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
    connect (plus, &QPushButton::clicked, this, [add] { add ("event", 0.0); });
    connect (minus, &QPushButton::clicked, this, [this] {
	if (m_table->currentRow () >= 0) {
	    m_table->removeRow (m_table->currentRow ());
	}
    });

    auto* box = okCancelBox (this);

    layout->addWidget (box);
}

json AnimationEventsDialog::events () const {
    std::vector<std::pair<double, std::string>> found;

    for (int row = 0; row < m_table->rowCount (); row++) {
	const QString name
	    = m_table->item (row, 0) != nullptr ? m_table->item (row, 0)->text ().trimmed () : QString ();

	if (!name.isEmpty ()) {
	    found.emplace_back (
		m_table->item (row, 1) != nullptr ? m_table->item (row, 1)->text ().toDouble () : 0.0,
		name.toStdString ()
	    );
	}
    }

    std::stable_sort (found.begin (), found.end (), [] (const auto& a, const auto& b) { return a.first < b.first; });

    json out = json::array ();

    for (const auto& [frame, name] : found) {
	out.push_back ({ { "frame", frame }, { "name", name } });
    }

    return out;
}

std::optional<json> AnimationEventsDialog::ask (QWidget* parent, const json& events) {
    AnimationEventsDialog dialog (events, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.events ();
}
}
