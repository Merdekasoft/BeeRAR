#include "Dialogs.h"

#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace Bee {

namespace {

QLabel *sectionLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

QPushButton *textButton(const QString &text, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setProperty("textButton", true);
    b->setAutoDefault(false);
    return b;
}

QString stripKnownExtension(const QString &name)
{
    static const char *exts[] = {".tar.gz", ".tar.bz2", ".tar.xz", ".tar.zst", ".tar", ".zip", ".7z", ".rar"};
    for (const char *e : exts) {
        if (name.endsWith(QLatin1String(e), Qt::CaseInsensitive))
            return name.left(name.size() - int(qstrlen(e)));
    }
    return name;
}

} // namespace

// ============================================================ CreateArchiveDialog

CreateArchiveDialog::CreateArchiveDialog(const QStringList &inputs, const QString &fallbackDir,
                                         QWidget *parent)
    : AppDialog(parent)
    , m_fallbackDir(fallbackDir)
{
    setWindowTitle(QStringLiteral("Create archive"));
    setMinimumWidth(600);
    setMaximumHeight(450);
    resize(600, 400);

    m_out = new QLineEdit(this);
    m_out->setPlaceholderText(QStringLiteral("Archive name and location"));
    auto *browse = new QPushButton(QStringLiteral("Browse…"), this);
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, &CreateArchiveDialog::browseOutput);
    connect(m_out, &QLineEdit::textEdited, this, [this]() { m_userEditedName = true; });
    auto *outRow = new QHBoxLayout;
    outRow->addWidget(m_out, 1);
    outRow->addWidget(browse);

    m_format = new QComboBox(this);
    m_format->addItem(QStringLiteral("ZIP (.zip) — most compatible"), int(Format::Zip));
    m_format->addItem(QStringLiteral("7-Zip (.7z) — best compression"), int(Format::SevenZip));
    if (ArchiveEngine::hasRarCreator())
        m_format->addItem(QStringLiteral("RAR (.rar) — RAR5 via rar tool"), int(Format::Rar));
    m_format->addItem(QStringLiteral("TAR.GZ (.tar.gz)"), int(Format::TarGz));
    m_format->addItem(QStringLiteral("TAR.XZ (.tar.xz)"), int(Format::TarXz));
    m_format->addItem(QStringLiteral("TAR.BZ2 (.tar.bz2)"), int(Format::TarBz2));
    m_format->addItem(QStringLiteral("TAR.ZST (.tar.zst)"), int(Format::TarZst));
    m_format->addItem(QStringLiteral("TAR (.tar) — no compression"), int(Format::Tar));
    connect(m_format, &QComboBox::currentIndexChanged, this, &CreateArchiveDialog::onFormatChanged);

    m_level = new QComboBox(this);
    m_level->addItem(QStringLiteral("Store only (no compression)"), 0);
    m_level->addItem(QStringLiteral("Fastest"), 1);
    m_level->addItem(QStringLiteral("Fast"), 3);
    m_level->addItem(QStringLiteral("Normal"), 6);
    m_level->addItem(QStringLiteral("Maximum (slower)"), 9);
    m_level->setCurrentIndex(3);

    m_pass = new QLineEdit(this);
    m_pass->setEchoMode(QLineEdit::Password);
    m_pass->setPlaceholderText(QStringLiteral("Password (optional)"));
    m_pass2 = new QLineEdit(this);
    m_pass2->setEchoMode(QLineEdit::Password);
    m_pass2->setPlaceholderText(QStringLiteral("Repeat password"));
    m_showPass = new QCheckBox(QStringLiteral("Show password"), this);
    connect(m_showPass, &QCheckBox::toggled, this, [this](bool on) {
        const auto mode = on ? QLineEdit::Normal : QLineEdit::Password;
        m_pass->setEchoMode(mode);
        m_pass2->setEchoMode(mode);
    });
    m_passHint = new QLabel(this);
    m_passHint->setObjectName(QStringLiteral("hint"));
    m_passHint->setWordWrap(true);

    m_list = new QListWidget(this);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setMinimumHeight(80);
    m_list->setIconSize(QSize(20, 20));
    auto *addF = textButton(QStringLiteral("Add files"), this);
    auto *addD = textButton(QStringLiteral("Add folder"), this);
    auto *rem = textButton(QStringLiteral("Remove from list"), this);
    connect(addF, &QPushButton::clicked, this, &CreateArchiveDialog::addFiles);
    connect(addD, &QPushButton::clicked, this, &CreateArchiveDialog::addFolder);
    connect(rem, &QPushButton::clicked, this, &CreateArchiveDialog::removeSelected);
    auto *listBtns = new QHBoxLayout;
    listBtns->addWidget(addF);
    listBtns->addWidget(addD);
    listBtns->addStretch(1);
    listBtns->addWidget(rem);

    m_delete = new QCheckBox(QStringLiteral("Delete original files after successful archiving"), this);

    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setProperty("textButton", true);
    cancel->setAutoDefault(false);
    auto *ok = new QPushButton(QStringLiteral("Create archive"), this);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    btns->addWidget(cancel);
    btns->addWidget(ok);

    auto *lay = contentLayout();
    lay->setSpacing(4);

    // 2 kolom: kiri = form, kanan = isi arsip
    auto *columns = new QHBoxLayout;
    columns->setSpacing(12);

    auto *left = new QVBoxLayout;
    left->setSpacing(4);
    left->addWidget(sectionLabel(QStringLiteral("NAME AND LOCATION"), this));
    left->addLayout(outRow);
    left->addSpacing(4);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->addWidget(sectionLabel(QStringLiteral("FORMAT"), this), 0, 0);
    grid->addWidget(sectionLabel(QStringLiteral("COMPRESSION"), this), 0, 1);
    grid->addWidget(m_format, 1, 0);
    grid->addWidget(m_level, 1, 1);
    grid->setColumnStretch(0, 3);
    grid->setColumnStretch(1, 2);
    left->addLayout(grid);
    left->addSpacing(4);

    left->addWidget(sectionLabel(QStringLiteral("PASSWORD PROTECTION"), this));
    auto *passRow = new QHBoxLayout;
    passRow->addWidget(m_pass);
    passRow->addWidget(m_pass2);
    left->addLayout(passRow);
    left->addWidget(m_showPass);
    left->addWidget(m_passHint);

    auto *right = new QVBoxLayout;
    right->setSpacing(4);
    right->addWidget(sectionLabel(QStringLiteral("ARCHIVE CONTENTS"), this));
    right->addWidget(m_list, 1);
    right->addLayout(listBtns);
    right->addWidget(m_delete);

    columns->addLayout(left, 1);
    columns->addLayout(right, 2);
    lay->addLayout(columns);
    lay->addSpacing(4);
    lay->addLayout(btns);

    for (const QString &p : inputs)
        addInput(p);
    suggestName();
    onFormatChanged();
}

