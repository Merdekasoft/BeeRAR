// Uji alur GUI (platform offscreen): navigasi, cari, hapus, tes, ekstrak, password.
#include "MainWindow.h"
#include "Theme.h"
#include "Util.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QTimer>
#include <QTreeView>

static int g_pass = 0, g_fail = 0;
#define CHECK(c, m) do { if (c) ++g_pass; else { ++g_fail; fprintf(stderr, "GAGAL %d: %s [%s]\n", __LINE__, #c, qPrintable(QString(m))); } } while (0)

static void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

static QAction *act(QWidget *w, const QString &text)
{
    for (QAction *a : w->findChildren<QAction *>())
        if (a->text() == text)
            return a;
    return nullptr;
}

static int selectByName(QTreeView *v, const QString &name, bool add = false)
{
    for (int r = 0; r < v->model()->rowCount(); ++r) {
        const QModelIndex i = v->model()->index(r, 0);
        if (i.data().toString() == name) {
            v->selectionModel()->select(i, (add ? QItemSelectionModel::Select : QItemSelectionModel::ClearAndSelect) | QItemSelectionModel::Rows);
            return r;
        }
    }
    return -1;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Bee::ensureUtf8Locale();
    app.setOrganizationName("BeeRAR-test");
    app.setApplicationName("BeeRAR-flow");
    Bee::Theme::apply(app);
    if (argc < 3)
        return 2;
    const QString zip = argv[1], secret = argv[2], dir = argv[3];
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    QFile::copy(zip, dir + "/a.zip");
    QFile::copy(secret, dir + "/rahasia.zip");

    // Klik otomatis pada dialog modal.
    int messageBoxes = 0;
    QTimer clicker;
    clicker.setInterval(40);
    QObject::connect(&clicker, &QTimer::timeout, [&]() {
        QWidget *m = QApplication::activeModalWidget();
        if (auto *box = qobject_cast<QMessageBox *>(m)) {
            ++messageBoxes;
            for (auto b : {QMessageBox::Yes, QMessageBox::Ok}) {
                if (auto *btn = box->button(b)) {
                    btn->click();
                    return;
                }
            }
        } else if (auto *in = qobject_cast<QInputDialog *>(m)) {
            in->setTextValue("kata-sandi");
            in->accept();
        }
    });
    clicker.start();

    Bee::MainWindow w;
    w.resize(1000, 660);
    w.show();
    w.openArchive(dir + "/a.zip");
    wait(900);

    auto *view = w.findChild<QTreeView *>();
    CHECK(view && view->model()->rowCount() == 1, "akar berisi 1 folder (fixture)");
    emit view->activated(view->model()->index(0, 0));
    wait(200);
    {
        QStringList names;
        for (int r = 0; r < view->model()->rowCount(); ++r)
            names << view->model()->index(r, 0).data().toString();
        fprintf(stderr, "isi fixture: %s\n", qPrintable(names.join(" | ")));
    }
    CHECK(view->model()->rowCount() == 8, QString("isi fixture: %1").arg(view->model()->rowCount()));
    // folder harus di atas berkas
    CHECK(view->model()->index(0, 0).data(Qt::UserRole + 2).toBool() && view->model()->index(1, 0).data(Qt::UserRole + 2).toBool(), "folder di atas");
    w.grab().save(dir + "/flow_fixture.png");

    // cari
    auto *search = w.findChild<QLineEdit *>();
    search->setText("dokumen");
    wait(500);
    CHECK(view->model()->rowCount() == 1, QString("hasil cari: %1").arg(view->model()->rowCount()));
    w.grab().save(dir + "/flow_search.png");
    search->clear();
    wait(500);
    CHECK(view->model()->rowCount() == 8, "setelah cari dibersihkan");

    // hapus readme.txt
    CHECK(selectByName(view, "readme.txt") >= 0, "readme ada");
    act(&w, "Delete")->trigger();
    wait(2500);
    CHECK(view->model()->rowCount() == 7, QString("setelah hapus: %1").arg(view->model()->rowCount()));
    CHECK(selectByName(view, "readme.txt") < 0, "readme sudah hilang");
    QString o;
    {
        QProcess p;
        p.start("unzip", {"-tq", dir + "/a.zip"});
        p.waitForFinished();
        CHECK(p.exitCode() == 0, QString::fromUtf8(p.readAll()));
    }

    // tes
    const int before = messageBoxes;
    act(&w, "Test")->trigger();
    wait(1500);
    CHECK(messageBoxes == before + 1, "dialog hasil tes muncul");

    // ekstrak di sini: pilih semua -> langsung di folder arsip
    view->selectAll();
    act(&w, "Extract here")->trigger();
    wait(2500);
    CHECK(QFileInfo::exists(dir + "/fixture/besar.bin") && QFileInfo::exists(dir + "/fixture/héllo wörld.txt"), "hasil ekstrak");
    CHECK(!QFileInfo::exists(dir + "/fixture/readme.txt"), "readme yang dihapus tidak ikut");

    // naik folder via aksi
    act(&w, "Go up one folder")->trigger();
    wait(200);
    CHECK(view->model()->rowCount() == 1, "kembali ke akar");

    // arsip berpassword: dialog password diisi otomatis
    w.openArchive(dir + "/rahasia.zip");
    wait(900);
    CHECK(view->model()->rowCount() == 3, QString("isi rahasia.zip: %1").arg(view->model()->rowCount()));
    act(&w, "Extract here")->trigger();
    wait(2500);
    CHECK(QFileInfo::exists(dir + "/rahasia/readme.txt") && QFileInfo(dir + "/rahasia/besar.bin").size() > 3000000, "ekstrak berpassword");
    w.grab().save(dir + "/flow_secret.png");

    // tutup arsip
    act(&w, "Close archive")->trigger();
    wait(200);
    CHECK(w.windowTitle() == "BeeRAR", "judul kembali");

    std::printf("LULUS: %d   GAGAL: %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
