// 第二阶段数据库改造的控制台实测（不依赖 GUI，直连本机达梦 DM8）：
//   ① 板1 先写速度/位移 1/2 列，PLC 后到同时间戳 → 应 UPDATE 补 3/4 列（一行四列）
//   ② 仅 PLC 一批（T2，模拟自判单独采）→ 速度 3/4 列 + 碟簧/油压/温度 各自成行
//   ③ 仅板卡2 一批（T3）→ 打击力行
//   ④ queryList 五表合并 → 应 3 行，来源依次 板卡1+PLC / PLC / 板卡2
//   ⑤ queryStrike(T2) 就近回放 → PLC 两路有数、板1 两路为空、打击力 60s 外不命中
// 测试数据用 2030-01-01 时间戳（与真实数据零冲突），测完用 disql 清理。
#include <QCoreApplication>
#include <QThread>
#include <QTimer>
#include <QDateTime>
#include <QDebug>
#include "database.h"

static QString tstr(qint64 ms)
{
    return QDateTime::fromMSecsSinceEpoch(ms).toString("yyyy-MM-dd HH:mm:ss.zzz");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qRegisterMetaType<QVector<float>>("QVector<float>");
    qRegisterMetaType<QVector<QVector<float>>>("QVector<QVector<float>>");

    auto *db = new database();
    auto *t = new QThread();
    db->moveToThread(t);
    QObject::connect(t, &QThread::started, db, &database::initDatabaseThread);
    QObject::connect(t, &QThread::finished, db, &database::deleteLater);
    t->start();

    const qint64 T1 = QDateTime::fromString(QStringLiteral("2030-01-01 10:00:00.000"),
                                            QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                          .toMSecsSinceEpoch();
    const qint64 T2 = T1 + 60000;    // 仅 PLC（自判单独采的一批）
    const qint64 T3 = T1 + 120000;   // 仅板卡2

    QObject::connect(db, &database::databaseError, [](const QString &m) {
        qDebug() << "[ERR]" << m;
    });
    QObject::connect(db, &database::databaseHealthChanged, [](bool ok, const QString &m) {
        qDebug() << "[HEALTH]" << ok << m;   // 期望：故障期间只在翻转时各出现一次
    });
    QObject::connect(db, &database::listReady, [&](const ListResult &r) {
        qDebug() << "[LIST] ok =" << r.ok << " total =" << r.totalRecords;
        for (int i = 0; i < r.timeRows.size(); ++i)
            qDebug() << "    " << r.timeRows.at(i) << r.sourceRows.value(i);
        QMetaObject::invokeMethod(db, "queryStrike", Qt::QueuedConnection, Q_ARG(qint64, T2));
    });
    QObject::connect(db, &database::strikeReady, [&](const StrikeReplay &r) {
        qDebug() << "[REPLAY@" << tstr(T2) << "]"
                 << "speedOk =" << r.speedOk
                 << "板1路 s0/s1 =" << r.speed[0].size() << "/" << r.speed[1].size()
                 << "PLC路 s2/s3 =" << r.speed[2].size() << "/" << r.speed[3].size()
                 << "; disOk =" << r.disOk << "d2 =" << r.dis[2].size()
                 << "; forceOk(应false,60s外) =" << r.forceOk
                 << "; springOk =" << r.springOk
                 << "springPts =" << (r.spring.isEmpty() ? 0 : r.spring[0].size())
                 << "; tempOk =" << r.tempOk
                 << "tempPts =" << (r.temp.isEmpty() ? 0 : r.temp[0].size());
        QCoreApplication::quit();
    });
    QTimer::singleShot(15000, [] { qDebug() << "[TIMEOUT]"; QCoreApplication::exit(2); });

    QTimer::singleShot(500, [&] {
        const QVector<float> v1(200, 1.5f), v2(200, 2.5f);
        // ① 板1 先到（速度 + 位移，同一时间戳两个信号）
        QMetaObject::invokeMethod(db, "saveDataToDatabase_value1", Qt::QueuedConnection,
                                  Q_ARG(qint64, T1), Q_ARG(QVector<float>, v1), Q_ARG(QVector<float>, v2));
        QMetaObject::invokeMethod(db, "saveDataToDatabase_dis", Qt::QueuedConnection,
                                  Q_ARG(qint64, T1), Q_ARG(QVector<float>, v1), Q_ARG(QVector<float>, v2));
        // ② PLC 后到同 ts：应只补第 3/4 列，合并成一行四列
        const QVector<QVector<float>> sp{QVector<float>(40, 3.5f), QVector<float>(40, 4.5f)};
        const QVector<QVector<float>> ds{QVector<float>(40, 5.5f), QVector<float>(40, 6.5f)};
        QMetaObject::invokeMethod(db, "saveSpeedDisToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T1), Q_ARG(QVector<QVector<float>>, sp), Q_ARG(QVector<QVector<float>>, ds));
        // ③ 仅 PLC 一批（T2）
        QMetaObject::invokeMethod(db, "saveSpeedDisToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T2), Q_ARG(QVector<QVector<float>>, sp), Q_ARG(QVector<QVector<float>>, ds));
        const QVector<QVector<float>> spring(16, QVector<float>(40, 1.1f));
        const QVector<QVector<float>> pressure(4, QVector<float>(40, 2.2f));
        const QVector<QVector<float>> temp(1, QVector<float>(40, 25.0f));
        QMetaObject::invokeMethod(db, "saveSpringToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T2), Q_ARG(QVector<QVector<float>>, spring));
        QMetaObject::invokeMethod(db, "savePressureToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T2), Q_ARG(QVector<QVector<float>>, pressure));
        QMetaObject::invokeMethod(db, "saveTempToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T2), Q_ARG(QVector<QVector<float>>, temp));
        // ④ 仅板卡2 一批（T3）
        const QVector<float> f1(300, 4.4f), f2(300, 4.4f), f3(300, 4.4f), f4(300, 4.4f);
        QMetaObject::invokeMethod(db, "device2saveDataToDatabase", Qt::QueuedConnection,
                                  Q_ARG(qint64, T3), Q_ARG(QVector<float>, f1), Q_ARG(QVector<float>, f2),
                                  Q_ARG(QVector<float>, f3), Q_ARG(QVector<float>, f4));
        // ⑤ 五表合并列表（应 3 行）
        QMetaObject::invokeMethod(db, "queryList", Qt::QueuedConnection,
                                  Q_ARG(QString, QStringLiteral("2030-01-01 00:00:00.000")),
                                  Q_ARG(QString, QStringLiteral("2030-01-01 23:59:59.999")),
                                  Q_ARG(int, 1), Q_ARG(int, 30));
    });

    const int rc = app.exec();
    t->quit();
    t->wait();
    delete t;
    return rc;
}
