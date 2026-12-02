#ifndef DATABASE_H
#define DATABASE_H

#include <QObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDateTime>
#include <QMetaType>
#include <QStringList>
#include <QVector>

/** 一次打击的回放数据（数据库线程内已解析完成，UI 线程直接批量绘制） */
struct StrikeReplay
{
    bool speedOk = false;            ///< 速度表命中包含该时刻的行
    bool disOk = false;              ///< 位移表命中
    bool forceOk = false;            ///< 打击力表命中
    bool springOk = false;           ///< 碟簧位移表命中（PLC）
    bool pressureOk = false;         ///< 油压表命中（PLC）
    bool tempOk = false;             ///< 螺母温度表命中（PLC）
    qint64 speedStartMs = 0;         ///< 速度表命中行的批次起始时间(ms epoch)
    qint64 disStartMs = 0;
    qint64 forceStartMs = 0;
    qint64 springStartMs = 0;
    qint64 pressureStartMs = 0;
    qint64 tempStartMs = 0;
    QVector<double> speed[4];        ///< 滑块速度 1~4（0~1 板1，2~3 PLC）
    QVector<double> dis[4];          ///< 滑块位移 1~4（0~1 板1，2~3 PLC）
    QVector<double> force[4];        ///< 打击力 1~4
    QVector<QVector<double>> spring;  ///< 碟簧位移（外层=路，PLC）
    QVector<QVector<double>> pressure;///< 油压（外层=路，PLC）
    QVector<QVector<double>> temp;    ///< 螺母温度（外层=路，PLC）
};
Q_DECLARE_METATYPE(StrikeReplay)

/** 查询列表一页的结果 */
struct ListResult
{
    bool ok = false;                 ///< 查询是否成功
    int totalRecords = 0;            ///< 筛选时间范围内的总记录数（五表时间去重）
    QStringList timeRows;            ///< 本页的时间字符串
    QStringList sourceRows;          ///< 与 timeRows 一一对应的数据来源（板卡1/板卡2/PLC）
};
Q_DECLARE_METATYPE(ListResult)

/** 一条报警阈值配置（报警阈值配置表的一行，超限报警判据） */
struct AlarmThreshold
{
    QString channel;      ///< 通道名（如 油压1 / 螺母温度1 / 打击力偏载率），入库主键
    QString category;     ///< 类别（界面分组显示用，不入库）
    double upper = qQNaN(); ///< 上限阈值（NaN=不检查该方向；有效阈值可为 0 或负数）
    double lower = qQNaN(); ///< 下限阈值（NaN=不检查该方向；有效阈值可为 0 或负数）
    bool enabled = true;  ///< 该通道报警是否启用
};
Q_DECLARE_METATYPE(AlarmThreshold)

/**
 * @brief 数据库工作线程对象：唯一的数据库访问入口
 *
 * 所有 SQL（实时入库、回放查询、列表查询）都在本线程队列串行执行，
 * UI 线程不持有任何数据库连接。连接失败时通过 databaseError 通知 UI。
 */
class database : public QObject
{
    Q_OBJECT
public:
    explicit database(QObject *parent = nullptr);

