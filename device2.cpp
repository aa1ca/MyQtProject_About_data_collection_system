#include "device2.h"

device2::device2(QObject *parent)
    : QObject{parent}
{}

void device2::setparameter(QString ip, int port)
{
    m_ip=ip;
    m_port=port;
}

void device2::onNewConnection1()
{
    m_socket1 = m_server1->nextPendingConnection();
    connect(m_socket1, &QTcpSocket::disconnected,this, &device2::onDisconnected1);
    emit device2connect();
    connect(m_socket1,&QTcpSocket::readyRead,this,&device2::readydata);
}

void device2::onDisconnected1()
{
    // m_socket1->close();
    // m_socket1->disconnect();
    // emit device2disconnect();

    // 添加空指针检查
    if (m_socket1) {
        // 检查 socket 状态再关闭
        if (m_socket1->isOpen()) {
            m_socket1->close();
        }
        // 安全断开连接
        if (m_socket1->state() != QAbstractSocket::UnconnectedState) {
            m_socket1->disconnectFromHost();
        }
        m_server1->deleteLater();
    }

    // 发送断开信号
    emit device2disconnect();
}

void device2::initDevice()
{
    if (m_isRunning)
    {
        return;
    }

    // 如果服务器对象已存在，先清理旧连接
    if (m_server1) {
        m_server1->disconnect();
        m_server1->close();
        m_server1->deleteLater();
    }

    m_server1 = new QTcpServer(this);

    if (m_server1->listen(QHostAddress(m_ip), m_port)) {
        qDebug() << "device2: 服务器启动成功" << m_ip << m_port;
        m_isRunning = true;
    } else {
        qDebug() << "device2: 监听失败" << m_server1->errorString();
        return;
    }

    connect(m_server1, &QTcpServer::newConnection,
            this, &device2::onNewConnection1);
}

void device2::readydata()
{
    // 追加数据到缓冲区（解决TCP粘包/拆包）
    m_recvBuffer += m_socket1->readAll();

    // 循环提取完整帧：以 0x01 开头 0x0A 结尾
    while (true)
    {
        // 找帧头 0x01
        int head = m_recvBuffer.indexOf('\x01');
        if (head == -1)
        {
            m_recvBuffer.clear();
            break;
        }

        // 找帧尾 0x0A
        int tail = m_recvBuffer.indexOf('\x0A', head);
        if (tail == -1)
            break; // 帧不完整，等待下一次数据

        // 提取一帧完整数据
        QByteArray frame = m_recvBuffer.mid(head, tail - head + 1);
        m_recvBuffer = m_recvBuffer.mid(tail + 1);

        parseData(frame);
    }
}

void device2::parseData(const QByteArray &Data)
{
    if (Data.size() != 19)
        return;
    float f1 = scaledIntToFloat(Data.mid(2, 2));
    float f2 = scaledIntToFloat(Data.mid(4, 2));
    float f3 = scaledIntToFloat(Data.mid(6, 2));
    float f4 = scaledIntToFloat(Data.mid(8, 2));
    float f5 = scaledIntToFloat(Data.mid(10, 2));
    float f6 = scaledIntToFloat(Data.mid(12, 2));
    float f7 = scaledIntToFloat(Data.mid(14, 2));
    float f8 = scaledIntToFloat(Data.mid(16, 2));

    // 1. 先塞进绘图缓存
    m_plot1.append(f1);
    m_plot2.append(f2);
    m_plot3.append(f3);
    m_plot4.append(f4);
    m_plot5.append(f5);
    m_plot6.append(f6);
    m_plot7.append(f7);
    m_plot8.append(f8);

    // 2. 满50点一次性发给UI绘图
    if (m_plot1.size() >= PLOT_BATCH_SIZE) {
        emit senddata(m_plot1, m_plot2, m_plot3, m_plot4,
                      m_plot5, m_plot6, m_plot7, m_plot8);

        // 发完清空
        m_plot1.clear();
        m_plot2.clear();
        m_plot3.clear();
        m_plot4.clear();
        m_plot5.clear();
        m_plot6.clear();
        m_plot7.clear();
        m_plot8.clear();
    }

    // 3. 数据库2000点批量不变
    m_cacheMutex.lock();

    m_cacheV1.append(f1);
    m_cacheV2.append(f2);
    m_cacheV3.append(f3);
    m_cacheV4.append(f4);
    m_cacheV5.append(f5);
    m_cacheV6.append(f6);
    m_cacheV7.append(f7);
    m_cacheV8.append(f8);

    if (m_cacheV1.size() >= MAX_CACHE) {
        emit sendDataToDatabase(m_cacheV1,m_cacheV2,m_cacheV3,m_cacheV4);
        m_cacheV1.clear();
        m_cacheV2.clear();
        m_cacheV3.clear();
        m_cacheV4.clear();
        m_cacheV5.clear();
        m_cacheV6.clear();
        m_cacheV7.clear();
        m_cacheV8.clear();
    }
    m_cacheMutex.unlock();
}

float device2::scaledIntToFloat(const QByteArray &data)
{
    if (data.size() != 2)
        return 0.0f;

    // 读取 16 位原始值
    quint16 rawValue;
    rawValue = (quint8)data[0] | ((quint8)data[1] << 8);

    const float RANGE_SPAN = 20.48f;
    const float OFFSET = -10.24f;
    return (rawValue / 65535.0f) * RANGE_SPAN + OFFSET;
}

void device2::stopServer()
{

    // 关闭客户端连接
    if (m_socket1) {
        m_socket1->disconnect();
        m_socket1->close();
        m_socket1->deleteLater();
        m_socket1 = nullptr;
    }

    // 关闭服务器监听
    if (m_server1) {
        m_server1->disconnect();
        m_server1->close();
    }

    m_isRunning = false;
    emit device2disconnect();
}
