#ifndef DEVICE3_H
#define DEVICE3_H

#include "boardworker.h"

/**
 * @brief 开发板3 —— 电机振动采集板
 *
 * 协议：15 字节帧 = 0x01(帧头) + 1 字节保留 + 6 通道 × 2 字节(小端) + 0x0A(帧尾)
 * 通道分配：1~2 → 电机振动（入库）；3~6 仅解析预留
 * 说明：振动数据不做实时绘图，仅批量入库。
 */
class device3 : public BoardWorker
{
    Q_OBJECT
public:
    explicit device3(QObject *parent = nullptr) : BoardWorker(parent) {}

protected:
    // ===== 协议差异点 =====
    int frameLength() const override { return 15; }   // 完整帧长（字节）
    int channelCount() const override { return 6; }   // 每帧通道数

    /** 一帧分发：无绘图，仅填数据库缓存（满 4096 点发入库信号） */
    void handleFrame(const QList<float> &channels) override;

    /** 冲刷数据库批次：发射残余数据入库（满批/打击结束静默冲刷/手动停止时调用） */
    void flushDbBatch() override;

    void notifyConnected() override    { emit device3connect(); }
    void notifyDisconnected() override { emit device3disconnect(); }

signals:
    /** 连接状态：开发板接入成功 */
    void device3connect();
    /** 连接状态：开发板断开 */
    void device3disconnect();

    /** 入库数据：电机振动（满 MAX_CACHE 点，时间戳 = 本批首采样点时刻） */
    void sendDataToDatabase(qint64 ts, QVector<float> d1, QVector<float> d2);

private:
    static constexpr int MAX_CACHE = 4096;  // 数据库批量：每 4096 点入库一次

    QVector<float> m_dbCache[6];  ///< 数据库缓存（6 路）
};

#endif // DEVICE3_H
