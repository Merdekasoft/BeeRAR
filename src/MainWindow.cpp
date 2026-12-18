#include "MainWindow.h"

#include "BreadcrumbBar.h"
#include "ProgressDialog.h"
#include "Theme.h"
#include "Util.h"
#include "WindowChrome.h"
#include "bos_window_controls.h"

#include <QApplication>
#include <QCloseEvent>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QWindow>

namespace Bee {

namespace {

constexpr int kMaxRecent = 10;
constexpr int kShadowMargin = 12;

QString stripArchiveExtension(const QString &name)
{
    static const char *exts[] = {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tgz", ".tbz2", ".txz"};
    for (const char *e : exts) {
        if (name.endsWith(QLatin1String(e), Qt::CaseInsensitive))
            return name.left(name.size() - int(qstrlen(e)));
    }
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.left(dot) : name;
}

QPushButton *makeButton(const QString &text, bool primary, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("primary", primary);
    b->setAutoDefault(false);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

} // namespace

// ============================================================ konstruksi

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    // Frameless window with native Wayland move/resize support via startSystemMove/startSystemResize
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setWindowTitle(QStringLiteral("BeeRAR"));
    setWindowIcon(Theme::icon(QStringLiteral("bee")));
    setAcceptDrops(true);

    // Menu bar stays (0 height) for global menu (LXQt/KDE) to recognize the window.
    menuBar()->setObjectName(QStringLiteral("globalMenu"));
    menuBar()->setFixedHeight(0);
    menuBar()->setStyleSheet(QStringLiteral("QMenuBar { background: transparent; border: none; }"));

    m_model = new ArchiveModel(this);
    m_proxy = new ArchiveSortProxy(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setDynamicSortFilter(false);

    buildActions();
    buildMenus();
    buildTitleBar();

    // Set a small default window size that user can resize
    resize(400, 300);
    setMaximumSize(800, 600);

    // Transparent parent provides shadow space; inner frame has rounded corners.
    m_shadowHost = new QWidget(this);
    m_shadowHost->setAttribute(Qt::WA_TranslucentBackground, true);
    m_shadowHost->installEventFilter(this);
    auto *hostLay = new QHBoxLayout(m_shadowHost);
    hostLay->setContentsMargins(kShadowMargin, kShadowMargin, kShadowMargin, kShadowMargin);
    hostLay->setSpacing(0);

    // Sidebar kiri dengan tombol vertikal
    m_sidebar = new QWidget(m_shadowHost);
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    m_sidebar->setFixedWidth(180);
    auto *sidebarLay = new QVBoxLayout(m_sidebar);
    sidebarLay->setContentsMargins(4, 4, 4, 4);
    sidebarLay->setSpacing(0);

    auto *btnOpen = new QToolButton(m_sidebar);
    btnOpen->setDefaultAction(m_actOpen);
    btnOpen->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnOpen->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnOpen);

    auto *btnNew = new QToolButton(m_sidebar);
    btnNew->setDefaultAction(m_actNew);
    btnNew->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnNew->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnNew);

    auto *btnAddFiles = new QToolButton(m_sidebar);
    btnAddFiles->setDefaultAction(m_actAddFiles);
    btnAddFiles->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnAddFiles->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnAddFiles);

    auto *btnAddFolder = new QToolButton(m_sidebar);
    btnAddFolder->setDefaultAction(m_actAddFolder);
    btnAddFolder->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnAddFolder->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnAddFolder);

    auto *btnExtract = new QToolButton(m_sidebar);
    btnExtract->setDefaultAction(m_actExtract);
    btnExtract->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnExtract->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnExtract);

    auto *btnTest = new QToolButton(m_sidebar);
    btnTest->setDefaultAction(m_actTest);
    btnTest->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnTest->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnTest);

    auto *btnDelete = new QToolButton(m_sidebar);
    btnDelete->setDefaultAction(m_actDelete);
    btnDelete->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnDelete->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnDelete);

    auto *btnInfo = new QToolButton(m_sidebar);
    btnInfo->setDefaultAction(m_actInfo);
    btnInfo->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    btnInfo->setCursor(Qt::PointingHandCursor);
    sidebarLay->addWidget(btnInfo);
    sidebarLay->addStretch(1);

    hostLay->addWidget(m_sidebar);

    m_frame = new AppFrame(m_shadowHost);
    auto *lay = new QVBoxLayout(m_frame);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(m_toolbar);

    // Konten kanan: area drag + arsip
    m_content = new QWidget(m_frame);
    m_content->setObjectName(QStringLiteral("content"));
    auto *contentLay = new QVBoxLayout(m_content);
    contentLay->setContentsMargins(16, 8, 16, 8);
    contentLay->setSpacing(10);

    // Path row: up button + breadcrumb + search
    m_crumbRow = new QWidget(m_content);
    auto *crumbLay = new QHBoxLayout(m_crumbRow);
    crumbLay->setContentsMargins(0, 0, 0, 0);
    crumbLay->setSpacing(8);
    auto *upBtn = new QToolButton(m_crumbRow);
    upBtn->setDefaultAction(m_actUp);
    upBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
    upBtn->setIconSize(QSize(20, 20));
    m_crumbs = new BreadcrumbBar(m_crumbRow);
    connect(m_crumbs, &BreadcrumbBar::navigated, this, [this](const QString &dir) {
        m_search->clear();
        navigate(dir);
    });
    crumbLay->addWidget(upBtn);
    crumbLay->addWidget(m_crumbs, 1);
    crumbLay->addWidget(m_search);
    contentLay->addWidget(m_crumbRow);

    m_stack = new QStackedWidget(m_content);
    m_stack->addWidget(buildWelcomePage());
    m_stack->addWidget(buildArchivePage());
    contentLay->addWidget(m_stack, 1);
    lay->addWidget(m_content, 1);

    m_statusFrame = new QFrame(m_frame);
    m_statusFrame->setObjectName(QStringLiteral("statusFrame"));
    m_statusFrame->setFixedHeight(30);
    auto *statusLay = new QHBoxLayout(m_statusFrame);
    statusLay->setContentsMargins(18, 0, 18, 0);
    m_status = new QLabel(m_statusFrame);
    m_status->setObjectName(QStringLiteral("statusLabel"));
    statusLay->addWidget(m_status, 1);
    lay->addWidget(m_statusFrame);
    hostLay->addWidget(m_frame);

    m_shadowEffect = new RoundedShadowEffect(m_shadowHost);
    m_shadowEffect->setInsets(QMargins(kShadowMargin, kShadowMargin, kShadowMargin, kShadowMargin));
    m_shadowEffect->setShadow(QColor(0, 0, 0, 90), QPoint(0, 3));
    m_shadowEffect->setRadius(10.0);
    m_shadowHost->setGraphicsEffect(m_shadowEffect);
    setCentralWidget(m_shadowHost);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setSingleShot(true);
    connect(m_statusTimer, &QTimer::timeout, this, &MainWindow::updateStatus);

    closeArchive();
    refreshRecent();

    QSettings s;
    if (s.value(QStringLiteral("window/layoutVersion"), 0).toInt() >= 3)
        restoreGeometry(s.value(QStringLiteral("window/geometry")).toByteArray());
}

