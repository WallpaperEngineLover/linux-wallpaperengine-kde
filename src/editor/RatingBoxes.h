#pragma once

#include <QComboBox>

namespace Editor {
// the Workshop's ratings of a wallpaper: choosing the sexual content sets the age rating that goes with it
struct RatingBoxes {
    explicit RatingBoxes (QObject* owner);

    void set (const QString& rating, const QString& violence, const QString& sexualContent) const;
    [[nodiscard]] QString violenceValue () const { return violence->currentData ().toString (); }
    [[nodiscard]] QString sexualContentValue () const { return sexualContent->currentData ().toString (); }

    QComboBox* age;
    QComboBox* violence;
    QComboBox* sexualContent;
};
}
