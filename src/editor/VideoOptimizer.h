#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

namespace Editor {
class VideoOptimizer : public QObject {
    Q_OBJECT

public:
    explicit VideoOptimizer (QObject* parent = nullptr);
    ~VideoOptimizer () override;

    static QStringList searchPaths ();
    [[nodiscard]] static QString script ();
    [[nodiscard]] static QString node ();
    [[nodiscard]] QString problem () const;

    QJsonObject describe ();
    QJsonObject probe (const QString& file);
    QJsonObject plan (const QString& file, const QJsonObject& settings);
    QJsonObject check (const QString& file, const QJsonObject& options);
    void requestStatus ();
    [[nodiscard]] const QJsonObject& status () const { return m_status; }
    void downloadFfmpeg ();

    void optimize (const QString& folder, const QJsonObject& options, const QJsonObject& settings);
    [[nodiscard]] bool running () const { return m_encode != nullptr; }
    void answer (bool keep);
    void cancel ();

signals:
    void statusReady (const QJsonObject& status);
    void progress (int percent);
    void resultReady (qint64 originalSize, qint64 newSize, const QString& encoder);
    void finished (bool kept);
    void failed (const QString& message);
    void downloadProgress (int percent, const QString& message);
    void downloadFinished (bool ok, const QString& message);

private:
    [[nodiscard]] QJsonObject runQuick (const QStringList& arguments, int timeoutMs) const;
    [[nodiscard]] static QProcessEnvironment environment ();
    void readEncode ();
    void endEncode (const QString& error);

    QJsonObject m_description;
    QJsonObject m_status;
    QProcess* m_statusProcess = nullptr;
    QProcess* m_encode = nullptr;
    QProcess* m_download = nullptr;
    QByteArray m_downloadBuffer;
    QByteArray m_buffer;
    bool m_gotResult = false;
    bool m_gotFinished = false;
    bool m_finishedKept = false;
    bool m_cancelled = false;
    QString m_lastError;
};
}
