#pragma once

#include <functional>
#include <string>
#include <vector>

#include <QDialog>

class QComboBox;
class QPlainTextEdit;
class QPushButton;

namespace Editor {
class ShaderDialog : public QDialog {
    Q_OBJECT

public:
    struct Files {
	std::vector<std::string> paths;
	std::function<std::string (const std::string& path)> read;
	std::function<void (const std::string& path, const std::string& text)> write;
    };

    // `snippets` is the installation's folder of ready made shaders
    ShaderDialog (const QString& effect, Files files, const QString& snippets, QWidget* parent = nullptr);

    void reject () override;

private:
    void addSnippetMenu (const QString& folder);
    void show (int index);
    void apply ();
    [[nodiscard]] bool changed () const;
    bool keepOrDrop ();

    Files m_files;
    QComboBox* m_file = nullptr;
    QPlainTextEdit* m_edit = nullptr;
    QPushButton* m_apply = nullptr;
    QPushButton* m_snippets = nullptr;
    int m_shown = -1;
    QString m_saved;
};
}