void MainWindow::buildActions()
{
    auto mk = [this](const QString &text, const QString &icon, const QKeySequence &key = {}) {
        auto *a = new QAction(Theme::actionIcon(icon), text, this);
        if (!key.isEmpty())
            a->setShortcut(key);
        return a;
    };

    m_actOpen = mk(QStringLiteral("Open"), QStringLiteral("folder-open"), QKeySequence::Open);
    m_actNew = mk(QStringLiteral("Create"), QStringLiteral("archive"), QKeySequence::New);
    m_actAdd = mk(QStringLiteral("Add"), QStringLiteral("add"));
    m_actAddFiles = mk(QStringLiteral("Add files…"), QStringLiteral("add"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A));
    m_actAddFolder = mk(QStringLiteral("Add folder…"), QStringLiteral("folder-add"));
    m_actExtract = mk(QStringLiteral("Extract to"), QStringLiteral("extract"), QKeySequence(Qt::CTRL | Qt::Key_E));
    m_actExtractHere = mk(QStringLiteral("Extract here"), QStringLiteral("extract"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    m_actTest = mk(QStringLiteral("Test"), QStringLiteral("test"), QKeySequence(Qt::CTRL | Qt::Key_T));
    m_actDelete = mk(QStringLiteral("Delete"), QStringLiteral("delete"), QKeySequence::Delete);
    m_actInfo = mk(QStringLiteral("Info"), QStringLiteral("info"), QKeySequence(Qt::CTRL | Qt::Key_I));
    m_actUp = mk(QStringLiteral("Go up one folder"), QStringLiteral("up"), QKeySequence(Qt::Key_Backspace));
    m_actUp->setShortcuts({QKeySequence(Qt::Key_Backspace), QKeySequence(Qt::ALT | Qt::Key_Up)});
    m_actClose = mk(QStringLiteral("Close archive"), QStringLiteral("close"), QKeySequence(Qt::CTRL | Qt::Key_W));
    m_actQuit = mk(QStringLiteral("Quit"), QStringLiteral("quit"), QKeySequence::Quit);
    m_actAbout = mk(QStringLiteral("About BeeRAR"), QStringLiteral("info"));
    m_actFind = mk(QStringLiteral("Search in archive"), QStringLiteral("search"), QKeySequence::Find);
    m_actOpenItem = mk(QStringLiteral("Open"), QStringLiteral("folder-open"));

    m_actDelete->setToolTip(QStringLiteral("Delete selected items from the archive"));
    m_actExtract->setToolTip(QStringLiteral("Extract to a chosen folder (Ctrl+E)"));
    m_actExtractHere->setToolTip(QStringLiteral("Extract to this archive's folder (Ctrl+Shift+E)"));
    m_actTest->setToolTip(QStringLiteral("Test archive integrity (Ctrl+T)"));
    m_actInfo->setToolTip(QStringLiteral("Archive information (Ctrl+I)"));

    connect(m_actOpen, &QAction::triggered, this, &MainWindow::onOpen);
    connect(m_actNew, &QAction::triggered, this, &MainWindow::onNew);
    connect(m_actAddFiles, &QAction::triggered, this, &MainWindow::onAddFiles);
    connect(m_actAddFolder, &QAction::triggered, this, &MainWindow::onAddFolder);
    connect(m_actExtract, &QAction::triggered, this, &MainWindow::onExtractTo);
    connect(m_actExtractHere, &QAction::triggered, this, &MainWindow::onExtractHere);
    connect(m_actTest, &QAction::triggered, this, &MainWindow::onTest);
    connect(m_actDelete, &QAction::triggered, this, &MainWindow::onDelete);
    connect(m_actInfo, &QAction::triggered, this, &MainWindow::onInfo);
    connect(m_actUp, &QAction::triggered, this, &MainWindow::onUp);
    connect(m_actClose, &QAction::triggered, this, [this]() { closeArchive(); });
    connect(m_actQuit, &QAction::triggered, this, &QWidget::close);
    connect(m_actAbout, &QAction::triggered, this, &MainWindow::onAbout);
    connect(m_actFind, &QAction::triggered, this, [this]() {
        if (!hasArchive())
            return;
        m_search->setFocus();
        m_search->selectAll();
    });
    connect(m_actOpenItem, &QAction::triggered, this, [this]() {
        const QStringList sel = selectedPaths();
        if (sel.size() != 1)
            return;
        if (m_model->isDir(sel.first())) {
            m_search->clear();
            navigate(sel.first());
        } else {
            openEntry(sel.first());
        }
    });

    m_addMenu = new QMenu(this);
    m_addMenu->addAction(m_actAddFiles);
    m_addMenu->addAction(m_actAddFolder);
    m_actAdd->setMenu(m_addMenu);
}

void MainWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(QStringLiteral("&File"));
    file->addAction(m_actOpen);
    m_recentMenu = file->addMenu(QStringLiteral("Recent archives"));
    file->addAction(m_actNew);
    file->addSeparator();
    file->addAction(m_actClose);
    file->addSeparator();
    file->addAction(m_actQuit);

    QMenu *cmd = menuBar()->addMenu(QStringLiteral("&Commands"));
    cmd->addAction(m_actExtract);
    cmd->addAction(m_actExtractHere);
    cmd->addSeparator();
    cmd->addAction(m_actAddFiles);
    cmd->addAction(m_actAddFolder);
    cmd->addAction(m_actDelete);
    cmd->addSeparator();
    cmd->addAction(m_actTest);
    cmd->addAction(m_actInfo);

    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    view->addAction(m_actUp);
    view->addAction(m_actFind);

    QMenu *help = menuBar()->addMenu(QStringLiteral("&Help"));
    help->addAction(m_actAbout);
}

void MainWindow::buildTitleBar()
{
    m_toolbar = new QFrame(this);
    m_toolbar->setObjectName(QStringLiteral("windowToolbar"));
    m_toolbar->setFixedHeight(32);

    m_winControls = new bos::WindowControls(m_toolbar);
    auto *lay = new QHBoxLayout(m_toolbar);
    lay->setContentsMargins(8, 2, 4, 2);
    lay->setSpacing(2);

    lay->addStretch(1);

    // Window controls (minimize, maximize, close) on the right side
    // These are SVG buttons from BOS library that match system theme
    auto *toolbarLay = new QHBoxLayout();
    toolbarLay->setContentsMargins(0, 0, 0, 0);
    toolbarLay->setSpacing(0);
    toolbarLay->addWidget(m_winControls);
    lay->addLayout(toolbarLay);

    // Search field goes in breadcrumb row (see constructor).
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(QStringLiteral("Search in archive\u2026"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(240);
    m_search->addAction(Theme::actionIcon(QStringLiteral("search")), QLineEdit::LeadingPosition);

    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(150);
    connect(m_searchTimer, &QTimer::timeout, this, [this]() {
        m_model->setFilter(m_search->text());
        updateStatus();
        updateActions();
    });
    connect(m_search, &QLineEdit::textChanged, this, [this]() { m_searchTimer->start(); });

    // Install TitleBarDragFilter for native Wayland/X11 window move + double-click maximize.
    new bos::TitleBarDragFilter(m_toolbar);

}

QWidget *MainWindow::buildWelcomePage()
{
    auto *page = new QWidget(this);
    auto *outer = new QVBoxLayout(page);
    outer->addStretch(1);

    auto *card = new QFrame(page);
    card->setObjectName(QStringLiteral("dropCard"));
    card->setFixedWidth(460);
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(36, 32, 36, 28);
    cl->setSpacing(10);

    auto *sub = new QLabel(QStringLiteral("Drag an archive here to open it,\nor drag files and folders to create a new archive."), card);
    sub->setObjectName(QStringLiteral("heroSub"));
    sub->setAlignment(Qt::AlignCenter);

    auto *open = makeButton(QStringLiteral("Open"), true, card);
    auto *create = makeButton(QStringLiteral("Create"), false, card);
    connect(open, &QPushButton::clicked, this, &MainWindow::onOpen);
    connect(create, &QPushButton::clicked, this, &MainWindow::onNew);
    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch(1);
    btnRow->addWidget(open);
    btnRow->addWidget(create);
    btnRow->addStretch(1);

    auto *recentTitle = new QLabel(QStringLiteral("RECENTLY OPENED"), card);
    recentTitle->setObjectName(QStringLiteral("sectionTitle"));
    m_recentList = new QListWidget(card);
    m_recentList->setIconSize(QSize(20, 20));
    m_recentList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) {
        openArchive(it->data(Qt::UserRole).toString());
    });

    cl->addWidget(sub);
    cl->addSpacing(10);
    cl->addLayout(btnRow);
    cl->addSpacing(14);
    cl->addWidget(recentTitle);
    cl->addWidget(m_recentList);

    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(card);
    row->addStretch(1);
    outer->addLayout(row);
    outer->addStretch(1);
    return page;
}

QWidget *MainWindow::buildArchivePage()
{
    m_view = new QTreeView(this);
    m_view->setModel(m_proxy);
    m_view->setRootIsDecorated(false);
    m_view->setItemsExpandable(false);
    m_view->setUniformRowHeights(true);
    m_view->setAllColumnsShowFocus(true);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setSortingEnabled(true);
    m_view->setIconSize(QSize(22, 22));
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);

    QHeaderView *h = m_view->header();
    h->setStretchLastSection(false);
    h->setSectionResizeMode(ArchiveModel::ColName, QHeaderView::Stretch);
    h->setSectionResizeMode(ArchiveModel::ColSize, QHeaderView::Interactive);
    h->setSectionResizeMode(ArchiveModel::ColType, QHeaderView::Interactive);
    h->setSectionResizeMode(ArchiveModel::ColModified, QHeaderView::Interactive);
    h->resizeSection(ArchiveModel::ColSize, 90);
    h->resizeSection(ArchiveModel::ColType, 120);
    h->resizeSection(ArchiveModel::ColModified, 140);
    h->setSortIndicatorShown(true);
    m_view->sortByColumn(ArchiveModel::ColName, Qt::AscendingOrder);

    connect(m_view, &QTreeView::activated, this, &MainWindow::onItemActivated);
    connect(m_view, &QTreeView::customContextMenuRequested, this, &MainWindow::showContextMenu);
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        updateActions();
        updateStatus();
    });
    connect(m_model, &QAbstractItemModel::modelReset, this, [this]() { m_proxy->sort(m_proxy->sortColumn(), m_proxy->sortOrder()); });
    return m_view;
}

