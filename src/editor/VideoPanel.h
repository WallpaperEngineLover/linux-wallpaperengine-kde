#pragma once

#include <QList>
#include <QWidget>

#include "RatingBoxes.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSlider;

namespace Editor {
class VideoPanel : public QWidget {
    Q_OBJECT

public:
    explicit VideoPanel (QWidget* parent = nullptr);

    void setSettings (const WallpaperEngine::Editor::VideoWallpaper::Settings& settings);
    [[nodiscard]] WallpaperEngine::Editor::VideoWallpaper::Settings settings () const;
    void setInfo (const QString& text);

signals:
    void changed ();
    void previewFractionChanged (double fraction);
    void usePreviewRequested ();
    void replaceVideoRequested ();
    void optimizeRequested ();
    void choosePreviewRequested ();
    void propertiesRequested ();

private:
    void chooseColor ();
    void showColor ();
    void showType (WallpaperEngine::Editor::VideoWallpaper::ProjectType type);

    WallpaperEngine::Editor::VideoWallpaper::Settings m_settings;
    QLineEdit* m_title = nullptr;
    QPlainTextEdit* m_description = nullptr;
    QLineEdit* m_tags = nullptr;
    RatingBoxes m_ratings;
    QPushButton* m_color = nullptr;
    QLabel* m_info = nullptr;
    QSlider* m_frame = nullptr;
    QList<QWidget*> m_videoOnly;
    QList<QWidget*> m_previewPickers;
    QWidget* m_properties = nullptr;
    QLabel* m_kind = nullptr;
    bool m_filling = false;
};
}
