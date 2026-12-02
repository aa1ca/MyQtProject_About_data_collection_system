#include "plcworker.h"
#include <QTcpSocket>
#include <QTimer>
#include <QDateTime>
#include <QDebug>

namespace {
/** 任意一路数值变化超过死区即视为打击活动（速度/位移/碟簧/油压；温度变化慢不参与） */
bool anyChannelChanged(const QVector<float> &a, const QVector<float> &b, float deadband)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (qAbs(a.at(i) - b.at(i)) > deadband)
            return true;
    return false;
}
}

PlcWorker::PlcWorker(QObject *parent)
    : QObject(parent)
{
    // 二维容器跨线程传递前注册元类型
    qRegisterMetaType<QVector<QVector<float>>>("QVector<QVector<float>>");
    m_springCache.resize(kSpringChannels);
    m_pressureCache.resize(kPressureChannels);
    m_speedCache.resize(kSpeedChannels);
    m_disCache.resize(kDisChannels);
    m_tempCache.resize(kTempChannels);
}

/**
 * @brief 连接 PLC 并开始轮询（工作线程中执行）
 *
 * 已在运行且地址没变则忽略；地址变了先停干净再重启。
 * socket 与定时器都在本线程首次创建（QTimer 不能跨线程使用）。
 * 连接失败（拒绝/不可达）不会发 disconnected 信号，由 errorOccurred
 * 兜底转入统一的重连流程。
 */
void PlcWorker::startClient(const QString &ip, quint16 port)
{
    if (m_running && m_ip == ip && m_port == port)
        return;
    if (m_running)
        stopClient();

    m_ip = ip;
    m_port = port;
    m_running = true;

    if (!m_pPollTimer) {
        m_pPollTimer = new QTimer(this);
        m_pPollTimer->setInterval(kPollIntervalMs);
        connect(m_pPollTimer, &QTimer::timeout, this, &PlcWorker::poll);

        m_pTimeoutTimer = new QTimer(this);
        m_pTimeoutTimer->setSingleShot(true);
        m_pTimeoutTimer->setInterval(kResponseTimeoutMs);
        connect(m_pTimeoutTimer, &QTimer::timeout, this, &PlcWorker::onResponseTimeout);

        m_pReconnectTimer = new QTimer(this);
        m_pReconnectTimer->setSingleShot(true);
        m_pReconnectTimer->setInterval(kReconnectIntervalMs);
        connect(m_pReconnectTimer, &QTimer::timeout, this, &PlcWorker::tryReconnect);
    }

    if (!m_pSocket) {
        m_pSocket = new QTcpSocket(this);
        connect(m_pSocket, &QTcpSocket::connected, this, &PlcWorker::onConnected);
        connect(m_pSocket, &QTcpSocket::disconnected, this, &PlcWorker::onSocketDisconnected);
        connect(m_pSocket, &QTcpSocket::readyRead, this, &PlcWorker::onReadyRead);
        // 首次连接失败（被拒/超时）只发 errorOccurred 不发 disconnected，在此并入重连流程
        connect(m_pSocket, &QAbstractSocket::errorOccurred, this, [this]() {
            if (!m_connected)
                onSocketDisconnected();
        });
    }

    m_pSocket->connectToHost(m_ip, m_port);
}

/**
 * @brief 停止轮询并断开连接（不再自动重连）
 */
void PlcWorker::stopClient()
{
    m_running = false;
    if (m_pPollTimer)
        m_pPollTimer->stop();
    if (m_pTimeoutTimer)
        m_pTimeoutTimer->stop();
    if (m_pReconnectTimer)
        m_pReconnectTimer->stop();
    flushDbBatch(m_currentBatchTs);   // 停止前冲刷残余批次，避免末段数据丢失
    m_winBoard1 = m_winBoard2 = m_winBoard3 = m_winSelf = false;
    m_currentBatchTs = 0;
    closeSocket();
}

// ================= 板1 窗口（主时钟，联合采集的既定逻辑） =================

/**
 * @brief 板1 打击开始：开板1 窗口并锚定批次起始时间
 *
 * 无窗口时清残余、以板1 打击起始时间作为首个入库批次的[时间]列；
 * 已有窗口（板2/3 跟随或自判）时保留缓存续采，不丢数据——
 * 之后每批的边界由板1 满 8000 点刷库时的 followBatch 信号驱动。
 */
void PlcWorker::startStrikeCollection(qint64 startMs)
{
    if (!collecting()) {
        clearCaches();
        m_currentBatchTs = startMs;
    }
    m_winBoard1 = true;
    updatePollTimer();
}

