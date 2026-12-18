#include "ArchiveModel.h"

#include "Theme.h"
#include "Util.h"

#include <QCollator>
#include <QLocale>

namespace Bee {

ArchiveModel::ArchiveModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

QString ArchiveModel::parentOf(const QString &path)
{
    const int i = path.lastIndexOf(QLatin1Char('/'));
    return i < 0 ? QString() : path.left(i);
}

QString ArchiveModel::nameOf(const QString &path)
{
    const int i = path.lastIndexOf(QLatin1Char('/'));
    return i < 0 ? path : path.mid(i + 1);
}

void ArchiveModel::setEntries(const QVector<ArchiveEntry> &entries)
{
    beginResetModel();
    m_nodes.clear();
    m_index.clear();
    m_children.clear();
    m_nodes.reserve(entries.size());

    auto addNode = [&](const ArchiveEntry &e) {
        const auto it = m_index.constFind(e.path);
        if (it != m_index.constEnd()) {
            // Entri ganda: yang terakhir menang, tetapi folder tidak menimpa berkas.
            if (!(e.isDir && !m_nodes[it.value()].isDir))
                m_nodes[it.value()] = e;
            return;
        }
        m_index.insert(e.path, m_nodes.size());
        m_nodes.push_back(e);
    };

    for (const ArchiveEntry &e : entries) {
        // Pastikan semua folder induk ada, walau tidak tercantum eksplisit di arsip.
        QString parent = parentOf(e.path);
        QStringList missing;
        while (!parent.isEmpty() && !m_index.contains(parent)) {
            missing.prepend(parent);
            parent = parentOf(parent);
        }
        for (const QString &m : std::as_const(missing)) {
            ArchiveEntry d;
            d.path = m;
            d.isDir = true;
            addNode(d);
        }
        addNode(e);
    }

    for (int i = 0; i < m_nodes.size(); ++i)
        m_children[parentOf(m_nodes[i].path)].push_back(i);

    m_dir.clear();
    m_filter.clear();
    m_rows = m_children.value(QString());
    endResetModel();
}

void ArchiveModel::clear()
{
    setEntries({});
}

void ArchiveModel::setCurrentDir(const QString &dir)
{
    if (dir == m_dir && m_filter.isEmpty())
        return;
    m_dir = dir;
    rebuildRows();
}

void ArchiveModel::setFilter(const QString &text)
{
    const QString t = text.trimmed();
    if (t == m_filter)
        return;
    m_filter = t;
    rebuildRows();
}

void ArchiveModel::rebuildRows()
{
    beginResetModel();
    m_rows.clear();
    if (m_filter.isEmpty()) {
        m_rows = m_children.value(m_dir);
    } else {
        for (int i = 0; i < m_nodes.size(); ++i) {
            if (m_nodes[i].path.contains(m_filter, Qt::CaseInsensitive))
                m_rows.push_back(i);
        }
    }
    endResetModel();
}

bool ArchiveModel::isDir(const QString &path) const
{
    const auto it = m_index.constFind(path);
    return it != m_index.constEnd() && m_nodes[it.value()].isDir;
}

const ArchiveEntry *ArchiveModel::entry(const QString &path) const
{
    const auto it = m_index.constFind(path);
    return it == m_index.constEnd() ? nullptr : &m_nodes[it.value()];
}

static void accumulate(const QVector<ArchiveEntry> &nodes, const QHash<QString, int> &index,
                       const QHash<QString, QVector<int>> &children, const QString &path,
                       qint64 &size, int &files)
{
    const auto it = index.constFind(path);
    if (it == index.constEnd())
        return;
    const ArchiveEntry &e = nodes[it.value()];
    if (!e.isDir) {
        size += e.size;
        ++files;
        return;
    }
    for (int child : children.value(path))
        accumulate(nodes, index, children, nodes[child].path, size, files);
}

qint64 ArchiveModel::totalSizeOf(const QStringList &paths) const
{
    qint64 size = 0;
    int files = 0;
    for (const QString &p : paths)
        accumulate(m_nodes, m_index, m_children, p, size, files);
    return size;
}

int ArchiveModel::countFilesUnder(const QStringList &paths) const
{
    qint64 size = 0;
    int files = 0;
    for (const QString &p : paths)
        accumulate(m_nodes, m_index, m_children, p, size, files);
    return files;
}

int ArchiveModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

int ArchiveModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColCount;
}

