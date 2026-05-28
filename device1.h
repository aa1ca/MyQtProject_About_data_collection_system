#ifndef DEVICE1_H
#define DEVICE1_H

#include <QMutex>
#include <QObject>
#include<QTcpServer>
#include <QTcpSocket>
class device1 : public QObject
{
    Q_OBJECT
public:
    explicit device1(QObject *parent = nullptr);
public slots:
    void setparameter(QString ip,int port);
    void onNewConnection1();
    void onDisconnected1();
    void initDevice();        // 线程中初始化服务端
    void readydata();
    void parseData(const QByteArray &Data);
    float scaledIntToFloat(const QByteArray& data, bool isLittleEndian = false);
    void stopServer();
signals:
    void device1connect();
    void device1disconnect();
    void senddata(QVector<float> Values1,
                  QVector<float> Values2,
                  QVector<float> Values3,
                  QVector<float> Values4,
                  QVector<float> Values5,
                  QVector<float> Values6,
                  QVector<float> Values7,
                  QVector<float> Values8);
    // ✅ 【新增】满2000条 → 发给数据库线程
    void sendDataToDatabase(QVector<float> d1,QVector<float> d2,QVector<float> d3);
    void sendDataToDatabase_dis(QVector<float> d1,QVector<float> d2,QVector<float> d3);
private:
    QTcpSocket *m_socket1;
    QTcpServer *m_server1;
    bool m_isRunning;
    QString m_ip;
    int m_port;
    QByteArray m_recvBuffer; // 接收缓存，解决TCP粘包拆包

    // 绘图用批量缓存
    QVector<float> m_plot1, m_plot2, m_plot3, m_plot4;
    QVector<float> m_plot5, m_plot6, m_plot7, m_plot8;
    const int PLOT_BATCH_SIZE = 50; // 每50点发一次给UI绘图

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
    const int MAX_CACHE = 2000; // 累积2000条存库
};

#endif // DEVICE1_H