/** 板1 打击结束：关板1 窗口；无其他窗口则冲刷残余入库并停止采集 */
void PlcWorker::finishStrikeCollection()
{
    m_winBoard1 = false;
    if (!collecting()) {
        flushDbBatch(m_currentBatchTs);
        m_currentBatchTs = 0;
    }
    updatePollTimer();
}

/** 板1 每刷一批（满 8000 点）触发：PLC 用同一时间戳刷当前缓存，保证时间戳一致 */
void PlcWorker::followBatch(qint64 batchStartMs)
{
    flushDbBatch(batchStartMs);
    m_currentBatchTs = batchStartMs + kBoardBatchSpanMs;   // 下一批的起始时间（用于残余冲刷）
}

// ================= 板2/板3 跟随窗口 =================

void PlcWorker::followStrike2Started(qint64 startMs) { openFollowWindow(2, startMs); }
void PlcWorker::followStrike2Finished()              { closeFollowWindow(2); }
void PlcWorker::followStrike3Started(qint64 startMs) { openFollowWindow(3, startMs); }
void PlcWorker::followStrike3Finished()              { closeFollowWindow(3); }

/**
 * @brief 板2/板3 打击开始：开跟随窗口（板1 掉线但板2/3 还在发数据时 PLC 不失联）
 *
 * 无窗口时清残余、批次时间戳 = 该板打击起始时间（PLC 缓存与之相差不超过死区检测一拍）；
 * 已有窗口时只标记窗口，缓存连续。
 */
void PlcWorker::openFollowWindow(int board, qint64 startMs)
{
    if (!collecting()) {
        clearCaches();
        m_currentBatchTs = startMs;
    }
    if (board == 2)
        m_winBoard2 = true;
    else
        m_winBoard3 = true;
    updatePollTimer();
}

/** 板2/板3 打击结束：关对应窗口；无其他窗口则冲刷残余入库 */
void PlcWorker::closeFollowWindow(int board)
{
    if (board == 2)
        m_winBoard2 = false;
    else
        m_winBoard3 = false;
    if (!collecting()) {
        flushDbBatch(m_currentBatchTs);
        m_currentBatchTs = 0;
    }
    updatePollTimer();
}

// ================= 自判模式（无任何板卡客户端连接） =================

void PlcWorker::setBoardsConnected(bool anyConnected)
{
    const bool self = !anyConnected;
    if (!self && m_winSelf) {
        // 有板卡接入：结束自判窗口，残余按自身时间戳入库（板卡窗口不受影响）
        m_winSelf = false;
        if (!collecting()) {
            flushDbBatch(m_currentBatchTs);
            m_currentBatchTs = 0;
        }
    }
    m_selfMode = self;
    updatePollTimer();
}

void PlcWorker::onConnected()
{
    m_connected = true;
    m_recvBuffer.clear();
    m_awaitingResponse = false;
    m_transactionId = 0;
    m_hasPrev = false;   // 重连后首拍只建立基准，不判活动（避免重连即误判打击开始）
    updatePollTimer();   // 自判模式立即开始轮询；板卡模式等打击窗口打开
}

/**
 * @brief 统一的"落到未连接态"处理：从已连接跌落时通知界面并清状态，
 *        之后（若仍在运行）安排自动重连。可安全重复调用。
 */
void PlcWorker::onSocketDisconnected()
{
    if (!m_running)
        return;   // 用户主动停止：closeSocket 已负责通知

    if (m_connected) {
        m_connected = false;
        m_dataSeen = false;
        m_pPollTimer->stop();
        m_pTimeoutTimer->stop();
        m_awaitingResponse = false;
        m_recvBuffer.clear();
        flushDbBatch(m_currentBatchTs);   // 断开前冲刷残余批次；窗口状态保留，重连后若仍在打击则继续采集
        emit plcDisconnected();
    }

    if (m_pReconnectTimer && !m_pReconnectTimer->isActive())
        m_pReconnectTimer->start();
}

/** 应答超时：PLC 无响应，断开链路走统一重连（onSocketDisconnected 幂等，可直呼） */
void PlcWorker::onResponseTimeout()
{
    qDebug() << "PlcWorker: 应答超时，断开重连";
    if (m_pSocket)
        m_pSocket->abort();   // 若 socket 原本已连接会触发 onSocketDisconnected
    onSocketDisconnected();   // 兜底：abort 未发信号时也能进入重连流程
}

void PlcWorker::tryReconnect()
{
    if (!m_running || m_connected || !m_pSocket)
        return;
    m_pSocket->connectToHost(m_ip, m_port);
}