// ============================================================ state & UI sync

QString MainWindow::baseNameOf(const QString &archivePath)
{
    return stripArchiveExtension(QFileInfo(archivePath).fileName());
}

QString MainWindow::archiveBaseName() const
{
    return baseNameOf(m_archivePath);
}

QStringList MainWindow::selectedPaths() const
{
    QStringList out;
    if (!m_view || !m_view->selectionModel())
        return out;
    const auto rows = m_view->selectionModel()->selectedRows(0);
    for (const QModelIndex &i : rows)
        out << i.data(ArchiveModel::PathRole).toString();
    return pruneNested(out);
}

QStringList MainWindow::pruneNested(const QStringList &paths)
{
    const QSet<QString> set(paths.begin(), paths.end());
    QStringList out;
    for (const QString &p : paths) {
        bool nested = false;
        int idx = -1;
        while ((idx = p.indexOf(QLatin1Char('/'), idx + 1)) >= 0) {
            if (set.contains(p.left(idx))) {
                nested = true;
                break;
            }
        }
        if (!nested)
            out << p;
    }
    return out;
}

void MainWindow::updateActions()
{
    const bool has = hasArchive();
    const bool sel = has && !selectedPaths().isEmpty();
    const bool writable = has && m_info.writable;
    const bool filtering = has && m_model->isFiltering();

    m_actExtract->setEnabled(has);
    m_actExtractHere->setEnabled(has);
    m_actTest->setEnabled(has);
    m_actInfo->setEnabled(has);
    m_actClose->setEnabled(has);
    m_actDelete->setEnabled(sel && writable);
    m_actUp->setEnabled(has && !m_curDir.isEmpty() && !filtering);
    m_actFind->setEnabled(has);
    m_search->setEnabled(has);
    m_actOpenItem->setEnabled(sel && selectedPaths().size() == 1);
    m_actAdd->setEnabled(!has || writable);
    m_actAddFiles->setEnabled(!has || writable);
    m_actAddFolder->setEnabled(!has || writable);
    m_crumbRow->setVisible(has);

    if (has && !m_info.writable) {
        m_actDelete->setToolTip(QStringLiteral("Format %1 is read-only; deleting is unavailable").arg(m_info.format));
        m_actAdd->setToolTip(QStringLiteral("Format %1 is read-only; adding files is unavailable").arg(m_info.format));
    } else {
        m_actDelete->setToolTip(QStringLiteral("Delete selected items from the archive"));
        m_actAdd->setToolTip(has ? QStringLiteral("Add files or folders to this archive")
                                 : QStringLiteral("Create an archive from files or folders"));
    }
}

