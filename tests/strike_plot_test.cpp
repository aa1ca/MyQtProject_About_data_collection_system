#include "device1.h"
#include "device2.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <functional>
#include <iostream>
#include <stdexcept>

static void require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

// 驱动真实Qt事件循环，让TCP与静默定时器实际执行；不使用数据库。
static bool waitFor(const std::function<bool()> &condition, int timeoutMs = 3000)
{
    QElapsedTimer clock;
    clock.start();
    while (!condition() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return condition();
}

template<class Device>
static void testBoard(const char *name)
{
    Device board;
    int starts = 0, finishes = 0, plotted = 0, lastBatch = 0;
    QList<int> completedCounts;
    bool active = false;
    QObject::connect(&board, &BoardWorker::strikeStarted, [&](qint64 ts) {
        require(!active && ts > 0, "start order");
        active = true;
        plotted = 0; // 对应UI仅在开始信号清空曲线。
        ++starts;
    });
    QObject::connect(&board, &Device::senddata,
        [&](QVector<float> a, QVector<float> b, QVector<float> c, QVector<float> d,
            QVector<float> e, QVector<float> f, QVector<float> g, QVector<float> h) {
        require(active, "data outside strike");
        for (const auto &channel : {b,c,d,e,f,g,h})
            require(channel.size() == a.size(), "channel sizes differ");
        plotted += a.size();
        lastBatch = a.size();
    });
    QObject::connect(&board, &BoardWorker::strikeFinished, [&] {
        require(active, "duplicate finish");
        active = false;
        ++finishes;
        completedCounts.append(plotted);
    });
    board.setListenAddress("127.0.0.1", 0);
    board.initDevice();
    auto *server = board.template findChild<QTcpServer*>();
    require(server && server->isListening(), "listen failed");
    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, server->serverPort());
    require(waitFor([&] { return client.state() == QAbstractSocket::ConnectedState; }), "connect failed");
    QByteArray frame(19, '\x20'); // 合法数据不含内部帧尾字节，匹配当前协议。
    frame[0] = '\x01'; frame[1] = '\0'; frame[18] = '\x0a';
    auto send = [&](int count) {
        QByteArray payload;
        for (int i = 0; i < count; ++i) payload += frame;
        require(client.write(payload) == payload.size(), "write failed");
        client.flush();
    };
    send(7923);
    require(waitFor([&] { return finishes == 1; }), "idle timeout missing");
    require(plotted == 7923 && lastBatch == 23, "tail 23 missing");
    send(27);
    require(waitFor([&] { return finishes == 2; }), "second strike missing");
    require(plotted == 27 && starts == 2, "cross-strike contamination");
    send(8000);
    require(waitFor([&] { return finishes == 3; }), "8000 timeout");
    require(plotted == 8000, "8000 plot not retained");
    send(9001);
    require(waitFor([&] { return finishes == 4; }), "9001 timeout");
    require(plotted == 9001 && lastBatch == 1, "database split ended plot strike");
    send(73);
    require(waitFor([&] { return plotted == 50; }), "stop test initial batch");
    board.stopServer();
    require(finishes == 5 && plotted == 73, "stop tail missing");
    board.stopServer();
    require(finishes == 5, "stop emitted duplicate end");
    std::cout << name << ": PASS 7923+23-tail / 27 / 8000 / 9001 / stop-73\n";
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    try {
        testBoard<device1>("device1");
        testBoard<device2>("device2");
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