QString ArchiveModel::typeText(const ArchiveEntry &e) const
{
    if (e.isDir)
        return QStringLiteral("Folder");
    if (e.isSymlink)
        return QStringLiteral("Symbolic link");
    const QString name = nameOf(e.path);
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return QStringLiteral("File");
    return QStringLiteral("%1 file").arg(name.mid(dot + 1).toUpper());
}

QVariant ArchiveModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const ArchiveEntry &e = m_nodes[m_rows[index.row()]];

    switch (role) {
    case PathRole: return e.path;
    case IsDirRole: return e.isDir;
    case SizeRole: return e.size;
    case TimeRole: return e.modified;
    case EncryptedRole: return e.encrypted;
    case Qt::ToolTipRole:
        return e.path;
    case Qt::TextAlignmentRole:
        if (index.column() == ColSize)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        return int(Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::DecorationRole:
        if (index.column() == ColName) {
            static const QIcon folder = Theme::icon(QStringLiteral("folder-fill"));
            static const QIcon file = Theme::icon(QStringLiteral("file-fill"));
            static const QIcon lock = Theme::icon(QStringLiteral("file-lock-fill"));
            return e.isDir ? folder : (e.encrypted ? lock : file);
        }
        return {};
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColName: return m_filter.isEmpty() ? nameOf(e.path) : e.path;
        case ColSize: return e.isDir ? QString() : formatSize(e.size);
        case ColType: return typeText(e);
        case ColModified:
            return e.modified.isValid() ? QLocale().toString(e.modified, QLocale::ShortFormat) : QString();
        }
        break;
    default:
        break;
    }
    return {};
}

QVariant ArchiveModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal)
        return {};
    if (role == Qt::DisplayRole) {
        switch (section) {
        case ColName: return QStringLiteral("Name");
        case ColSize: return QStringLiteral("Size");
        case ColType: return QStringLiteral("Type");
        case ColModified: return QStringLiteral("Modified");
        }
    }
    if (role == Qt::TextAlignmentRole)
        return int((section == ColSize ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return {};
}

Qt::ItemFlags ArchiveModel::flags(const QModelIndex &index) const
{
    return index.isValid() ? (Qt::ItemIsEnabled | Qt::ItemIsSelectable) : Qt::NoItemFlags;
}

bool ArchiveSortProxy::lessThan(const QModelIndex &l, const QModelIndex &r) const
{
    const bool ld = l.data(ArchiveModel::IsDirRole).toBool();
    const bool rd = r.data(ArchiveModel::IsDirRole).toBool();
    if (ld != rd)
        return sortOrder() == Qt::AscendingOrder ? ld : !ld; // folder selalu di atas

    static QCollator collator = [] {
        QCollator c;
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        return c;
    }();

    switch (l.column()) {
    case ArchiveModel::ColSize:
        return l.data(ArchiveModel::SizeRole).toLongLong() < r.data(ArchiveModel::SizeRole).toLongLong();
    case ArchiveModel::ColModified:
        return l.data(ArchiveModel::TimeRole).toDateTime() < r.data(ArchiveModel::TimeRole).toDateTime();
    case ArchiveModel::ColType: {
        const int c = collator.compare(l.data().toString(), r.data().toString());
        if (c != 0)
            return c < 0;
        break;
    }
    default:
        break;
    }
    return collator.compare(l.sibling(l.row(), ArchiveModel::ColName).data().toString(),
                            r.sibling(r.row(), ArchiveModel::ColName).data().toString())
           < 0;
}

} // namespace Bee
