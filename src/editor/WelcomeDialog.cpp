#include "WelcomeDialog.h"

#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "EditorTheme.h"

namespace Editor {
WelcomeDialog::WelcomeDialog (const std::vector<std::filesystem::path>& recent, QWidget* parent) : QDialog (parent) {
    setWindowTitle ("Welcome");
    setAcceptDrops (true);
    setMinimumWidth (600);
    setStyleSheet (
	"WelcomeDialog { background-color: #1c1e24; }"
	"QPushButton#tile { background-color: #7567f0; border: none; color: #ffffff; }"
	"QPushButton#tile:hover { background-color: #8a7ff5; }"
	"QPushButton#big { background-color: #2e323b; border: 1px solid #3a3f4a; font-size: 18px; padding: 14px; }"
	"QPushButton#big:hover { background-color: #373c47; }"
	"QPushButton#docs { background-color: #7567f0; border: none; color: #ffffff; font-size: 15px; padding: 9px; }"
	"QPushButton#docs:hover { background-color: #8a7ff5; }"
	"QPushButton#recent { background: transparent; border: none; text-align: left; padding: 2px 4px; }"
	"QPushButton#recent:hover { background-color: #2e323b; }"
	"QFrame#line { background-color: #2e323b; max-height: 1px; min-height: 1px; border: none; }"
    );

    auto* outer = new QVBoxLayout (this);

    outer->setContentsMargins (0, 0, 0, 0);
    outer->setSpacing (0);

    const auto line = [] {
	auto* frame = new QFrame;

	frame->setObjectName ("line");

	return frame;
    };

    auto* title = new QLabel ("Welcome");

    title->setStyleSheet ("font-size: 18px; padding: 18px 16px;");
    outer->addWidget (title);
    outer->addWidget (line ());

    auto* body = new QVBoxLayout;
    auto* top = new QHBoxLayout;
    auto* tile = new QPushButton;
    auto* tileText = new QVBoxLayout (tile);
    auto* icon = new QLabel;
    auto* create = new QLabel ("Create Wallpaper");
    auto* hint = new QLabel ("Drop wallpaper file here\nSupported file types: .jpeg, .png, .tga, .gif, .mp4, .html");

    body->setContentsMargins (16, 16, 16, 16);
    body->setSpacing (14);
    tile->setObjectName ("tile");
    tile->setMinimumSize (270, 190);
    icon->setPixmap (Icons::icon ("file", Qt::white, 30).pixmap (30, 30));
    icon->setAlignment (Qt::AlignCenter);
    create->setAlignment (Qt::AlignCenter);
    create->setStyleSheet ("font-size: 19px; color: #ffffff; background: transparent;");
    hint->setAlignment (Qt::AlignCenter);
    hint->setWordWrap (true);
    hint->setStyleSheet ("color: #d8d4fb; background: transparent;");
    icon->setStyleSheet ("background: transparent;");
    tileText->addWidget (icon);
    tileText->addWidget (create);
    tileText->addWidget (hint);
    connect (tile, &QPushButton::clicked, this, [this] {
	const QString path = QFileDialog::getOpenFileName (
	    this, "Choose a file", {},
	    "Wallpaper files (*.jpeg *.jpg *.png *.tga *.gif *.bmp *.webp *.mp4 *.mkv *.webm *.mov *.avi *.m4v *.html "
	    "*.htm);;All files (*)"
	);

	if (!path.isEmpty ()) {
	    finish (Choice::CreateFile, path);
	}
    });
    top->addWidget (tile);

    auto* right = new QVBoxLayout;

    right->addWidget (new QLabel ("Edit recent wallpaper:"));

    if (recent.empty ()) {
	right->addWidget (new QLabel ("No recent wallpapers found"));
    }

    for (size_t i = 0; i < recent.size () && i < 6; i++) {
	auto* entry = new QPushButton;

	entry->setObjectName ("recent");
	entry->setCursor (Qt::PointingHandCursor);
	// the name and, in small type, where it is (as the original lists them)
	auto* text
	    = new QLabel (QString ("<span style='font-size:14px'>%1</span> <span style='font-size:9px'>%2</span>")
			      .arg (
				  QString::fromStdString (recent[i].filename ().string ()).toHtmlEscaped (),
				  QString::fromStdString ((recent[i] / "project.json").string ()).toHtmlEscaped ()
			      ));
	auto* inside = new QHBoxLayout (entry);

	text->setWordWrap (true);
	text->setAttribute (Qt::WA_TransparentForMouseEvents);
	text->setStyleSheet ("background: transparent;");
	inside->setContentsMargins (4, 2, 4, 2);
	inside->addWidget (text);
	entry->setToolTip (QString::fromStdString (recent[i].string ()));
	connect (entry, &QPushButton::clicked, this, [this, folder = QString::fromStdString (recent[i].string ())] {
	    finish (Choice::Recent, folder);
	});
	right->addWidget (entry);
    }

    right->addStretch (1);
    top->addLayout (right, 1);
    body->addLayout (top);

    auto* second = new QHBoxLayout;
    auto* templates = new QPushButton ("Use a Template");
    auto* all = new QPushButton ("View all Projects");

    for (auto* button : { templates, all }) {
	button->setObjectName ("big");
	second->addWidget (button);
    }

    connect (templates, &QPushButton::clicked, this, [this] { finish (Choice::Template); });
    connect (all, &QPushButton::clicked, this, [this] { finish (Choice::ViewAll); });
    body->addLayout (second);
    outer->addLayout (body);
    outer->addWidget (line ());

    auto* foot = new QVBoxLayout;
    auto* intro = new QLabel (
	"New to Wallpaper Engine? Be sure to check out the official designer documentation for extensive guides and "
	"useful tips:"
    );
    auto* docs = new QPushButton (Icons::icon ("books", Qt::white, 14), " Designer Documentation");
    auto* lower = new QHBoxLayout;
    auto* cancel = new QPushButton ("Cancel");

    foot->setContentsMargins (16, 14, 16, 16);
    foot->setSpacing (12);
    intro->setWordWrap (true);
    docs->setObjectName ("docs");
    connect (docs, &QPushButton::clicked, this, [] {
	QDesktopServices::openUrl (QUrl ("https://docs.wallpaperengine.io/scene/overview.html"));
    });
    connect (cancel, &QPushButton::clicked, this, &QDialog::reject);
    lower->addStretch (1);
    lower->addWidget (cancel);
    foot->addWidget (intro);
    foot->addWidget (docs);
    foot->addLayout (lower);
    outer->addLayout (foot);
}

void WelcomeDialog::finish (Choice::Kind kind, const QString& path) {
    m_choice = { kind, path };
    accept ();
}

void WelcomeDialog::dragEnterEvent (QDragEnterEvent* event) {
    if (event->mimeData ()->hasUrls () && event->mimeData ()->urls ().size () == 1
	&& event->mimeData ()->urls ().front ().isLocalFile ()) {
	event->acceptProposedAction ();
    }
}

void WelcomeDialog::dropEvent (QDropEvent* event) {
    if (event->mimeData ()->hasUrls () && !event->mimeData ()->urls ().isEmpty ()) {
	finish (Choice::CreateFile, event->mimeData ()->urls ().front ().toLocalFile ());
    }
}

WelcomeDialog::Choice WelcomeDialog::ask (QWidget* parent, const std::vector<std::filesystem::path>& recent) {
    WelcomeDialog dialog (recent, parent);

    return dialog.exec () == QDialog::Accepted ? dialog.choice () : Choice {};
}
}
