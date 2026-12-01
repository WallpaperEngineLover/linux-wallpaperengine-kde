#pragma once

#include <filesystem>
#include <memory>
#include <optional>

#include <QObject>
#include <QStringList>

#include "WallpaperEngine/Editor/ProjectBuilder.h"

namespace Editor {
class PreviewRenderer;

class PresetThumbnails : public QObject {
    Q_OBJECT

public:
    PresetThumbnails (const QString& engine, const QString& assets, QObject* parent = nullptr);
    ~PresetThumbnails () override;

    [[nodiscard]] QString pathOf (const QString& previewFolder) const;
    void request (const QStringList& previewFolders);
    void cancel ();
    [[nodiscard]] bool busy () const { return !m_current.isEmpty () || !m_queue.isEmpty (); }

signals:
    void ready (const QString& previewFolder, const QString& path);
    void finished ();

private:
    void next ();

    QString m_assets;
    QString m_cache;
    std::unique_ptr<PreviewRenderer> m_renderer;
    QStringList m_queue;
    QString m_current;
};
}
