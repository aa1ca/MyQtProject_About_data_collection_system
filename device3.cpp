#include "device3.h"
#include <QDateTime>

/**
 * @brief 一帧数据的分发：仅数据库缓存（振动数据不做实时绘图）
 */
void device3::handleFrame(const QList<float> &channels)
{
    // 本数据库批次第一个采样点：记录墙钟时间作为该批真实起始时间
    if (m_dbCache[0].isEmpty())
        m_dbBatchStartMs = QDateTime::currentMSecsSinceEpoch();

    // 数据库缓存：达到安全上限即冲刷（通道 1~2 → 电机振动数据表）
    //（正常切行由打击结束的静默冲刷驱动，见 flushDbBatch）
    for (int i = 0; i < channelCount(); ++i)
        m_dbCache[i].append(channels[i]);

    if (m_dbCache[0].size() >= MAX_CACHE)
        flushDbBatch();
}

/**
 * @brief 冲刷数据库批次：把当前缓存整体发射入库并清空
 *
 * 触发时机：① 缓存达到 MAX_CACHE 安全上限 ② 打击结束（静默冲刷）
 *          ③ 手动停止监听。保证数据库"一行 = 一击"。
 */
void device3::flushDbBatch()
{
    if (m_dbCache[0].isEmpty())
        return;   // 无残余数据

    emit sendDataToDatabase(m_dbBatchStartMs, m_dbCache[0], m_dbCache[1]);
    for (auto &cache : m_dbCache)
        cache.clear();
}
