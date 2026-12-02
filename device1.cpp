#include "device1.h"
#include <QDateTime>

/**
 * @brief 一帧数据的分发：绘图缓存 + 数据库缓存 + 批量信号
 */

 
void device1::handleFrame(const QList<float> &channels)
{
    // 本数据库批次第一个采样点：记录墙钟时间作为该批真实起始时间
    if (m_dbCache[0].isEmpty())
        m_dbBatchStartMs = QDateTime::currentMSecsSinceEpoch();

    // ---------- 1. 绘图缓存：满 50 点批量发射给 UI ----------
    for (int i = 0; i < channelCount(); ++i)
        m_plotCache[i].append(channels[i]);

    if (m_plotCache[0].size() >= PLOT_BATCH_SIZE)
        flushPlotBatch();

    // ---------- 2. 数据库缓存：达到安全上限即冲刷 ----------
    //   通道 1~2 → 滑块速度表；通道 3~4 → 滑块位移表；5~8 保留
    for (int i = 0; i < channelCount(); ++i)
        m_dbCache[i].append(channels[i]);

    if (m_dbCache[0].size() >= MAX_CACHE)
        flushDbBatch();
}

/**
 * @brief 冲刷数据库批次：把当前缓存整体发射入库并清空
 *
 * 触发时机：① 缓存达到 MAX_CACHE 安全上限 ② 打击结束（静默冲刷）
 *          ③ 手动停止监听。满上限仍会分批，不影响绘图的打击边界。
 */
void device1::flushDbBatch()
{
    if (m_dbCache[0].isEmpty())
        return;   // 无残余数据

    emit sendDataToDatabase(m_dbBatchStartMs,
                            m_dbCache[0], m_dbCache[1]);
    emit sendDataToDatabase_dis(m_dbBatchStartMs,
                                m_dbCache[2], m_dbCache[3]);
    for (auto &cache : m_dbCache)
        cache.clear();
}

/** 绘图尾批与数据库批次相互独立，结束时不足50点也必须发送。 */
void device1::flushPlotBatch()
{
    if (m_plotCache[0].isEmpty())
        return;
    emit senddata(m_plotCache[0], m_plotCache[1], m_plotCache[2], m_plotCache[3],
                  m_plotCache[4], m_plotCache[5], m_plotCache[6], m_plotCache[7]);
    for (auto &cache : m_plotCache)
        cache.clear();
}