    /** 报警阈值出厂默认值（34 路：33 通道 + 打击力偏载率），UI 建行与建表预置共用 */
    static QVector<AlarmThreshold> defaultAlarmThresholds();

signals:
    /** 回放查询完成（数据已解析，UI 线程批量绘图） */
    void strikeReady(const StrikeReplay &replay);
    /** 列表页查询完成 */
    void listReady(const ListResult &result);
    /** 报警阈值配置读取完成（表空时已预置默认值） */
    void alarmConfigReady(const QVector<AlarmThreshold> &rows);
    /** 报警阈值配置保存完成 */
    void alarmConfigSaved(bool ok);
    /** 查询执行失败提示（用户操作触发，UI 弹窗显示） */
    void databaseError(const QString &message);
    /**
     * 数据库健康状态翻转：healthy=false 异常（附原因）、true 恢复。
     * 仅在"正常转异常/异常转正常"时发一次——后台入库的连接/写入失败
     * 不再逐批发 databaseError 弹窗，由 UI 状态栏常驻显示。
     */
    void databaseHealthChanged(bool healthy, const QString &message);

public slots:
    // timestampMs = 设备端记录的本批首采样点时间(ms epoch)，写入[时间]列
    void saveDataToDatabase_value1(qint64 timestampMs,const QVector<float>& Values1,const QVector<float>& Values2);
    void initDatabaseThread();
    void saveDataToDatabase_dis(qint64 timestampMs,const QVector<float>& Values1,const QVector<float>& Values2);
    void device2saveDataToDatabase(qint64 timestampMs,
                                   const QVector<float>& Values1,
                                   const QVector<float>& Values2,
                                   const QVector<float>& Values3,
                                   const QVector<float>& Values4);
    void device3saveDataToDatabase(qint64 timestampMs,
                                   const QVector<float>& Values1,
                                   const QVector<float>& Values2);

    /** PLC 碟簧位移入库（channels[i] = 第 i 路的一批采样点，跟随板1 批次发射） */
    void saveSpringToDatabase(qint64 timestampMs,
                              const QVector<QVector<float>> &channels);
    /** PLC 油压入库（与碟簧位移同一批发射） */
    void savePressureToDatabase(qint64 timestampMs,
                                const QVector<QVector<float>> &channels);
    /** PLC 螺母温度入库（与碟簧位移同一批发射，同一时间戳） */
    void saveTempToDatabase(qint64 timestampMs,
                            const QVector<QVector<float>> &channels);
    /** PLC 采的滑块速度+位移入库：与板1 采的 2 路合并成速度/位移表各 4 列 */
    void saveSpeedDisToDatabase(qint64 timestampMs,
                                const QVector<QVector<float>> &speed,
                                const QVector<QVector<float>> &dis);

    /** 回放查询：取包含 tsMs 时刻的打击数据（速度/位移/打击力三张表）并解析 */
    void queryStrike(qint64 tsMs);
    /** 列表查询：筛选时间范围内第 page 页的时间记录 */
    void queryList(const QString &startTime, const QString &endTime, int page, int pageSize);
    /** 读取报警阈值配置（表不存在则建、表空则预置默认值），结果经 alarmConfigReady 回传 */
    void loadAlarmConfig();
    /** 整体覆盖保存报警阈值配置，完成经 alarmConfigSaved 回传 */
    void saveAlarmConfig(const QVector<AlarmThreshold> &rows);

private:
    /** 确保连接可用：未打开则尝试重开（懒重连）。失败只在健康状态翻转时通知一次 */
    bool ensureConnected();
    /** 写入/查询结果上报：失败仅在健康状态翻转时通知（状态栏常驻），成功则恢复状态 */
    void reportWrite(bool ok, const QString &what, const QSqlError &err);
    /** 逗号分隔的数值串 -> 数值数组 */
    static void parseChannel(const QString &csv, QVector<double> &out);
    /** 按时间戳写入自己的列：该时间戳无行则插入（其他列留空），有行则只更新这些列。
     *  板1 与 PLC 各写各的列，互不依赖到达顺序，也不要求对方在线（本线程串行，无并发） */
    bool upsertRow(qint64 ts, const QString &table, const QStringList &cols,
                   const QStringList &csvs);
    /** 报警阈值整体覆盖写入（事务内先清后插），返回是否成功；不发信号 */
    bool writeAlarmConfigRows(const QVector<AlarmThreshold> &rows);

    QSqlDatabase db;

    bool m_dbHealthy = true;   ///< 数据库健康状态（连接与写入共用；异常期间状态栏常驻提示）
    bool m_useDm = true;       ///< 后端类型（config.ini 的 backend：dm/sqlserver），影响建表大列与分页方言
};

#endif // DATABASE_H
