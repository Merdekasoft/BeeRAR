#pragma once

#include "ArchiveEngine.h"
#include "ArchiveModel.h"
#include "Dialogs.h"
#include "TaskRunner.h"

#include <QMainWindow>
#include <QMessageBox>
#include <QPoint>
#include <QRect>
#include <QTemporaryDir>

#include <functional>
#include <memory>

class QAction;
class QEvent;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QStackedWidget;
class QTimer;
class QTreeView;

namespace bos {
class WindowControls;
}

namespace Bee {

class AppFrame;
class BreadcrumbBar;
class RoundedShadowEffect;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Buka arsip (menampilkan error bila gagal).
    void openArchive(const QString &path);
    // Tampilkan dialog "Buat arsip" dengan berkas awal (boleh kosong).
    void createArchiveFrom(const QStringList &paths);
    // Mode baris perintah: ekstrak arsip lalu keluar (jendela utama tidak ditampilkan).
    void extractCommand(const QStringList &files, bool alwaysSubfolder);

protected:
    void changeEvent(QEvent *e) override;
    void closeEvent(QCloseEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    using LoadDone = std::function<void(bool ok, const Result &result)>;

    struct LoadedData {
        QVector<ArchiveEntry> entries;
        ArchiveInfo info;
    };

    // UI
    void buildActions();
    void buildMenus();
    void buildTitleBar();
    QWidget *buildWelcomePage();
    QWidget *buildArchivePage();
    void updateActions();
    void updateStatus();
    void refreshRecent();
    void addRecent(const QString &path);

    // State
    void loadArchive(const QString &path, const QString &password, const LoadDone &done);
    void applyLoaded(const QString &path, const QString &password, const std::shared_ptr<LoadedData> &data);
    void closeArchive();
    void reloadKeepingDir();
    void navigate(const QString &dir);
    bool hasArchive() const { return !m_archivePath.isEmpty(); }
    QString archiveBaseName() const;
    static QString baseNameOf(const QString &archivePath);
    QStringList selectedPaths() const;
    static QStringList pruneNested(const QStringList &paths);

    // Operasi
    void runTask(const QString &title, TaskRunner::Job job, std::function<void(const Result &)> onDone);
    bool askPassword(bool wrong);
    void runExtract(ExtractOptions opt, const QString &title, std::function<void(const Result &)> done);
    void runModify(ModifyOptions opt, const QString &title);
    void showExtractResult(const Result &r, const ExtractRequest &req);
    void showWarnings(const QString &title, const QString &summary, const QStringList &warnings,
                      QMessageBox::Icon icon);
    void showStatus(const QString &text, int timeoutMs = 0);

    void onOpen();
    void onNew();
    void onExtractTo();
    void onExtractHere();
    void onAddFiles();
    void onAddFolder();
    void onDelete();
    void onTest();
    void onInfo();
    void onUp();
    void onAbout();
    void onItemActivated(const QModelIndex &proxyIndex);
    void openEntry(const QString &path);
    void addToArchive(const QStringList &paths);
    void handleDrop(const QStringList &paths);
    void showContextMenu(const QPoint &pos);

    // Widgets
    QWidget *m_shadowHost = nullptr;
    AppFrame *m_frame = nullptr;
    RoundedShadowEffect *m_shadowEffect = nullptr;
    QFrame *m_toolbar = nullptr;
    QWidget *m_content = nullptr;
    bos::WindowControls *m_winControls = nullptr;
    QWidget *m_sidebar = nullptr;
    QFrame *m_statusFrame = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTreeView *m_view = nullptr;
    ArchiveModel *m_model = nullptr;
    ArchiveSortProxy *m_proxy = nullptr;
    BreadcrumbBar *m_crumbs = nullptr;
    QLineEdit *m_search = nullptr;
    QTimer *m_searchTimer = nullptr;
    QTimer *m_statusTimer = nullptr;
    QLabel *m_status = nullptr;
    QListWidget *m_recentList = nullptr;
    QMenu *m_recentMenu = nullptr;
    QMenu *m_addMenu = nullptr;
    QWidget *m_crumbRow = nullptr;

    QAction *m_actOpen = nullptr;
    QAction *m_actNew = nullptr;
    QAction *m_actAdd = nullptr;
    QAction *m_actAddFiles = nullptr;
    QAction *m_actAddFolder = nullptr;
    QAction *m_actExtract = nullptr;
    QAction *m_actExtractHere = nullptr;
    QAction *m_actTest = nullptr;
    QAction *m_actDelete = nullptr;
    QAction *m_actInfo = nullptr;
    QAction *m_actUp = nullptr;
    QAction *m_actClose = nullptr;
    QAction *m_actQuit = nullptr;
    QAction *m_actAbout = nullptr;
    QAction *m_actFind = nullptr;
    QAction *m_actOpenItem = nullptr;

    // State
    QString m_archivePath;
    QString m_password;
    ArchiveInfo m_info;
    QString m_curDir;
    bool m_busy = false;
    bool m_headless = false;
    QTemporaryDir m_tmp;
    int m_tmpCounter = 0;
};

} // namespace Bee
