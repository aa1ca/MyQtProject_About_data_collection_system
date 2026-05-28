#ifndef DEVICE3_H
#define DEVICE3_H

#include <QObject>
#include<QTcpServer>
#include <QTcpSocket>
#include <QMutex>
class device3 : public QObject
{
    Q_OBJECT
public:
    explicit device3(QObject *parent = nullptr);
public slots:
    void setparameter(QString ip,int port);
    void onNewConnection1();
    void onDisconnected1();
    void initDevice();// 线程中初始化服务端
    void readydata();
    void parseData(const QByteArray &Data);
    float scaledIntToFloat(const QByteArray& data);
    void stopServer();
signals:
    void device3connect();
    void device3disconnect();
    // 满4096条 → 发给数据库线程
    void sendDataToDatabase(QVector<float> d1,QVector<float> d2);
private:
    QTcpSocket *m_socket1;
    QTcpServer *m_server1;
    bool m_isRunning;
    QString m_ip;
    int m_port;
    QByteArray m_recvBuffer; // 接收缓存，解决TCP粘包拆包

    //数据累积缓存（8路）
    QVector<float> m_cacheV1;
    QVector<float> m_cacheV2;
    QVector<float> m_cacheV3;
    QVector<float> m_cacheV4;
    QVector<float> m_cacheV5;
    QVector<float> m_cacheV6;
    QVector<float> m_cacheV7;
    QVector<float> m_cacheV8;

    QMutex m_cacheMutex; // 缓存锁
    const int MAX_CACHE = 4096; // 累积4096条存库
};

#endif // DEVICE3_H
