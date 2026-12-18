#pragma once

#include "ArchiveEngine.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QSortFilterProxyModel>

namespace Bee {

// Model satu folder dari isi arsip (atau hasil pencarian di seluruh arsip bila filter diisi).
class ArchiveModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { ColName, ColSize, ColType, ColModified, ColCount };
    enum Role { PathRole = Qt::UserRole + 1, IsDirRole, SizeRole, TimeRole, EncryptedRole };

    explicit ArchiveModel(QObject *parent = nullptr);

    void setEntries(const QVector<ArchiveEntry> &entries);
    void clear();

    void setCurrentDir(const QString &dir);
    QString currentDir() const { return m_dir; }
    void setFilter(const QString &text);
    bool isFiltering() const { return !m_filter.isEmpty(); }

    bool hasPath(const QString &path) const { return m_index.contains(path); }
    int topLevelCount() const { return m_children.value(QString()).size(); }
    bool isDir(const QString &path) const;
    // Ukuran total semua berkas di bawah daftar path (folder dihitung rekursif).
    qint64 totalSizeOf(const QStringList &paths) const;
    int countFilesUnder(const QStringList &paths) const;
    const ArchiveEntry *entry(const QString &path) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    static QString parentOf(const QString &path);
    static QString nameOf(const QString &path);

private:
    void rebuildRows();
    QString typeText(const ArchiveEntry &e) const;

    QVector<ArchiveEntry> m_nodes;
    QHash<QString, int> m_index;
    QHash<QString, QVector<int>> m_children;
    QVector<int> m_rows;
    QString m_dir;
    QString m_filter;
};

class ArchiveSortProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool lessThan(const QModelIndex &l, const QModelIndex &r) const override;
};

} // namespace Bee
