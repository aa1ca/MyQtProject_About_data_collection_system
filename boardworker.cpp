#include "boardworker.h"
#include <QDateTime>
#include <QDebug>
#include <QTimer>

BoardWorker::BoardWorker(QObject *parent)
    : QObject(parent)
{
}

/**
 * @brief 设置监听地址（须在 initDevice 之前调用）
 */
void BoardWorker::setListenAddress(const QString &ip, quint16 port)
{
    m_listenIp = ip;
    m_listenPort = port;
}

/**
 * @brief 创建 TCP 服务器并开始监听（工作线程中执行）
 *
 * 已在监听则直接返回；上次异常残留的服务器对象先清理再重建。
 * 监听失败仅输出日志（m_isListening 保持 false，可修正地址后重试）。
 */
void BoardWorker::initDevice()
{
    if (m_isListening)
        return;

    // 清理上次残留的服务器对象，避免重复监听
    if (m_pTcpServer) {
        m_pTcpServer->disconnect();
        m_pTcpServer->close();
        m_pTcpServer->deleteLater();
        m_pTcpServer = nullptr;
    }

    m_pTcpServer = new QTcpServer(this);

    if (m_pTcpServer->listen(QHostAddress(m_listenIp), m_listenPort)) {
        m_isListening = true;
        connect(m_pTcpServer, &QTcpServer::newConnection,
                this, &BoardWorker::onNewConnection);

        // 静默冲刷定时器：在工作线程中创建（QTimer 必须在其所属线程使用）
        if (!m_pIdleFlushTimer) {
            m_pIdleFlushTimer = new QTimer(this);
            m_pIdleFlushTimer->setSingleShot(true);
            m_pIdleFlushTimer->setInterval(IDLE_FLUSH_MS);
            connect(m_pIdleFlushTimer, &QTimer::timeout,
                    this, &BoardWorker::onIdleFlushTimeout);
        }
    } else {
        qDebug() << metaObject()->className()
                 << "监听失败:" << m_pTcpServer->errorString();
    }
}

/**
 * @brief 停止监听并断开客户端
 */
void BoardWorker::stopServer()
{
    // 消费已到达 socket 的数据后结束打击，避免尾批跨越停止/重启边界。
    if (m_pClientSocket && m_pClientSocket->bytesAvailable() > 0)
        onReadyRead();
    finishStrike();

    // 断开并释放客户端 socket
    if (m_pClientSocket) {
        m_pClientSocket->disconnect();
        m_pClientSocket->close();
        m_pClientSocket->deleteLater();
        m_pClientSocket = nullptr;
    }

    // 关闭服务器监听
    if (m_pTcpServer) {
        m_pTcpServer->disconnect();
        m_pTcpServer->close();
    }

    m_isListening = false;
    notifyDisconnected();
}

/**
 * @brief 开发板接入：接管新 socket 并发射连接成功通知
 *
 * 若旧连接尚未释放（板子反复重连），先断开旧 socket，
 * 避免对象泄漏与多个 socket 的信号同时触发造成数据串扰。
 */
void BoardWorker::onNewConnection()
{
    if (m_pClientSocket && m_pClientSocket->bytesAvailable() > 0)
        onReadyRead();
    finishStrike(); // 新连接不得继承旧连接的半帧或绘图尾批。
    if (m_pClientSocket) {
        m_pClientSocket->disconnect();
        m_pClientSocket->close();
        m_pClientSocket->deleteLater();
        m_pClientSocket = nullptr;
    }

    m_pClientSocket = m_pTcpServer->nextPendingConnection();
    connect(m_pClientSocket, &QTcpSocket::disconnected,
            this, &BoardWorker::onDisconnected);
    connect(m_pClientSocket, &QTcpSocket::readyRead,
            this, &BoardWorker::onReadyRead);

    notifyConnected();
}

/**
 * @brief 开发板断开：只清理客户端 socket，服务器继续监听等待重连
 *
 * 注意：此处绝不能删除 m_pTcpServer，否则板子无法重连（历史 bug）。
 */