/**
 * @brief 发一次读寄存器请求（FC03/FC04）
 *
 * 上一拍应答未到（m_awaitingResponse）则跳过本拍，避免请求重叠；
 * 悬挂请求由应答超时定时器兜底清理。
 */
void PlcWorker::poll()
{
    if (!m_connected || m_awaitingResponse)
        return;

    ++m_transactionId;

    QByteArray req;
    req.reserve(12);
    // MBAP 头：事务号 + 协议标识(0) + 长度(6) + 单元号
    req.append(char(quint8(m_transactionId >> 8)));
    req.append(char(quint8(m_transactionId)));
    req.append(char(0));
    req.append(char(0));
    req.append(char(0));
    req.append(char(6));
    req.append(char(quint8(kUnitId)));
    // PDU：功能码 + 起始地址 + 寄存器数量
    req.append(char(quint8(kFunctionCode)));
    req.append(char(quint8(kStartAddress >> 8)));
    req.append(char(quint8(kStartAddress)));
    req.append(char(quint8(kQuantity >> 8)));
    req.append(char(quint8(kQuantity)));

    if (m_pSocket->write(req) == req.size()) {
        m_awaitingResponse = true;
        m_pTimeoutTimer->start();
    }
}

/**
 * @brief 读取应答并循环提取完整帧
 *
 * MBAP 长度字段 = 单元号 + PDU 字节数，整帧 = 6 + 长度。
 * 按事务号匹配本次请求；过期/异常帧直接丢弃，等下一拍轮询。
 */
void PlcWorker::onReadyRead()
{
    if (!m_pSocket)
        return;
    m_recvBuffer += m_pSocket->readAll();

    while (m_recvBuffer.size() >= 7) {
        const quint16 pid = quint8(m_recvBuffer[2]) << 8 | quint8(m_recvBuffer[3]);
        if (pid != 0) {   // 不是 Modbus 帧，缓存已不可信
            m_recvBuffer.clear();
            return;
        }

        const quint16 tid = quint8(m_recvBuffer[0]) << 8 | quint8(m_recvBuffer[1]);
        const quint16 len = quint8(m_recvBuffer[4]) << 8 | quint8(m_recvBuffer[5]);
        const int total = 6 + len;
        if (m_recvBuffer.size() < total)
            break;   // 帧不完整，等下次数据

        const QByteArray frame = m_recvBuffer.left(total);
        m_recvBuffer.remove(0, total);

        if (tid != m_transactionId)
            continue;   // 过期应答

        m_awaitingResponse = false;
        m_pTimeoutTimer->stop();

        const quint8 fc = quint8(frame[7]);
        if (fc == quint8(kFunctionCode | 0x80)) {   // Modbus 异常响应
            const quint8 exCode = frame.size() > 8 ? quint8(frame[8]) : 0;
            qDebug() << "PlcWorker: Modbus 异常响应，异常码 =" << exCode
                     << "（核对 plcworker.h 的功能码/起始地址/数量）";
            continue;
        }
        if (fc != quint8(kFunctionCode) || frame.size() < 9
                || quint8(frame[8]) != kQuantity * 2) {
            qDebug() << "PlcWorker: 应答格式不符，丢弃";
            continue;
        }

        // 数据层连通：首个格式正确的应答才算"连上"（TCP 通≠点表对），界面绿灯以此为准
        if (!m_dataSeen) {
            m_dataSeen = true;
            emit plcConnected();
        }

        // 解码：Modbus 寄存器为 16 位大端有符号；物理值 = 原始值 × kValueScale
        // 顺序：0~15 碟簧位移、16~19 油压、20~21 速度、22~23 位移、24 螺母温度
        QVector<float> spring, pressure, speed, dis, temp;
        spring.reserve(kSpringChannels);
        pressure.reserve(kPressureChannels);
        speed.reserve(kSpeedChannels);
        dis.reserve(kDisChannels);
        temp.reserve(kTempChannels);
        for (int i = 0; i < kQuantity; ++i) {
            const quint16 ureg = quint16(quint8(frame[9 + 2 * i]) << 8)
                    | quint8(frame[10 + 2 * i]);
            const qint16 raw = static_cast<qint16>(ureg);
            const float value = raw * kValueScale;
            if (i < kSpringChannels)
                spring.append(value);
            else if (i < kSpringChannels + kPressureChannels)
                pressure.append(value);
            else if (i < kSpringChannels + kPressureChannels + kSpeedChannels)
                speed.append(value);
            else if (i < kSpringChannels + kPressureChannels + kSpeedChannels + kDisChannels)
                dis.append(value);
            else
                temp.append(value);
        }

        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

        // ===== 自判活动检测：每拍更新基准（仅自判模式用它开关窗口） =====
        const bool active = m_hasPrev
                && (anyChannelChanged(spring, m_prevSpring, kSelfDeadband)
                    || anyChannelChanged(pressure, m_prevPressure, kSelfDeadband)
                    || anyChannelChanged(speed, m_prevSpeed, kSelfDeadband)
                    || anyChannelChanged(dis, m_prevDis, kSelfDeadband));
        m_prevSpring = spring;
        m_prevPressure = pressure;
        m_prevSpeed = speed;
        m_prevDis = dis;
        m_hasPrev = true;

        if (m_selfMode && !collecting() && active) {
            // 自判打击开始：本拍时刻作为批次起始时间
            m_currentBatchTs = nowMs;
            m_lastActiveMs = nowMs;
            m_winSelf = true;
            emit selfStrikeStarted(nowMs);
        } else if (m_winSelf) {
            if (active) {
                m_lastActiveMs = nowMs;
            } else if (nowMs - m_lastActiveMs > kSelfIdleMs) {
                // 静止超时：打击结束，残余入库
                m_winSelf = false;
                flushDbBatch(m_currentBatchTs);
                m_currentBatchTs = 0;
            }
        }

        // ===== 采集窗口内：缓存入库 + 绘图 =====
        if (collecting()) {
            // 自切批：窗口不来自板1 时（板1 由 followBatch 切批），每 kSelfBatchMs 切一批
            if (!m_winBoard1 && m_currentBatchTs != 0
                    && nowMs - m_currentBatchTs >= kSelfBatchMs) {
                flushDbBatch(m_currentBatchTs);
                m_currentBatchTs = nowMs;
            }

            for (int i = 0; i < spring.size(); ++i)
                m_springCache[i].append(spring[i]);
            for (int i = 0; i < pressure.size(); ++i)
                m_pressureCache[i].append(pressure[i]);
            for (int i = 0; i < speed.size(); ++i)
                m_speedCache[i].append(speed[i]);
            for (int i = 0; i < dis.size(); ++i)
                m_disCache[i].append(dis[i]);
            for (int i = 0; i < temp.size(); ++i)
                m_tempCache[i].append(temp[i]);
            emit plcData(nowMs, spring, pressure, speed, dis, temp);
        }
    }
}