void MainWindow::updateStatus()
{
    if (!hasArchive()) {
        m_status->setText(QStringLiteral("Ready. Drag an archive into this window to open it."));
        return;
    }
    const QStringList sel = selectedPaths();
    QString text;
    if (!sel.isEmpty()) {
        text = QStringLiteral("%1 selected items  •  %2").arg(sel.size()).arg(formatSize(m_model->totalSizeOf(sel)));
    } else if (m_model->isFiltering()) {
        text = QStringLiteral("%1 search results").arg(m_proxy->rowCount());
    } else {
        text = QStringLiteral("%1 files, %2 folders  •  %3 (archive %4)")
                   .arg(m_info.fileCount)
                   .arg(m_info.dirCount)
                   .arg(formatSize(m_info.totalSize), formatSize(m_info.archiveSize));
    }
    QString fmt = m_info.format;
    if (!m_info.compression.isEmpty())
        fmt += QStringLiteral(" + ") + m_info.compression;
    if (m_info.encrypted)
        fmt += QStringLiteral("  🔒");
    if (!m_info.writable)
        fmt += QStringLiteral("  (read-only)");
    m_status->setText(text + QStringLiteral("      ") + fmt);
}

void MainWindow::refreshRecent()
{
    QSettings s;
    QStringList recent = s.value(QStringLiteral("recent")).toStringList();
    QStringList valid;
    for (const QString &p : std::as_const(recent)) {
        if (QFileInfo::exists(p))
            valid << p;
    }
    recent = valid;

    m_recentList->clear();
    for (const QString &p : recent.mid(0, 5)) {
        auto *it = new QListWidgetItem(Theme::icon(QStringLiteral("archive"), Theme::primary),
                                       QFileInfo(p).fileName(), m_recentList);
        it->setData(Qt::UserRole, p);
        it->setToolTip(p);
    }
    if (recent.isEmpty()) {
        auto *it = new QListWidgetItem(QStringLiteral("No archives opened yet"), m_recentList);
        it->setFlags(Qt::NoItemFlags);
    }
    m_recentList->setFixedHeight(qMax(1, qMin(5, int(recent.size()))) * 44 + 8);

    for (QMenu *menu : {m_recentMenu}) {
        if (!menu)
            continue;
        menu->clear();
        for (const QString &p : recent) {
            QAction *a = menu->addAction(QFileInfo(p).fileName());
            a->setToolTip(p);
            connect(a, &QAction::triggered, this, [this, p]() { openArchive(p); });
        }
        menu->setEnabled(!recent.isEmpty());
    }
}

void MainWindow::addRecent(const QString &path)
{
    QSettings s;
    QStringList recent = s.value(QStringLiteral("recent")).toStringList();
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > kMaxRecent)
        recent.removeLast();
    s.setValue(QStringLiteral("recent"), recent);
    refreshRecent();
}

void MainWindow::navigate(const QString &dir)
{
    m_curDir = dir;
    m_model->setCurrentDir(dir);
    m_crumbs->setPath(QFileInfo(m_archivePath).fileName(), dir);
    m_view->clearSelection();
    updateStatus();
    updateActions();
}

void MainWindow::closeArchive()
{
    m_archivePath.clear();
    m_password.clear();
    m_info = ArchiveInfo();
    m_curDir.clear();
    m_search->clear();
    m_model->clear();
    m_stack->setCurrentIndex(0);
    setWindowTitle(QStringLiteral("BeeRAR"));
    updateStatus();
    updateActions();
}

// ============================================================ memuat arsip

void MainWindow::openArchive(const QString &path)
{
    loadArchive(path, QString(), [this, path](bool ok, const Result &r) {
        if (ok || r.canceled)
            return;
        QMessageBox::warning(this, QStringLiteral("Unable to open archive"),
                             QStringLiteral("%1\n\n%2").arg(QFileInfo(path).fileName(), r.error));
    });
}

void MainWindow::loadArchive(const QString &path, const QString &password, const LoadDone &done)
{
    const QFileInfo fi(path);
    if (!fi.isFile()) {
        Result r;
        r.ok = false;
        r.error = QStringLiteral("File not found.");
        done(false, r);
        return;
    }
    const QString abs = fi.absoluteFilePath();
    auto data = std::make_shared<LoadedData>();

    runTask(QStringLiteral("Opening archive"),
            [abs, password, data](const ProgressFn &p, const CancelFlag &c) {
                return ArchiveEngine::list(abs, password, data->entries, data->info, p, c);
            },
            [this, abs, password, data, done](const Result &r) {
                if (r.ok) {
                    applyLoaded(abs, password, data);
                    if (!r.warnings.isEmpty())
                        showWarnings(QStringLiteral("Opening archive"), QStringLiteral("Archive opened with warnings."),
                                     r.warnings, QMessageBox::Warning);
                    if (done)
                        done(true, r);
                    return;
                }
                if (r.needsPassword && askPassword(r.wrongPassword)) {
                    loadArchive(abs, m_password, done);
                    return;
                }
                if (done)
                    done(false, r);
            });
}

void MainWindow::applyLoaded(const QString &path, const QString &password,
                             const std::shared_ptr<LoadedData> &data)
{
    m_archivePath = path;
    m_password = password;
    m_info = data->info;
    m_search->blockSignals(true);
    m_search->clear();
    m_search->blockSignals(false);
    m_model->setEntries(data->entries);
    m_curDir.clear();
    m_stack->setCurrentIndex(1);
    setWindowTitle(QStringLiteral("%1 — BeeRAR").arg(QFileInfo(path).fileName()));
    navigate(QString());
    addRecent(path);
    m_view->setFocus();
}

