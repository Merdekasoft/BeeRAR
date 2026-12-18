#pragma once

#include "ArchiveEngine.h"
#include "WindowChrome.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

namespace Bee {

// Dialog "Buat arsip": nama/lokasi, format, tingkat kompresi, password, daftar berkas.
class CreateArchiveDialog : public AppDialog {
    Q_OBJECT
public:
    CreateArchiveDialog(const QStringList &inputs, const QString &fallbackDir, QWidget *parent = nullptr);

    CreateOptions options() const;
    bool deleteSources() const;

protected:
    void accept() override;

private slots:
    void browseOutput();
    void addFiles();
    void addFolder();
    void removeSelected();
    void onFormatChanged();

private:
    void addInput(const QString &path);
    Format currentFormat() const;
    void suggestName();
    void applyExtension();

    QLineEdit *m_out;
    QComboBox *m_format;
    QComboBox *m_level;
    QLineEdit *m_pass;
    QLineEdit *m_pass2;
    QCheckBox *m_showPass;
    QLabel *m_passHint;
    QListWidget *m_list;
    QCheckBox *m_delete;
    QString m_fallbackDir;
    bool m_userEditedName = false;
};

struct ExtractRequest {
    QString destDir;
    OverwriteMode overwrite = OverwriteMode::Skip;
    bool keepPaths = true;
    bool openFolder = false;
};

// Dialog "Ekstrak ke": folder tujuan dan opsi timpa.
class ExtractDialog : public AppDialog {
    Q_OBJECT
public:
    ExtractDialog(const QString &defaultDir, const QString &archiveBaseName, const QString &scopeText,
                  bool subfolderDefault, QWidget *parent = nullptr);

    ExtractRequest request() const;

protected:
    void accept() override;

private slots:
    void browse();

private:
    QLineEdit *m_dest;
    QCheckBox *m_subfolder;
    QComboBox *m_overwrite;
    QCheckBox *m_keepPaths;
    QCheckBox *m_openFolder;
    QString m_baseName;
};

} // namespace Bee