/**
 * @brief 立即断开 socket 并清状态
 *
 * abort() 若触发 onSocketDisconnected，该函数因 m_running==false 直接返回，
 * 不会重复发射 plcDisconnected，故此处补发一次是安全的。
 */
void PlcWorker::closeSocket()
{
    m_awaitingResponse = false;
    m_recvBuffer.clear();
    if (!m_pSocket)
        return;

    const bool wasConnected = m_connected;
    m_connected = false;
    m_dataSeen = false;
    if (m_pSocket->state() != QAbstractSocket::UnconnectedState)
        m_pSocket->abort();
    if (wasConnected)
        emit plcDisconnected();
}

/** 按当前状态启停轮询：已连接且（有采集窗口 或 自判模式）才轮询 */
void PlcWorker::updatePollTimer()
{
    if (!m_pPollTimer)
        return;
    if (m_connected && (collecting() || m_selfMode)) {
        if (!m_pPollTimer->isActive())
            m_pPollTimer->start();
    } else {
        m_pPollTimer->stop();
    }
}

/** 清空全部入库缓存 */
void PlcWorker::clearCaches()
{
    for (auto &cache : m_springCache)
        cache.clear();
    for (auto &cache : m_pressureCache)
        cache.clear();
    for (auto &cache : m_speedCache)
        cache.clear();
    for (auto &cache : m_disCache)
        cache.clear();
    for (auto &cache : m_tempCache)
        cache.clear();
}

/**
 * @brief 冲刷当前数据库批次：把当前缓存整体发射入库并清空（不改变采集状态）
 *
 * 触发时机：① 板1 满 8000 点刷库（followBatch）② 窗口结束（板卡打击结束/自判静止）
 *          ③ 断开链路 ④ 手动停止。
 * 碟簧位移与油压同一批发射，[时间]列 = batchStartMs（与板1 该批时间戳一致）。
 */
void PlcWorker::flushDbBatch(qint64 batchStartMs)
{
    if (m_springCache.isEmpty() || m_springCache[0].isEmpty())
        return;   // 无残余数据

    emit sendSpringToDatabase(batchStartMs, m_springCache);
    emit sendPressureToDatabase(batchStartMs, m_pressureCache);
    emit sendSpeedDisToDatabase(batchStartMs, m_speedCache, m_disCache);
    emit sendTempToDatabase(batchStartMs, m_tempCache);
    clearCaches();
}
