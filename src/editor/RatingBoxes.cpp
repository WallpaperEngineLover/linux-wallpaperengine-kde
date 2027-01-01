#include "RatingBoxes.h"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include <QSignalBlocker>

#include "WallpaperEngine/Editor/PublishFolder.h"

namespace Editor {
namespace {
    QComboBox* choices (std::initializer_list<std::pair<const char*, const char*>> entries) {
	auto* box = new QComboBox;

	box->addItem ("< Not set >", QString ());

	for (const auto& [value, label] : entries) {
	    box->addItem (label, QString (value));
	}

	return box;
    }
}

RatingBoxes::RatingBoxes (QObject* owner) :
    age (new QComboBox),
    violence (choices ({ { "none", "No Gore or Violence" }, { "included", "Severe non-real Gore or Violence" } })),
    sexualContent (choices (
	{ { "none", "No Sexual Content" },
	  { "mild", "Mild Nudity" },
	  { "full", "Full Nudity" },
	  { "adult", "Adult Content" } }
    )) {
    age->addItems ({ "Everyone", "Questionable", "Mature" });
    violence->setToolTip (
	"Real violence is strictly forbidden.\nCases such as characters holding weapons do not count as displays of "
	"violence and do not need to be marked."
    );
    sexualContent->setToolTip ("Real displays of sexual content are strictly forbidden.");
    QObject::connect (
	sexualContent, &QComboBox::currentIndexChanged, owner, [age = age, sexualContent = sexualContent] {
	    age->setCurrentText (
		QString::fromStdString (
		    WallpaperEngine::Editor::PublishFolder::ratingFor (
			sexualContent->currentData ().toString ().toStdString ()
		    )
		)
	    );
	}
    );
}

void RatingBoxes::set (const QString& rating, const QString& violenceNow, const QString& sexualNow) const {
    const QSignalBlocker blocker (sexualContent);
    // a value the list does not know is added, so it is not lost
    const auto choose = [] (QComboBox* box, const QString& value) {
	if (!value.isEmpty () && box->findData (value, Qt::UserRole, Qt::MatchFixedString) < 0) {
	    box->addItem (value, value);
	}

	box->setCurrentIndex (std::max (0, box->findData (value, Qt::UserRole, Qt::MatchFixedString)));
    };

    if (age->findText (rating) < 0) {
	age->addItem (rating);
    }

    age->setCurrentText (rating);
    choose (violence, violenceNow);
    choose (sexualContent, sexualNow);
}
}