void MainWindow::reloadKeepingDir()
{
    const QString prevDir = m_curDir;
    const QString path = m_archivePath;
    loadArchive(path, m_password, [this, prevDir](bool ok, const Result &) {
        if (ok && !prevDir.isEmpty() && m_model->isDir(prevDir))
            navigate(prevDir);
    });
}

// ============================================================ tugas latar belakang

void MainWindow::runTask(const QString &title, TaskRunner::Job job,
                         std::function<void(const Result &)> onDone)
{
    if (m_busy)
        return;
    m_busy = true;

    auto *runner = new TaskRunner(this);
    auto *dlg = new ProgressDialog(title, this);
    connect(runner, &TaskRunner::progress, dlg, &ProgressDialog::setProgress);
    connect(dlg, &ProgressDialog::cancelRequested, runner, &TaskRunner::cancel);

    // Tampilkan dialog hanya bila tugas cukup lama, supaya tidak berkedip untuk arsip kecil.
    QPointer<TaskRunner> guard(runner);
    QTimer::singleShot(250, dlg, [dlg, guard]() {
        if (guard && guard->isRunning())
            dlg->show();
    });

    connect(runner, &TaskRunner::finished, this, [this, runner, dlg, onDone](const Result &r) {
        dlg->accept();
        dlg->deleteLater();
        runner->deleteLater();
        m_busy = false;
        updateActions();
        if (onDone)
            onDone(r);
    });
    runner->start(std::move(job));
}

bool MainWindow::askPassword(bool wrong)
{
    bool ok = false;
    const QString label = wrong ? QStringLiteral("Incorrect password. Enter the archive password:")
                                : QStringLiteral("This archive is password-protected. Enter the password:");
    const QString pw = QInputDialog::getText(this, QStringLiteral("Password required"), label,
                                             QLineEdit::Password, QString(), &ok);
    if (!ok || pw.isEmpty())
        return false;
    m_password = pw;
    return true;
}

void MainWindow::runExtract(ExtractOptions opt, const QString &title,
                            std::function<void(const Result &)> done)
{
    if (m_info.encrypted && m_password.isEmpty() && !askPassword(false))
        return;
    opt.password = m_password;
    runTask(title,
            [opt](const ProgressFn &p, const CancelFlag &c) { return ArchiveEngine::extract(opt, p, c); },
            [this, opt, title, done](const Result &r) {
                if (!r.ok && r.needsPassword) {
                    if (askPassword(r.wrongPassword))
                        runExtract(opt, title, done);
                    return;
                }
                done(r);
            });
}

void MainWindow::runModify(ModifyOptions opt, const QString &title)
{
    if (opt.encrypt && m_password.isEmpty() && !askPassword(false))
        return;
    opt.password = m_password;
    runTask(title,
            [opt](const ProgressFn &p, const CancelFlag &c) { return ArchiveEngine::modify(opt, p, c); },
            [this, opt, title](const Result &r) {
                if (!r.ok && r.needsPassword) {
                    if (askPassword(r.wrongPassword))
                        runModify(opt, title);
                    return;
                }
                if (!r.ok) {
                    if (!r.canceled)
                        QMessageBox::critical(this, title, r.error);
                    reloadKeepingDir();
                    return;
                }
                if (!r.warnings.isEmpty())
                    showWarnings(title, QStringLiteral("Finished with warnings."), r.warnings, QMessageBox::Warning);
                showStatus(QStringLiteral("Archive updated."), 6000);
                reloadKeepingDir();
            });
}

void MainWindow::showWarnings(const QString &title, const QString &summary, const QStringList &warnings,
                              QMessageBox::Icon icon)
{
    QMessageBox box(icon, title, summary, QMessageBox::Ok, this);
    QStringList lines = warnings.mid(0, 200);
    if (warnings.size() > 200)
        lines << QStringLiteral("… and %1 more").arg(warnings.size() - 200);
    box.setDetailedText(lines.join(QLatin1Char('\n')));
    box.exec();
}

// ============================================================ perintah