void CreateArchiveDialog::addInput(const QString &path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->data(Qt::UserRole).toString() == abs)
            return;
    }
    const bool isDir = QFileInfo(abs).isDir();
    auto *it = new QListWidgetItem(Theme::icon(isDir ? QStringLiteral("folder-fill")
                                                     : QStringLiteral("file-fill")),
                                   abs, m_list);
    it->setData(Qt::UserRole, abs);
    it->setToolTip(abs);
    if (!m_userEditedName)
        suggestName();
}

Format CreateArchiveDialog::currentFormat() const
{
    return Format(m_format->currentData().toInt());
}

void CreateArchiveDialog::suggestName()
{
    if (m_userEditedName)
        return;
    QString dir = m_fallbackDir;
    QString base = QStringLiteral("Archive");
    if (m_list->count() > 0) {
        const QFileInfo first(m_list->item(0)->data(Qt::UserRole).toString());
        if (m_list->count() == 1)
            base = first.isDir() ? first.fileName() : first.completeBaseName();
        else
            base = first.absoluteDir().dirName();
        if (base.isEmpty())
            base = QStringLiteral("Archive");
        if (first.absoluteDir().exists() && QFileInfo(first.absolutePath()).isWritable())
            dir = first.absolutePath();
    }
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    m_out->setText(QDir(dir).filePath(base + ArchiveEngine::formatExtension(currentFormat())));
}

void CreateArchiveDialog::applyExtension()
{
    const QString cur = m_out->text().trimmed();
    if (cur.isEmpty())
        return;
    const QFileInfo fi(cur);
    const QString base = stripKnownExtension(fi.fileName());
    m_out->setText(QDir(fi.absolutePath()).filePath(base + ArchiveEngine::formatExtension(currentFormat())));
}

