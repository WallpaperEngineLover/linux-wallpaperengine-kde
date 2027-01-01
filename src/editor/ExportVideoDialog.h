#pragma once

#include <functional>

#include <QDialog>
#include <QProcess>
#include <QSize>
#include <QString>

#include "WallpaperEngine/Editor/VideoExport.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace Editor {
class PreviewRenderer;

// The original's Export window (File > Export): a format, the size, frames per second, bitrate, duration and blend
// time; the scene is drawn by the engine one fixed step of the clock per picture (no audio or mouse, like the
// original's tool says), the end is blended into the start for a loop that does not jump, and ffmpeg makes the file.
// The pictures wait in the editor's cache folder as bitmaps until they are encoded.
class ExportVideoDialog : public QDialog {
    Q_OBJECT

public:
    using Starter = std::function<void (QSize, const QString&, int, int)>;

    ExportVideoDialog (PreviewRenderer* renderer, Starter start, QSize sceneSize, QWidget* parent = nullptr);
    // an export that still runs ends with it, and takes its pictures along
    ~ExportVideoDialog () override;

    [[nodiscard]] WallpaperEngine::Editor::VideoExport::Settings settings () const;
    void setSettings (const WallpaperEngine::Editor::VideoExport::Settings& settings);

    void run (const QString& output);
    [[nodiscard]] bool succeeded () const { return m_ok; }
    [[nodiscard]] QString message () const { return m_message; }
    [[nodiscard]] QString output () const { return m_output; }

    static QString findFfmpeg ();
    static void rememberFfmpeg (const QString& path);

    void reject () override;

signals:
    void finished (bool ok, const QString& message);

private:
    void exportClicked ();
    void showProgress (int percent, const QString& text);
    void framesDone (bool ok, const QString& text);
    void blendFrames ();
    void encode ();
    void finish (bool ok, const QString& message);
    void cancel ();
    void saveSettings () const;
    [[nodiscard]] static QString framesFolder ();

    PreviewRenderer* m_renderer;
    Starter m_start;
    QSize m_sceneSize;
    QStackedWidget* m_pages = nullptr;
    QComboBox* m_format = nullptr;
    QSpinBox* m_width = nullptr;
    QSpinBox* m_height = nullptr;
    QSpinBox* m_fps = nullptr;
    QSpinBox* m_bitrate = nullptr;
    QDoubleSpinBox* m_duration = nullptr;
    QDoubleSpinBox* m_blend = nullptr;
    QLabel* m_state = nullptr;
    QProgressBar* m_bar = nullptr;
    QPushButton* m_cancel = nullptr;
    QProcess* m_ffmpeg = nullptr;
    QString m_ffmpegPath;
    QString m_output;
    QString m_partial;
    QByteArray m_log;
    QString m_framesDir;
    QString m_message;
    bool m_ok = false;
    bool m_busy = false;
    bool m_cancelled = false;
    WallpaperEngine::Editor::VideoExport::Settings m_settings;
};
}