void MainWindow::onOpen()
{
    const QString filter = QStringLiteral(
        "Archive (*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.tar.bz2 *.tbz2 *.tar.xz *.txz *.tar.zst *.iso *.cab "
        "*.lzh *.lha *.cpio *.xar *.ar *.gz *.xz *.bz2 *.zst);;All files (*)");
    QSettings s;
    const QString dir = s.value(QStringLiteral("lastOpenDir"),
                                QStandardPaths::writableLocation(QStandardPaths::HomeLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open archive"), dir, filter);
    if (path.isEmpty())
        return;
    s.setValue(QStringLiteral("lastOpenDir"), QFileInfo(path).absolutePath());
    openArchive(path);
}

void MainWindow::onNew()
{
    createArchiveFrom({});
}

void MainWindow::createArchiveFrom(const QStringList &paths)
{
    QSettings s;
    const QString fallback = s.value(QStringLiteral("lastCreateDir"),
                                     QStandardPaths::writableLocation(QStandardPaths::HomeLocation)).toString();
    CreateArchiveDialog dlg(paths, fallback, this);
    if (dlg.exec() != QDialog::Accepted)
        return;

    const CreateOptions opt = dlg.options();
    const bool deleteSources = dlg.deleteSources();
    s.setValue(QStringLiteral("lastCreateDir"), QFileInfo(opt.outputPath).absolutePath());

    runTask(QStringLiteral("Creating archive"),
            [opt](const ProgressFn &p, const CancelFlag &c) { return ArchiveEngine::create(opt, p, c); },
            [this, opt, deleteSources](const Result &r) {
                if (!r.ok) {
                    if (!r.canceled)
                        QMessageBox::critical(this, QStringLiteral("Failed to create archive"), r.error);
                    return;
                }
                QStringList warnings = r.warnings;
                if (deleteSources) {
                    if (!warnings.isEmpty()) {
                        warnings << QStringLiteral("Original files were NOT deleted because some files were skipped.");
                    } else {
                        for (const QString &in : opt.inputs) {
                            const QFileInfo fi(in);
                            const bool removed = (fi.isDir() && !fi.isSymLink()) ? QDir(in).removeRecursively()
                                                                                 : QFile::remove(in);
                            if (!removed)
                                warnings << QStringLiteral("Failed to delete: %1").arg(in);
                        }
                    }
                }
                showStatus(QStringLiteral("Archive created: %1 (%2)")
                                             .arg(QFileInfo(opt.outputPath).fileName(),
                                                  formatSize(QFileInfo(opt.outputPath).size())),
                                         10000);
                if (!warnings.isEmpty())
                    showWarnings(QStringLiteral("Creating archive"), QStringLiteral("Archive created with warnings."),
                                 warnings, QMessageBox::Warning);
                if (m_headless)
                    return;
                const auto ans = QMessageBox::question(
                    this, QStringLiteral("Archive created"),
                    QStringLiteral("\"%1\" was created successfully.\nOpen the archive now?").arg(QFileInfo(opt.outputPath).fileName()),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (ans == QMessageBox::Yes)
                    openArchive(opt.outputPath);
            });
}

void MainWindow::showExtractResult(const Result &r, const ExtractRequest &req)
{
    if (!r.ok) {
        if (!r.canceled)
            QMessageBox::critical(this, QStringLiteral("Failed to extract"), r.error);
        else
            showStatus(QStringLiteral("Extraction canceled."), 6000);
        return;
    }
    QString msg = QStringLiteral("Done: %1 items extracted to %2").arg(r.processed).arg(QDir::toNativeSeparators(req.destDir));
    if (r.skipped > 0)
        msg += QStringLiteral(" (%1 skipped)").arg(r.skipped);
    showStatus(msg, 10000);
    if (!r.warnings.isEmpty())
        showWarnings(QStringLiteral("Extract"), QStringLiteral("Finished with warnings."), r.warnings, QMessageBox::Warning);
    if (req.openFolder)
        QDesktopServices::openUrl(QUrl::fromLocalFile(req.destDir));
}

void MainWindow::onExtractTo()
{
    if (!hasArchive())
        return;
    const QStringList sel = selectedPaths();
    const bool all = sel.isEmpty();
    const QString scope = all ? QStringLiteral("All archive contents: %1 files (%2)").arg(m_info.fileCount).arg(formatSize(m_info.totalSize))
                              : QStringLiteral("%1 selected items (%2)").arg(sel.size()).arg(formatSize(m_model->totalSizeOf(sel)));

    ExtractDialog dlg(QFileInfo(m_archivePath).absolutePath(), archiveBaseName(), scope, all, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const ExtractRequest req = dlg.request();

    ExtractOptions o;
    o.archivePath = m_archivePath;
    o.destDir = req.destDir;
    o.selection = sel;
    o.overwrite = req.overwrite;
    o.keepPaths = req.keepPaths;
    o.totalBytes = all ? m_info.totalSize : m_model->totalSizeOf(sel);
    runExtract(o, QStringLiteral("Extracting"), [this, req](const Result &r) { showExtractResult(r, req); });
}

void MainWindow::onExtractHere()
{
    if (!hasArchive())
        return;
    const QStringList sel = selectedPaths();
    const bool all = sel.isEmpty();

    ExtractRequest req;
    req.destDir = QFileInfo(m_archivePath).absolutePath();
    // Ekstrak cerdas: bila arsip punya banyak item di akar, taruh dalam subfolder agar tidak berantakan.
    if (all && m_model->topLevelCount() > 1)
        req.destDir = QDir(req.destDir).filePath(archiveBaseName());
    req.overwrite = OverwriteMode::Rename;
    req.keepPaths = true;

    ExtractOptions o;
    o.archivePath = m_archivePath;
    o.destDir = req.destDir;
    o.selection = sel;
    o.overwrite = req.overwrite;
    o.keepPaths = true;
    o.totalBytes = all ? m_info.totalSize : m_model->totalSizeOf(sel);
    runExtract(o, QStringLiteral("Extracting"), [this, req](const Result &r) { showExtractResult(r, req); });
}

void MainWindow::onAddFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Add files"));
    if (files.isEmpty())
        return;
    addToArchive(files);
}

void MainWindow::onAddFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Add folder"));
    if (dir.isEmpty())
        return;
    addToArchive({dir});
}

void MainWindow::addToArchive(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    if (!hasArchive()) {
        createArchiveFrom(paths);
        return;
    }
    if (!m_info.writable) {
        QMessageBox::information(this, QStringLiteral("Add files"),
                                 QStringLiteral("Archives in %1 format are read-only in BeeRAR.\n"
                                                "Extract their contents, then create a new archive (ZIP or 7-Zip).")
                                     .arg(m_info.format));
        return;
    }

    ModifyOptions o;
    o.archivePath = m_archivePath;
    o.format = m_info.writeFormat;
    o.encrypt = m_info.encrypted && m_info.writeFormat == Format::Zip;
    o.addInputs = paths;
    o.prefix = m_model->isFiltering() ? QString() : m_curDir;
    o.existingBytes = m_info.totalSize;
    runModify(o, QStringLiteral("Adding to archive"));
}

void MainWindow::onDelete()
{
    if (!hasArchive() || !m_info.writable)
        return;
    const QStringList sel = selectedPaths();
    if (sel.isEmpty())
        return;
    const QString what = sel.size() == 1 ? QStringLiteral("\"%1\"").arg(ArchiveModel::nameOf(sel.first()))
                                         : QStringLiteral("%1 items").arg(sel.size());
    const auto ans = QMessageBox::warning(
        this, QStringLiteral("Delete from archive"),
        QStringLiteral("Delete %1 from the archive?\nThe archive will be rewritten and this action cannot be undone.").arg(what),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (ans != QMessageBox::Yes)
        return;

    ModifyOptions o;
    o.archivePath = m_archivePath;
    o.format = m_info.writeFormat;
    o.encrypt = m_info.encrypted && m_info.writeFormat == Format::Zip;
    o.removePaths = sel;
    o.existingBytes = m_info.totalSize;
    runModify(o, QStringLiteral("Deleting from archive"));
}

void MainWindow::onTest()
{
    if (!hasArchive())
        return;
    if (m_info.encrypted && m_password.isEmpty() && !askPassword(false))
        return;
    const QString path = m_archivePath;
    const QString pw = m_password;
    const qint64 total = m_info.totalSize;
    runTask(QStringLiteral("Testing archive"),
            [path, pw, total](const ProgressFn &p, const CancelFlag &c) {
                return ArchiveEngine::test(path, pw, total, p, c);
            },
            [this](const Result &r) {
                if (r.canceled)
                    return;
                if (r.needsPassword) {
                    if (askPassword(r.wrongPassword))
                        onTest();
                    return;
                }
                if (r.ok) {
                    QMessageBox::information(this, QStringLiteral("Archive test"),
                                             QStringLiteral("No errors found.\n%1 files checked.").arg(r.processed));
                } else {
                    showWarnings(QStringLiteral("Archive test"), r.error, r.warnings, QMessageBox::Critical);
                }
            });
}

void MainWindow::onInfo()
{
    if (!hasArchive())
        return;
    AppDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Archive info"));
    dlg.setMinimumWidth(480);

    auto *title = new QLabel(QFileInfo(m_archivePath).fileName(), &dlg);
    title->setObjectName(QStringLiteral("dialogTitle"));
    title->setWordWrap(true);
    auto *icon = new QLabel(&dlg);
    icon->setPixmap(Theme::pixmap(QStringLiteral("archive"), 32, Theme::primary));

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(24);
    form->setVerticalSpacing(8);
    auto add = [&](const QString &k, const QString &v) {
        auto *kl = new QLabel(k, &dlg);
        kl->setObjectName(QStringLiteral("hint"));
        auto *vl = new QLabel(v, &dlg);
        vl->setWordWrap(true);
        vl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(kl, vl);
    };
    const double ratio = m_info.totalSize > 0 ? 100.0 * double(m_info.archiveSize) / double(m_info.totalSize) : 0.0;
    add(QStringLiteral("Location"), QDir::toNativeSeparators(QFileInfo(m_archivePath).absolutePath()));
    add(QStringLiteral("Format"), m_info.detail.isEmpty() ? m_info.format : QStringLiteral("%1 — %2").arg(m_info.format, m_info.detail));
    if (!m_info.compression.isEmpty())
        add(QStringLiteral("Outer compression"), m_info.compression);
    add(QStringLiteral("Archive size"), formatSize(m_info.archiveSize));
    add(QStringLiteral("Original size"), formatSize(m_info.totalSize));
    if (m_info.totalSize > 0)
        add(QStringLiteral("Ratio"), QStringLiteral("%1%").arg(ratio, 0, 'f', 1));
    add(QStringLiteral("Isi"), QStringLiteral("%1 files, %2 folders").arg(m_info.fileCount).arg(m_info.dirCount));
    add(QStringLiteral("Password protected"), m_info.encrypted ? QStringLiteral("Yes") : QStringLiteral("No"));
    add(QStringLiteral("Modifiable"), m_info.writable ? QStringLiteral("Yes (add and delete)")
                                                       : QStringLiteral("No (read-only)"));
    if (m_info.modified.isValid())
        add(QStringLiteral("Last modified"), QLocale().toString(m_info.modified, QLocale::LongFormat));

    auto *close = new QPushButton(QStringLiteral("Close"), &dlg);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);

    auto *head = new QHBoxLayout;
    head->addWidget(icon);
    head->addWidget(title, 1);
    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch(1);
    btnRow->addWidget(close);
    auto *lay = dlg.contentLayout();
    lay->setSpacing(14);
    lay->addLayout(head);
    lay->addLayout(form);
    lay->addLayout(btnRow);
    dlg.exec();
}

void MainWindow::onUp()
{
    if (!hasArchive() || m_curDir.isEmpty())
        return;
    navigate(ArchiveModel::parentOf(m_curDir));
}

void MainWindow::onAbout()
{
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("About BeeRAR"));
    box.setIconPixmap(Theme::pixmap(QStringLiteral("bee"), 64));
    box.setText(QStringLiteral("<b>BeeRAR %1</b>").arg(QCoreApplication::applicationVersion()));
    box.setInformativeText(
        QStringLiteral("A lightweight archive manager built with Qt and libarchive.\n\n"
                       "Reads: ZIP, 7-Zip, RAR/RAR5, TAR (gz, bz2, xz, zst), ISO, CAB, LZH, CPIO, and more.\n"
                       "Creates: ZIP (with AES-256 password), 7-Zip, TAR.GZ, TAR.BZ2, TAR.XZ, TAR.ZST, TAR.\n\n"
                       "The RAR format is proprietary to RARLAB: BeeRAR can open it but cannot create .rar files."));
    box.exec();
}

// ============================================================ interaksi daftar

void MainWindow::onItemActivated(const QModelIndex &proxyIndex)
{
    if (!proxyIndex.isValid())
        return;
    const QString path = proxyIndex.data(ArchiveModel::PathRole).toString();
    if (proxyIndex.data(ArchiveModel::IsDirRole).toBool()) {
        if (!m_search->text().isEmpty()) {
            m_search->blockSignals(true);
            m_search->clear();
            m_search->blockSignals(false);
            m_model->setFilter(QString());
        }
        navigate(path);
    } else {
        openEntry(path);
    }
}

void MainWindow::openEntry(const QString &path)
{
    const ArchiveEntry *e = m_model->entry(path);
    if (!e || e->isDir)
        return;
    if (!m_tmp.isValid()) {
        QMessageBox::warning(this, QStringLiteral("Open file"), QStringLiteral("Temporary folder unavailable."));
        return;
    }
    const QString dest = QDir(m_tmp.path()).filePath(QString::number(++m_tmpCounter));
    const QString fileName = ArchiveModel::nameOf(path);

    ExtractOptions o;
    o.archivePath = m_archivePath;
    o.destDir = dest;
    o.selection = {path};
    o.overwrite = OverwriteMode::Overwrite;
    o.keepPaths = false;
    o.totalBytes = e->size;
    runExtract(o, QStringLiteral("Opening file"), [this, dest, fileName](const Result &r) {
        if (!r.ok) {
            if (!r.canceled)
                QMessageBox::critical(this, QStringLiteral("Open file"), r.error);
            return;
        }
        const QString out = QDir(dest).filePath(fileName);
        if (!QFileInfo::exists(out)) {
            QMessageBox::warning(this, QStringLiteral("Open file"), QStringLiteral("File could not be extracted."));
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(out));
    });
}

void MainWindow::showContextMenu(const QPoint &pos)
{
    if (!hasArchive())
        return;
    const QModelIndex idx = m_view->indexAt(pos);
    if (idx.isValid() && !m_view->selectionModel()->isSelected(idx)) {
        m_view->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        m_view->setCurrentIndex(idx);
    }
    QMenu menu(this);
    if (idx.isValid()) {
        menu.addAction(m_actOpenItem);
        menu.addAction(m_actExtract);
        menu.addAction(m_actExtractHere);
        menu.addSeparator();
        menu.addAction(m_actDelete);
    } else {
        menu.addAction(m_actAddFiles);
        menu.addAction(m_actAddFolder);
        menu.addSeparator();
        menu.addAction(m_actExtract);
        menu.addAction(m_actExtractHere);
    }
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

// ============================================================ drag & drop

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls()) {
        for (const QUrl &u : e->mimeData()->urls()) {
            if (u.isLocalFile()) {
                e->acceptProposedAction();
                return;
            }
        }
    }
}