void BoardWorker::onDisconnected()
{
    if (m_pClientSocket && m_pClientSocket->bytesAvailable() > 0)
        onReadyRead();
    finishStrike();
    if (m_pClientSocket) {
        m_pClientSocket->disconnect();   // 断开该 socket 的所有信号，避免重复触发
        m_pClientSocket->deleteLater();  // 异步释放
        m_pClientSocket = nullptr;       // 置空，避免悬空指针
    }
    notifyDisconnected();
}

/**
 * @brief 读取数据并循环提取完整帧：帧头 0x01 ... 帧尾 0x0A，定长校验
 *
 * 粘包处理：数据追加到接收缓存，逐帧提取；不完整的帧留在缓存等下次数据。
 * 完整帧按通道数解码为物理值后交子类 handleFrame 分发。
 */
void BoardWorker::onReadyRead()
{
    if (!m_pClientSocket)
        return;
    m_recvBuffer += m_pClientSocket->readAll();

    while (true) {
        // 1. 找帧头 0x01；缓存中无帧头则整段丢弃（垃圾数据）
        const int headIndex = m_recvBuffer.indexOf('\x01');
        if (headIndex == -1) {
            m_recvBuffer.clear();
            break;
        }

        // 2. 找帧头之后的帧尾 0x0A；找不到说明帧不完整，等待下次数据
        const int tailIndex = m_recvBuffer.indexOf('\x0A', headIndex);
        if (tailIndex == -1)
            break;

        // 3. 提取一帧并从缓存移除
        const QByteArray frame =
                m_recvBuffer.mid(headIndex, tailIndex - headIndex + 1);
        m_recvBuffer = m_recvBuffer.mid(tailIndex + 1);

        // 4. 定长校验：长度不符（数据字节撞上帧尾符导致错位）则丢弃该帧
        if (frame.size() != frameLength())
            continue;

        // 5. 解码各通道：跳过帧头和保留字节，每通道 2 字节小端
        QList<float> channels;
        for (int i = 0; i < channelCount(); ++i)
            channels.append(scaledIntToFloat(frame.mid(2 + 2 * i, 2)));

        // 首个有效帧建立打击边界，信号顺序为：开始 -> 绘图批次 -> 结束。
        if (!m_strikeActive) {
            m_strikeActive = true;
            emit strikeStarted(QDateTime::currentMSecsSinceEpoch());
        }
        handleFrame(channels);
    }

    // 收到字节时重置静默计时，避免正常拆包期间过早结束。
    if (m_pIdleFlushTimer)
        m_pIdleFlushTimer->start();
}

/** 静默只是一种打击边界判定规则，不是硬件结束确认。 */
void BoardWorker::onIdleFlushTimeout()
{
    finishStrike();
}

void BoardWorker::finishStrike()
{
    if (m_pIdleFlushTimer)
        m_pIdleFlushTimer->stop();
    m_recvBuffer.clear(); // 结束时丢弃不完整帧，不能与下一击拼接。
    if (!m_strikeActive)
        return;

    flushPlotBatch(); // 即使数据库已在满批时清空，绘图尾批仍需独立处理。
    flushDbBatch();
    m_strikeActive = false;
    emit strikeFinished();
}

/** 跟随板1 的批次刷库：用板1 的批次起始时间覆盖本批[时间]列（板2 对齐用） */
void BoardWorker::followBatchFlush(qint64 batchStartMs)
{
    m_externalBatchStartMs = batchStartMs;
    flushDbBatch();   // 子类实现，用 m_externalBatchStartMs 作为时间戳
    m_externalBatchStartMs = 0;
}

/**
 * @brief 16 位小端原始值 -> 物理值
 *
 * 换算关系（与采集端约定）：value = raw/65535 * 20.48 - 10.24
 */
float BoardWorker::scaledIntToFloat(const QByteArray &raw2Bytes)
{
    if (raw2Bytes.size() != 2)
        return 0.0f;

    const quint16 rawValue =
            quint8(raw2Bytes[0]) | (quint8(raw2Bytes[1]) << 8);  // 小端

    const float RANGE_SPAN = 20.48f;   // 满量程跨度
    const float OFFSET     = -10.24f;  // 零点偏移
    return (rawValue / 65535.0f) * RANGE_SPAN + OFFSET;
}