void CreateArchiveDialog::onFormatChanged()
{
    const Format f = currentFormat();
    const bool pw = ArchiveEngine::supportsPassword(f);
    m_pass->setEnabled(pw);
    m_pass2->setEnabled(pw);
    m_showPass->setEnabled(pw);
    if (!pw) {
        m_pass->clear();
        m_pass2->clear();
    }
    m_passHint->setText(pw ? (f == Format::Rar
                                  ? QStringLiteral("RAR is protected by the rar tool. File names remain visible.")
                                  : QStringLiteral("ZIP is encrypted with AES-256. File names inside the archive remain visible."))
                           : QStringLiteral("Passwords are only available for ZIP and RAR formats."));
    m_level->setEnabled(f != Format::Tar);
    applyExtension();
}

void CreateArchiveDialog::browseOutput()
{
    const QString filter = QStringLiteral("Archive (*.zip *.7z *.rar *.tar *.tar.gz *.tar.bz2 *.tar.xz *.tar.zst)");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save archive as"),
                                                      m_out->text(), filter, nullptr,
                                                      QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    m_out->setText(path);
    m_userEditedName = true;
    Format f;
    if (ArchiveEngine::formatFromFileName(path, f)) {
        const int idx = m_format->findData(int(f));
        if (idx >= 0)
            m_format->setCurrentIndex(idx);
    } else {
        applyExtension();
    }
}

void CreateArchiveDialog::addFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Add files"));
    for (const QString &f : files)
        addInput(f);
}

void CreateArchiveDialog::addFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Add folder"));
    if (!dir.isEmpty())
        addInput(dir);
}

void CreateArchiveDialog::removeSelected()
{
    qDeleteAll(m_list->selectedItems());
}

CreateOptions CreateArchiveDialog::options() const
{
    CreateOptions o;
    o.outputPath = QDir::cleanPath(m_out->text().trimmed());
    o.format = currentFormat();
    o.level = m_level->currentData().toInt();
    o.password = ArchiveEngine::supportsPassword(o.format) ? m_pass->text() : QString();
    for (int i = 0; i < m_list->count(); ++i)
        o.inputs << m_list->item(i)->data(Qt::UserRole).toString();
    return o;
}

bool CreateArchiveDialog::deleteSources() const
{
    return m_delete->isChecked();
}

