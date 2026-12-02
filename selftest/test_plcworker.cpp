// PlcWorker 自判模式控制台测试（不依赖 GUI）：
//   连接 sim_plc.py 模拟器，观察 独立轮询/自判窗口/8s 自切批/静止关窗/板卡接入切换。
// 预期事件序列（配合 sim_plc.py 的相位）：
//   ~0.2s  [CONN] plcConnected          —— 收到首个有效应答（数据层连通）
//   ~3s    [SELF] strike start          —— 活动开始，自判窗口打开
//   ~11s   [DB-*] points≈160            —— 8s 自切批，时间戳=窗口起始
//   ~13.5s [DB-*] points≈50             —— 静止 500ms 关窗，残余入库
//   15s    [CMD] boards ON              —— 自判模式关闭（无数据流动）
//   19s    [CMD] boards OFF             —— 自判模式恢复
//   ~21s   [SELF] strike start（第二次） —— 自判可再次开窗
//   ~26.5s [DB-*] points≈110            —— 第二击静止关窗入库
#include <QCoreApplication>
#include <QTimer>
#include <QDateTime>
#include <QDebug>
#include "plcworker.h"

static QString tstr(qint64 ms)
{
    return QDateTime::fromMSecsSinceEpoch(ms).toString("HH:mm:ss.zzz");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString ip = argc > 1 ? QString::fromLatin1(argv[1]) : QStringLiteral("127.0.0.1");
    const quint16 port = argc > 2 ? quint16(QByteArray(argv[2]).toUShort()) : quint16(15020);

    PlcWorker plc;
    QObject::connect(&plc, &PlcWorker::plcConnected,
                     [] { qDebug() << "[CONN] plcConnected (first valid response)"; });
    QObject::connect(&plc, &PlcWorker::plcDisconnected,
                     [] { qDebug() << "[CONN] plcDisconnected"; });
    QObject::connect(&plc, &PlcWorker::selfStrikeStarted,
                     [](qint64 ts) { qDebug() << "[SELF] strike start" << tstr(ts); });

    int dataCount = 0;
    QObject::connect(&plc, &PlcWorker::plcData,
                     [&](qint64 ts, const QVector<float> &spring, const QVector<float> &,
                         const QVector<float> &speed, const QVector<float> &, const QVector<float> &) {
                         if (++dataCount % 20 == 0)   // 每秒一条采样日志
                             qDebug() << "[DATA]" << tstr(ts) << "spring0=" << spring[0]
                                      << "speed0=" << speed[0] << "total=" << dataCount;
                     });

    QObject::connect(&plc, &PlcWorker::sendSpringToDatabase,
                     [](qint64 ts, const QVector<QVector<float>> &ch) {
                         qDebug() << "[DB-SPRING]" << tstr(ts)
                                  << "points=" << (ch.isEmpty() ? 0 : ch[0].size());
                     });
    QObject::connect(&plc, &PlcWorker::sendTempToDatabase,
                     [](qint64 ts, const QVector<QVector<float>> &ch) {
                         qDebug() << "[DB-TEMP]" << tstr(ts)
                                  << "points=" << (ch.isEmpty() ? 0 : ch[0].size());
                     });
    QObject::connect(&plc, &PlcWorker::sendSpeedDisToDatabase,
                     [](qint64 ts, const QVector<QVector<float>> &s, const QVector<QVector<float>> &) {
                         qDebug() << "[DB-SPEEDDIS]" << tstr(ts)
                                  << "points=" << (s.isEmpty() ? 0 : s[0].size());
                     });

    QTimer::singleShot(200, [&] {
        QMetaObject::invokeMethod(&plc, "startClient", Qt::QueuedConnection,
                                  Q_ARG(QString, ip), Q_ARG(quint16, port));
    });
    QTimer::singleShot(15000, [&] {
        qDebug() << "[CMD] boards connected -> self mode OFF";
        QMetaObject::invokeMethod(&plc, "setBoardsConnected", Qt::QueuedConnection, Q_ARG(bool, true));
    });
    QTimer::singleShot(19000, [&] {
        qDebug() << "[CMD] boards disconnected -> self mode ON";
        QMetaObject::invokeMethod(&plc, "setBoardsConnected", Qt::QueuedConnection, Q_ARG(bool, false));
    });
    QTimer::singleShot(33000, [] {
        qDebug() << "[CMD] quit";
        QCoreApplication::quit();
    });
    return app.exec();
}
