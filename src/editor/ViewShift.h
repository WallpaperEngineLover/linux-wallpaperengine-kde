#pragma once

#include <optional>

#include <QVector3D>

namespace Editor {
struct ViewShift {
    QVector3D eye;
    QVector3D centre;
    std::optional<QVector3D> up;

    [[nodiscard]] bool none () const { return eye.isNull () && centre.isNull () && !up; }
};
}
