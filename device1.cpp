#include "device1.h"

#include <QDateTime>
#include <QRegularExpression>

device1::device1(QObject *parent)
    : QObject{parent}
{}

void device1::setparameter(QString ip, int port)
{
    m_ip=ip;
    m_port=port;
}

void device1::onNewConnection1()
{
    m_socket1 = m_server1->nextPendingConnection();
    connect(m_socket1, &QTcpSocket::disconnected,this, &device1::onDisconnected1);
    emit device1connect();
    connect(m_socket1,&QTcpSocket::readyRead,this,&device1::readydata);
}

void device1::stopServer()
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
    emit device1disconnect();
}
void device1::onDisconnected1()
{
    if (m_socket1) {
        // 检查 socket 状态再关闭
        if (m_socket1->isOpen()) {
            m_socket1->close();
        }
        if (m_socket1->state() != QAbstractSocket::UnconnectedState) {
            m_socket1->disconnectFromHost();
        }
    }

    // 发送断开信号
    emit device1disconnect();
}

void device1::initDevice()
{
    // // 子线程内创建网络对象（正确）
    // m_server1 = new QTcpServer(this);
    // m_socket1 = nullptr;

    // // 监听
    // if(m_server1->listen(QHostAddress(m_ip), m_port)){
    //     qDebug() << "服务端启动成功：" << m_ip << m_port;
    // }else{
    //     qDebug() << "监听失败：" << m_server1->errorString();
    //     return;
    // }

    // connect(m_server1, &QTcpServer::newConnection,
    //         this, &device1::onNewConnection1);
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
        qDebug() << "device1: 服务器启动成功" << m_ip << m_port;
        m_isRunning = true;
    } else {
        qDebug() << "device1: 监听失败" << m_server1->errorString();
        return;
    }

    connect(m_server1, &QTcpServer::newConnection,
            this, &device1::onNewConnection1);
}

void device1::readydata()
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
void device1::parseData(const QByteArray &Data)
{
    // QString fullHexData = Data.toHex(); // 原始数据转十六进制

    // // 正则表达式：匹配设备02的消息（02开头 + 数量(2hex) + 数据 + 0A/0a结尾）
    // QRegularExpression re(
    //     "01"                        // 设备ID=02
    //     "08"          // 浮点数数量（2hex）
    //     "([0-9a-fA-F]{8,64})"      // 浮点数数据（8-64hex字符）
    //     "0[Aa]",                    // 结束符0A/0a
    //     QRegularExpression::CaseInsensitiveOption
    //     );

    // // 提取所有匹配的消息（多条）
    // QList<QString> validMessages;
    // QRegularExpressionMatchIterator it = re.globalMatch(fullHexData);
    // while (it.hasNext())
    // {
    //     QRegularExpressionMatch match = it.next();
    //     validMessages.append(match.captured());
    // }

    // for (const QString &singleMsgHex : validMessages) { // 遍历每条消息
    //     // 1. 提取单条消息的十六进制字符串（与原逻辑的trimmedData对应）
    //     QString trimmedData = singleMsgHex;

    //     // 提取设备编号
    //     QString deviceIdStr = trimmedData.mid(0, 2);

    //     // 提取浮点数数量
    //     QString floatCountStr = trimmedData.mid(2, 2);
    //     int floatCount = floatCountStr.toInt(nullptr, 16);

    //     // 提取并转换十六进制数为浮点数
    //     QList<float> floatValues;
    //     for (int i = 0; i < floatCount; ++i)
    //     {
    //         QString hexStr = trimmedData.mid(4 + i * 8, 8);
    //         QByteArray byteData = QByteArray::fromHex(hexStr.toUtf8());
    //         float value = scaledIntToFloat(byteData);
    //         floatValues.append(value);
    //     }
    //     switch (floatCount)
    //     {
    //     case 8:
    //         Values8.append(floatValues[7]);
    //     case 7:
    //         Values7.append(floatValues[6]);
    //     case 6:
    //         Values6.append(floatValues[5]);
    //     case 5:
    //         Values5.append(floatValues[4]);
    //     case 4:
    //         Values4.append(floatValues[3]);
    //     case 3:
    //         Values3.append(floatValues[2]);
    //     case 2:
    //         Values2.append(floatValues[1]);
    //     case 1:
    //         Values1.append(floatValues[0]);
    //     default:
    //         break;
    //     }
    // }

    // if (Data.size() != 35)
    //     return;

    // float f1 = scaledIntToFloat(Data.mid(2, 4));
    // float f2 = scaledIntToFloat(Data.mid(6, 4));
    // float f3 = scaledIntToFloat(Data.mid(10, 4));
    // float f4 = scaledIntToFloat(Data.mid(14, 4));
    // float f5 = scaledIntToFloat(Data.mid(18, 4));
    // float f6 = scaledIntToFloat(Data.mid(22, 4));
    // float f7 = scaledIntToFloat(Data.mid(26, 4));
    // float f8 = scaledIntToFloat(Data.mid(30, 4));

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
        emit sendDataToDatabase(m_cacheV1,m_cacheV2,m_cacheV3);
        emit sendDataToDatabase_dis(m_cacheV4,m_cacheV5,m_cacheV6);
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
float device1::scaledIntToFloat(const QByteArray &data, bool isLittleEndian)
{

    if (data.size() != 2)
        return 0.0f;

    // 读取 16 位原始值
    quint16 rawValue;
    //if (isLittleEndian) {
        rawValue = (quint8)data[0] | ((quint8)data[1] << 8);
    //} else {
        //rawValue = ((quint8)data[0] << 8) | (quint8)data[1];
    //}

    const float RANGE_SPAN = 20.48f;
    const float OFFSET = -10.24f;
    return (rawValue / 65535.0f) * RANGE_SPAN + OFFSET;
}

