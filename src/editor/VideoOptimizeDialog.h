#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QSize>

#include <optional>
#include <utility>
#include <vector>

class QCheckBox;
class QSpinBox;
class QTableWidget;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;

namespace Editor {
class VideoOptimizer;

class VideoOptimizeDialog : public QDialog {
    Q_OBJECT

public:
    VideoOptimizeDialog (
	VideoOptimizer* optimizer, QString folder, const QString& videoFile, QWidget* parent = nullptr
    );

    [[nodiscard]] bool replaced () const { return m_replaced; }
    void reject () override;

    [[nodiscard]] QJsonObject options () const;
    [[nodiscard]] QJsonObject settings () const;
    // the controls as "Quick optimize" would set them for this video (the tools decide what that is)
    bool applyQuickPlan ();

private:
    void start ();
    void showResult (qint64 originalSize, qint64 newSize, const QString& encoder);
    void fillEncoders (const QJsonObject& status);
    void setBusy (bool busy);
    [[nodiscard]] std::optional<std::vector<std::pair<double, double>>> cutRanges () const;
    void addCutPart (double start, double end);

public:
    void setCutParts (const std::vector<std::pair<double, double>>& ranges, bool fastCut = false);

private:
    [[nodiscard]] std::optional<QSize> scaleBox () const;

    VideoOptimizer* m_optimizer;
    QString m_folder;
    QString m_videoFile;
    QJsonObject m_info;
    QJsonObject m_description;
    QLabel* m_infoLabel = nullptr;
    QComboBox* m_encoder = nullptr;
    QSlider* m_quality = nullptr;
    QLabel* m_qualityLabel = nullptr;
    QComboBox* m_scale = nullptr;
    QComboBox* m_scaleMode = nullptr;
    QSpinBox* m_customWidth = nullptr;
    QSpinBox* m_customHeight = nullptr;
    QCheckBox* m_backup = nullptr;
    QPushButton* m_download = nullptr;
    QComboBox* m_fps = nullptr;
    QCheckBox* m_cut = nullptr;
    QTableWidget* m_cutParts = nullptr;
    QPushButton* m_cutAdd = nullptr;
    QPushButton* m_cutRemove = nullptr;
    QCheckBox* m_cutCopy = nullptr;
    QCheckBox* m_force = nullptr;
    QCheckBox* m_removeAudio = nullptr;
    QLabel* m_state = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_quick = nullptr;
    QPushButton* m_start = nullptr;
    QPushButton* m_replace = nullptr;
    QPushButton* m_discard = nullptr;
    QPushButton* m_close = nullptr;
    bool m_replaced = false;
};
}
