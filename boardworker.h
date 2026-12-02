#ifndef BOARDWORKER_H
#define BOARDWORKER_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QByteArray>
#include <QList>

class QTimer;

/**
 * @brief 采集开发板通信基类（运行于独立工作线程）
 *
 * 封装三块开发板完全相同的通信骨架：
 *   - TCP 服务器生命周期（创建 / 监听 / 关闭）
 *   - 客户端连接管理（接入、断开清理、断线后保持监听等待重连）
 *   - TCP 粘包 / 拆包处理（帧头 0x01 + 帧尾 0x0A + 定长校验）
 *   - 帧内通道解码（16 位小端原始值 -> 物理值）
 *
 * 子类（device1 / device2 / device3）通过重写虚函数声明差异：
 *   协议参数（帧长、通道数）与数据分发（绘图缓存、数据库入库信号）。
 * 注：Qt 信号不能是虚函数，故连接状态通知也以虚函数钩子形式交由子类发射。
 */
class BoardWorker : public QObject
{
    Q_OBJECT
public:
    explicit BoardWorker(QObject *parent = nullptr);

public slots:
    /** 设置监听地址（主线程直接调用，须在 initDevice 之前） */
    void setListenAddress(const QString &ip, quint16 port);

    /** 在工作线程中创建 TCP 服务器并开始监听 */
    void initDevice();

    /** 停止监听并断开客户端连接 */
    void stopServer();

    /** 跟随板1 的批次刷库：用板1 的批次起始时间作为本批[时间]列（板2 对齐用） */
    void followBatchFlush(qint64 batchStartMs);

signals:
    /** 第一帧有效数据开始一次打击；先于本次所有绘图批次发射。 */
    void strikeStarted(qint64 startTimeMs);
    /** 尾批已发送、本次采集结束（静默、断开或手动停止）。 */
    void strikeFinished();

protected slots:
    /** 开发板接入：接管新 socket，发射连接成功通知 */
    void onNewConnection();

    /** 开发板断开：只清理客户端 socket，服务器继续监听等待重连 */
    void onDisconnected();

    /** 读取 socket 数据，循环提取完整帧并解码通道后交子类分发 */
    void onReadyRead();

    /** 静默冲刷：连续 IDLE_FLUSH_MS 毫秒无数据视为打击结束，冲刷残余批次 */
    void onIdleFlushTimeout();

protected:
    // ================= 子类必须实现的差异点（纯虚函数） =================

    /** 完整帧长度（字节，含帧头帧尾），device1/2=19，device3=15 */
    virtual int frameLength() const = 0;

    /** 每帧包含的通道数，device1/2=8，device3=6 */
    virtual int channelCount() const = 0;

    /** 一帧数据分发：子类在此填充绘图缓存 / 数据库缓存并按批量发射信号 */
    virtual void handleFrame(const QList<float> &channels) = 0;

    /** 发射"已连接"信号（子类信号名不同：device1connect 等） */
    virtual void notifyConnected() = 0;

    /** 发射"已断开"信号（子类信号名不同：device1disconnect 等） */
    virtual void notifyDisconnected() = 0;

    /**
     * @brief 冲刷数据库批量缓存（静默冲刷 / 停止监听时调用）
     *
     * 打击结束后板子停止发数据，缓存中不足 MAX_CACHE 的残余批次
     * 由基类的静默定时器触发本函数立即发射入库。
     * 满 MAX_CACHE 仍会切分数据库批次；数据库批次边界不等于打击边界。
     * 子类实现：缓存为空直接返回；否则发射入库信号并清空全部数据库缓存。
     */
    virtual void flushDbBatch() = 0;

    /** 补发绘图尾批；无实时绘图的设备使用默认空实现。 */
    virtual void flushPlotBatch() {}

    /** 统一结束本次打击：补发尾批、冲刷入库、通知界面，重复调用无副作用。 */
    void finishStrike();

    /** 16 位小端原始值 -> 物理值：raw/65535*20.48-10.24 */
    static float scaledIntToFloat(const QByteArray &raw2Bytes);

    // ================= 通信状态成员 =================

    QTcpServer *m_pTcpServer = nullptr;     ///< 监听服务器（父对象为本 worker，随其销毁）
    QTcpSocket *m_pClientSocket = nullptr;  ///< 当前连接的开发板客户端
    bool m_isListening = false;             ///< 是否处于监听状态（防止重复启动）
    QString m_listenIp;                     ///< 监听 IP 地址
    quint16 m_listenPort = 0;               ///< 监听端口
    QByteArray m_recvBuffer;                ///< 接收缓存（解决 TCP 粘包/拆包）
    qint64 m_dbBatchStartMs = 0;            ///< 当前数据库批次首采样点的墙钟时间(ms)
    qint64 m_externalBatchStartMs = 0;      ///< 板1 广播的批次时间戳（0=未收到，用 m_dbBatchStartMs）
    QTimer *m_pIdleFlushTimer = nullptr;    ///< 静默冲刷定时器（打击结束=数据流静默）

    /** 静默判定时长：超过该时间无数据即认为打击结束，冲刷残余批次 */
    static constexpr int IDLE_FLUSH_MS = 500;

private:
    bool m_strikeActive = false; ///< 本设备正在接收一次打击；仅工作线程访问。
};

#endif // BOARDWORKER_H
