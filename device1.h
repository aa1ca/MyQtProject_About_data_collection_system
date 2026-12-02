#ifndef DEVICE1_H
#define DEVICE1_H

#include "boardworker.h"

/**
 * @brief 开发板1 —— 滑块速度 / 位移采集板
 *
 * 协议：19 字节帧 = 0x01(帧头) + 1 字节保留 + 8 通道 × 2 字节(小端) + 0x0A(帧尾)
 * 通道分配：1~2 → 滑块速度；3~4 → 滑块位移；5~8 保留
 *（速度/位移各另有 2 路由 PLC 采集，入库时合并成 4 路表）
 */
class device1 : public BoardWorker
{
    Q_OBJECT
public:
    explicit device1(QObject *parent = nullptr) : BoardWorker(parent) {}

protected:
    // ===== 协议差异点 =====
    int frameLength() const override { return 19; }   // 完整帧长（字节）
    int channelCount() const override { return 8; }   // 每帧通道数

    /** 一帧分发：填绘图缓存（满 50 点发 UI）、填数据库缓存（满 8000 点发入库信号） */
    void handleFrame(const QList<float> &channels) override;

    /** 冲刷数据库批次：发射残余数据入库（满批/打击结束静默冲刷/手动停止时调用） */
    void flushDbBatch() override;

    /** 发射并清空绘图缓存，满50点或打击结束时调用。 */
    void flushPlotBatch() override;

    void notifyConnected() override    { emit device1connect(); }
    void notifyDisconnected() override { emit device1disconnect(); }

signals:
    /** 连接状态：开发板接入成功 */
    void device1connect();
    /** 连接状态：开发板断开 */
    void device1disconnect();

    /** 绘图数据：每 PLOT_BATCH_SIZE 点批量发射（8 通道） */
    void senddata(QVector<float> Values1,
                  QVector<float> Values2,
                  QVector<float> Values3,
                  QVector<float> Values4,
                  QVector<float> Values5,
                  QVector<float> Values6,
                  QVector<float> Values7,
                  QVector<float> Values8);

    /** 入库数据：滑块速度（板1 采的 2 路，与 PLC 采的 2 路合并成速度表） */
    void sendDataToDatabase(qint64 ts, QVector<float> d1, QVector<float> d2);

    /** 入库数据：滑块位移（板1 采的 2 路，与 PLC 采的 2 路合并成位移表） */
    void sendDataToDatabase_dis(qint64 ts, QVector<float> d1, QVector<float> d2);

private:
    static constexpr int PLOT_BATCH_SIZE = 50;    // 绘图批量：每 50 点发一次 UI
    static constexpr int MAX_CACHE       = 8000;  // 数据库批量：每 8000 点入库一次

    QVector<float> m_plotCache[8];  ///< 绘图缓存（8 路）
    QVector<float> m_dbCache[8];    ///< 数据库缓存（8 路）
};

#endif // DEVICE1_H
