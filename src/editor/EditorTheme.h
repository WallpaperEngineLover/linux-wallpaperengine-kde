#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

class QApplication;
class QLabel;

namespace Editor {
void applyTheme (QApplication& application);
QLabel* formHeading (const QString& text);

namespace Colours {
    inline const QColor window { 0x1c, 0x1e, 0x24 };
    inline const QColor text { 0xe6, 0xe8, 0xec };
    inline const QColor accent { 0x75, 0x67, 0xf0 };
    inline const QColor panel { 0x14, 0x16, 0x1a };
    inline const QColor tab { 0x25, 0x28, 0x30 };
    inline const QColor line { 0x2e, 0x32, 0x3b };
    inline const QColor field { 0xd5, 0xd8, 0xde };
    inline const QColor danger { 0xe5, 0x57, 0x5a };
    inline const QColor axisX { 0xe0, 0x20, 0x20 };
    inline const QColor axisY { 0x20, 0xb0, 0x20 };
    inline const QColor axisZ { 0x30, 0x60, 0xff };
}

// The editor draws its own line icons (`hasBuiltin`); every other glyph is Font Awesome, which the original editor uses
// and ships next to its interface (Font Awesome Pro: it cannot be redistributed). That font is only read when
// LWE_FONT_AWESOME_DIR names its webfonts folder; without it `icon` gives an empty icon for those glyphs and the
// buttons keep their text.
namespace Icons {
    bool load ();
    bool available ();
    bool hasBuiltin (const QString& name);
    // the glyph called `name` (the original's class names without `fa-`: "undo", "cog", "arrows-alt"...), drawn in
    // `colour`, square of `size` pixels; `regular` takes the outline weight where the glyph has one
    QIcon icon (const QString& name, const QColor& colour = Colours::text, int size = 16, bool regular = false);
    // an icon with a second colour for the checked state (toolbar buttons turn blue)
    QIcon
    toggleIcon (const QString& name, const QColor& normal, const QColor& checked, int size = 18, bool regular = false);
    QIcon removeBadge (int size = 16);
    QString glyph (const QString& name);
}
}