void CreateArchiveDialog::accept()
{
    const CreateOptions o = options();
    if (o.inputs.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Add at least one file or folder."));
        return;
    }
    if (m_out->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Enter an archive name first."));
        return;
    }
    if (m_pass->text() != m_pass2->text()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Password and confirmation do not match."));
        return;
    }

    // Pastikan ekstensi sesuai format yang dipilih.
    QString out = o.outputPath;
    Format f;
    if (!ArchiveEngine::formatFromFileName(out, f) || f != o.format) {
        out = QDir(QFileInfo(out).absolutePath()).filePath(stripKnownExtension(QFileInfo(out).fileName())
                                                         + ArchiveEngine::formatExtension(o.format));
        m_out->setText(out);
    }
    const QFileInfo oi(out);
    if (!oi.absoluteDir().exists()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Destination folder does not exist:\n%1").arg(oi.absolutePath()));
        return;
    }
    if (!QFileInfo(oi.absolutePath()).isWritable()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Destination folder is not writable:\n%1").arg(oi.absolutePath()));
        return;
    }
    if (oi.exists()) {
        const auto r = QMessageBox::question(this, windowTitle(),
                                             QStringLiteral("\"%1\" already exists. Overwrite?").arg(oi.fileName()),
                                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (r != QMessageBox::Yes)
            return;
    }
    if (m_delete->isChecked()) {
        const auto r = QMessageBox::warning(
            this, windowTitle(),
            QStringLiteral("Original files will be permanently deleted after the archive is created. Continue?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (r != QMessageBox::Yes)
            return;
    }
    QDialog::accept();
}

// ============================================================ ExtractDialog

ExtractDialog::ExtractDialog(const QString &defaultDir, const QString &archiveBaseName,
                             const QString &scopeText, bool subfolderDefault, QWidget *parent)
    : AppDialog(parent)
    , m_baseName(archiveBaseName)
{
    setWindowTitle(QStringLiteral("Extract to"));
    setMinimumWidth(520);

    QSettings s;
    const QString last = s.value(QStringLiteral("extract/lastDir"), defaultDir).toString();

    auto *scope = new QLabel(scopeText, this);
    scope->setObjectName(QStringLiteral("hint"));

    m_dest = new QLineEdit(last.isEmpty() ? defaultDir : last, this);
    auto *browse = new QPushButton(QStringLiteral("Browse…"), this);
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, &ExtractDialog::browse);
    auto *destRow = new QHBoxLayout;
    destRow->addWidget(m_dest, 1);
    destRow->addWidget(browse);

    m_subfolder = new QCheckBox(QStringLiteral("Create subfolder \"%1\"").arg(archiveBaseName), this);
    m_subfolder->setChecked(subfolderDefault);

    m_overwrite = new QComboBox(this);
    m_overwrite->addItem(QStringLiteral("Skip existing files"), int(OverwriteMode::Skip));
    m_overwrite->addItem(QStringLiteral("Overwrite without asking"), int(OverwriteMode::Overwrite));
    m_overwrite->addItem(QStringLiteral("Save with a new name"), int(OverwriteMode::Rename));
    m_overwrite->addItem(QStringLiteral("Overwrite only if newer"), int(OverwriteMode::UpdateNewer));
    const int savedMode = s.value(QStringLiteral("extract/overwrite"), int(OverwriteMode::Skip)).toInt();
    const int idx = m_overwrite->findData(savedMode);
    m_overwrite->setCurrentIndex(idx >= 0 ? idx : 0);

    m_keepPaths = new QCheckBox(QStringLiteral("Preserve folder structure"), this);
    m_keepPaths->setChecked(s.value(QStringLiteral("extract/keepPaths"), true).toBool());
    m_openFolder = new QCheckBox(QStringLiteral("Open folder when finished"), this);
    m_openFolder->setChecked(s.value(QStringLiteral("extract/openFolder"), false).toBool());

    auto *cancel = new QPushButton(QStringLiteral("Cancel"), this);
    cancel->setProperty("textButton", true);
    cancel->setAutoDefault(false);
    auto *ok = new QPushButton(QStringLiteral("Extract"), this);
    ok->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    auto *btns = new QHBoxLayout;
    btns->addStretch(1);
    btns->addWidget(cancel);
    btns->addWidget(ok);

    auto *lay = contentLayout();
    lay->setSpacing(8);
    lay->addWidget(scope);
    lay->addSpacing(6);
    lay->addWidget(sectionLabel(QStringLiteral("DESTINATION FOLDER"), this));
    lay->addLayout(destRow);
    lay->addWidget(m_subfolder);
    lay->addSpacing(6);
    lay->addWidget(sectionLabel(QStringLiteral("IF FILES ALREADY EXIST"), this));
    lay->addWidget(m_overwrite);
    lay->addSpacing(6);
    lay->addWidget(m_keepPaths);
    lay->addWidget(m_openFolder);
    lay->addSpacing(8);
    lay->addLayout(btns);
}

void ExtractDialog::browse()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose destination folder"), m_dest->text());
    if (!dir.isEmpty())
        m_dest->setText(dir);
}

ExtractRequest ExtractDialog::request() const
{
    ExtractRequest r;
    QString dest = QDir::cleanPath(m_dest->text().trimmed());
    if (m_subfolder->isChecked() && !m_baseName.isEmpty())
        dest = QDir(dest).filePath(m_baseName);
    r.destDir = dest;
    r.overwrite = OverwriteMode(m_overwrite->currentData().toInt());
    r.keepPaths = m_keepPaths->isChecked();
    r.openFolder = m_openFolder->isChecked();
    return r;
}

void ExtractDialog::accept()
{
    if (m_dest->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Choose a destination folder first."));
        return;
    }
    QSettings s;
    s.setValue(QStringLiteral("extract/lastDir"), QDir::cleanPath(m_dest->text().trimmed()));
    s.setValue(QStringLiteral("extract/overwrite"), m_overwrite->currentData().toInt());
    s.setValue(QStringLiteral("extract/keepPaths"), m_keepPaths->isChecked());
    s.setValue(QStringLiteral("extract/openFolder"), m_openFolder->isChecked());
    QDialog::accept();
}

} // namespace Bee