void MainWindow::dropEvent(QDropEvent *e)
{
    QStringList paths;
    for (const QUrl &u : e->mimeData()->urls()) {
        if (u.isLocalFile())
            paths << u.toLocalFile();
    }
    if (paths.isEmpty())
        return;
    e->acceptProposedAction();
    // Proses setelah event selesai agar sumber drag (file manager) tidak terblokir.
    QTimer::singleShot(0, this, [this, paths]() { handleDrop(paths); });
}

void MainWindow::handleDrop(const QStringList &paths)
{
    if (m_busy)
        return;
    // Satu berkas yang ternyata arsip -> buka. Selain itu -> tambah ke arsip / buat arsip baru.
    if (paths.size() == 1 && QFileInfo(paths.first()).isFile()) {
        const QString path = paths.first();
        loadArchive(path, QString(), [this, path, paths](bool ok, const Result &r) {
            if (ok || r.canceled)
                return;
            const bool notArchive = r.error.contains(QStringLiteral("not a recognized archive"));
            if (!notArchive) {
                QMessageBox::warning(this, QStringLiteral("Unable to open archive"),
                                     QStringLiteral("%1\n\n%2").arg(QFileInfo(path).fileName(), r.error));
                return;
            }
            if (hasArchive()) {
                const auto ans = QMessageBox::question(
                    this, QStringLiteral("Add to archive"),
                    QStringLiteral("\"%1\" is not an archive. Add it to \"%2\"?")
                        .arg(QFileInfo(path).fileName(), QFileInfo(m_archivePath).fileName()),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
                if (ans == QMessageBox::Yes)
                    addToArchive(paths);
            } else {
                createArchiveFrom(paths);
            }
        });
        return;
    }

    if (hasArchive()) {
        const auto ans = QMessageBox::question(
            this, QStringLiteral("Add to archive"),
            QStringLiteral("Add %1 items to \"%2\"?").arg(paths.size()).arg(QFileInfo(m_archivePath).fileName()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (ans == QMessageBox::Yes)
            addToArchive(paths);
    } else {
        createArchiveFrom(paths);
    }
}

// ============================================================ baris perintah

void MainWindow::extractCommand(const QStringList &files, bool alwaysSubfolder)
{
    m_headless = true;
    if (files.isEmpty()) {
        QCoreApplication::quit();
        return;
    }
    const QString path = files.first();
    const QStringList rest = files.mid(1);

    loadArchive(path, QString(), [this, path, rest, alwaysSubfolder](bool ok, const Result &r) {
        if (!ok) {
            if (!r.canceled)
                QMessageBox::warning(nullptr, QStringLiteral("Unable to open archive"),
                                     QStringLiteral("%1\n\n%2").arg(QFileInfo(path).fileName(), r.error));
            extractCommand(rest, alwaysSubfolder);
            return;
        }
        ExtractRequest req;
        req.destDir = QFileInfo(path).absolutePath();
        if (alwaysSubfolder || m_model->topLevelCount() > 1)
            req.destDir = QDir(req.destDir).filePath(archiveBaseName());
        req.overwrite = OverwriteMode::Rename;

        ExtractOptions o;
        o.archivePath = m_archivePath;
        o.destDir = req.destDir;
        o.overwrite = req.overwrite;
        o.keepPaths = true;
        o.totalBytes = m_info.totalSize;
        runExtract(o, QStringLiteral("Extracting %1").arg(QFileInfo(path).fileName()),
                   [this, req, rest, alwaysSubfolder](const Result &er) {
                       if (!er.ok && !er.canceled)
                           QMessageBox::critical(nullptr, QStringLiteral("Failed to extract"), er.error);
                       else if (er.ok && !er.warnings.isEmpty())
                           showWarnings(QStringLiteral("Extract"), QStringLiteral("Finished with warnings."),
                                        er.warnings, QMessageBox::Warning);
                       extractCommand(rest, alwaysSubfolder);
                   });
    });
}

void MainWindow::showStatus(const QString &text, int timeoutMs)
{
    m_status->setText(text);
    if (timeoutMs > 0)
        m_statusTimer->start(timeoutMs);
    else
        m_statusTimer->stop();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *e)
{
    if (watched == m_shadowHost && e->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent *>(e);
        if (me->button() == Qt::LeftButton) {
            const QRect r = m_shadowHost->rect();
            const int edge = 8;
            Qt::Edges edges;
            if (me->pos().x() <= edge) edges |= Qt::LeftEdge;
            if (me->pos().x() >= r.width() - edge) edges |= Qt::RightEdge;
            if (me->pos().y() <= edge) edges |= Qt::TopEdge;
            if (me->pos().y() >= r.height() - edge) edges |= Qt::BottomEdge;
            if (edges && windowHandle()) {
                windowHandle()->startSystemResize(edges);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, e);
}

void MainWindow::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::WindowStateChange) {
        const bool rounded = !isMaximized();
        const int margin = rounded ? kShadowMargin : 0;
        if (m_shadowHost && m_shadowHost->layout())
            m_shadowHost->layout()->setContentsMargins(margin, margin, margin, margin);
        if (m_shadowEffect) {
            m_shadowEffect->setInsets(QMargins(margin, margin, margin, margin));
            m_shadowEffect->setRadius(rounded ? 10.0 : 0.0);
        }
        if (m_frame)
            m_frame->setRounded(rounded);
        if (m_winControls)
            m_winControls->setVisible(!isMaximized());
    }
    QMainWindow::changeEvent(e);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (m_busy) {
        const auto ans = QMessageBox::question(this, QStringLiteral("BeeRAR"),
                                               QStringLiteral("A task is still running. Quit anyway?"),
                                               QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) {
            e->ignore();
            return;
        }
    }
    QSettings s;
    s.setValue(QStringLiteral("window/geometry"), saveGeometry());
    s.setValue(QStringLiteral("window/layoutVersion"), 3);
    e->accept();
}

} // namespace Bee
