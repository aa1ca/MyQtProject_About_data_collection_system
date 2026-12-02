#include "database.h"
#include <QSettings>
#include <QCoreApplication>

namespace {
/** PLC 通道数（与 plcworker.h 保持一致） */
constexpr int kSpringChannels = 16;
constexpr int kPressureChannels = 4;
constexpr int kTempChannels = 1;
}

/** 库里的阈值文本 -> 数值：空串/非法 = 不检查（NaN）；数字原样保留（含 0 与负数） */
static double parseStoredThreshold(const QString &text)
{
    if (text.isEmpty())
        return qQNaN();
    bool ok = false;
    const double v = text.toDouble(&ok);
    return ok ? v : qQNaN();
}

/** 逗号串拼接：一批浮点采样点 -> "v1,v2,..." */
static QString toCsv(const QVector<float> &v)
{
    QStringList l;
    l.reserve(v.size());
    for (float f : v)
        l << QString::number(f);
    return l.join(QLatin1Char(','));
}

database::database(QObject *parent)
    : QObject{parent}
{
    // 自定义类型经队列连接跨线程传递前必须注册
    qRegisterMetaType<StrikeReplay>("StrikeReplay");
    qRegisterMetaType<ListResult>("ListResult");
    qRegisterMetaType<QVector<QVector<double>>>("QVector<QVector<double>>");
    qRegisterMetaType<AlarmThreshold>("AlarmThreshold");
    qRegisterMetaType<QVector<AlarmThreshold>>("QVector<AlarmThreshold>");
}

/** 报警阈值出厂默认值：占位量程，真实阈值需现场标定后在设置页修改 */
QVector<AlarmThreshold> database::defaultAlarmThresholds()
{
    auto make = [](const QString &category, const QString &channel,
                   double upper, double lower) {
        AlarmThreshold r;
        r.category = category;
        r.channel = channel;
        r.upper = upper;
        r.lower = lower;
        return r;
    };

    QVector<AlarmThreshold> rows;
    for (int i = 1; i <= 4; ++i)
        rows << make(QStringLiteral("滑块速度"), QStringLiteral("滑块速度%1").arg(i), 9.5, qQNaN());
    for (int i = 1; i <= 4; ++i)
        rows << make(QStringLiteral("滑块位移"), QStringLiteral("滑块位移%1").arg(i), 9.5, qQNaN());
    for (int i = 1; i <= 4; ++i)
        rows << make(QStringLiteral("打击力"), QStringLiteral("打击力%1").arg(i), 9.5, 1.0);
    for (int i = 1; i <= 16; ++i)
        rows << make(QStringLiteral("碟簧位移"), QStringLiteral("碟簧位移%1").arg(i), 9.5, qQNaN());
    for (int i = 1; i <= 4; ++i)
        rows << make(QStringLiteral("油压"), QStringLiteral("油压%1").arg(i), 9.5, 0.5);
    rows << make(QStringLiteral("螺母温度"), QStringLiteral("螺母温度1"), 80.0, qQNaN());
    rows << make(QStringLiteral("特殊规则"), QStringLiteral("打击力偏载率"), 20.0, qQNaN());
    return rows;
}

void database::saveDataToDatabase_value1(qint64 timestampMs, const QVector<float> &Values1, const QVector<float> &Values2)
{
    if (!ensureConnected())
        return;   // 连接不可用：已弹窗提示，丢弃本批

    if (Values1.isEmpty())
        return;

    // 板1 只写第 1/2 列：该时间戳已有行（PLC 先到）则补列，无行则插入（PLC 列留空）
    upsertRow(timestampMs, QStringLiteral("滑块速度数据"),
              {QStringLiteral("滑块速度1"), QStringLiteral("滑块速度2")},
              {toCsv(Values1), toCsv(Values2)});
}

void database::initDatabaseThread()
{
    // ODBC 方式连接（达梦/SQL Server 都走 QODBC，只换连接串）
    db = QSqlDatabase::addDatabase("QODBC", "threadDB");

    // 连接参数从 exe 同目录 config.ini 读取（源码不含口令；模板见 config.ini.example）
    const QString iniPath =
            QCoreApplication::applicationDirPath() + QStringLiteral("/config.ini");
    QSettings settings(iniPath, QSettings::IniFormat);
    const QString backend = settings.value(QStringLiteral("database/backend"),
                                           QStringLiteral("dm")).toString().toLower();
    const QString server = settings.value(QStringLiteral("database/server")).toString();
    const QString port = settings.value(QStringLiteral("database/port")).toString();
    const QString dbname = settings.value(QStringLiteral("database/dbname"),
                                          QStringLiteral("datatest")).toString();
    const QString user = settings.value(QStringLiteral("database/user")).toString();
    const QString password = settings.value(QStringLiteral("database/password")).toString();

    if (server.isEmpty() || port.isEmpty() || user.isEmpty() || password.isEmpty()) {
        m_dbHealthy = false;
        emit databaseHealthChanged(
            false, QStringLiteral("数据库配置不完整：请在软件目录的 config.ini 填写 "
                                  "[database] 的 server/port/user/password（参照 config.ini.example）"));
        return;
    }

    m_useDm = (backend != QLatin1String("sqlserver"));
    QString dsn;
    if (m_useDm) {
        // 达梦：默认端口 5236；应用专用账号由 init_dm.sql 创建（不用 SYSDBA 连）
        dsn = QString("DRIVER={DM8 ODBC DRIVER};"
                      "SERVER=%1:%2;"
                      "UID=%3;"
                      "PWD=%4;")
                  .arg(server, port, user, password);
    } else {
        // SQL Server：旧库，保留用于历史数据回放
        dsn = QString("DRIVER={ODBC Driver 17 for SQL Server};"
                      "SERVER=%1;"
                      "DATABASE=%2;"
                      "UID=%3;"
                      "PWD=%4;")
                  .arg(server, dbname, user, password);
    }
    db.setDatabaseName(dsn);

    if (!db.open())
    {
        qDebug() << "无法打开数据库: " << db.lastError().text();
        return;
    }

    // 创建数据表（表已存在则建表失败，静默跳过，与原逻辑一致）。
    // 引号用双引号：达梦和 SQL Server（ODBC 默认 QUOTED_IDENTIFIER ON）都支持；
    // 大文本列：达梦 TEXT，SQL Server NVARCHAR(max)；
    // 正式表+索引已由 init_dm.sql 预建，这里只是兜底
    QSqlQuery query(db);
    const QString bigText = m_useDm ? QStringLiteral("TEXT")
                                    : QStringLiteral("NVARCHAR(max)");
    auto createTable = [&](const QString &table, const QStringList &channels) {
        QStringList defs{QStringLiteral("\"时间\" VARCHAR(50)")};
        for (const QString &ch : channels)
            defs << QStringLiteral("\"%1\" %2").arg(ch, bigText);
        query.exec(QStringLiteral("CREATE TABLE \"%1\" (%2)")
                       .arg(table, defs.join(QStringLiteral(", "))));
    };
    createTable(QStringLiteral("滑块速度数据"),
                {QStringLiteral("滑块速度1"), QStringLiteral("滑块速度2"),
                 QStringLiteral("滑块速度3"), QStringLiteral("滑块速度4")});
    createTable(QStringLiteral("滑块位移数据"),
                {QStringLiteral("滑块位移1"), QStringLiteral("滑块位移2"),
                 QStringLiteral("滑块位移3"), QStringLiteral("滑块位移4")});
    createTable(QStringLiteral("打击力数据"),
                {QStringLiteral("打击力1"), QStringLiteral("打击力2"), QStringLiteral("打击力3"), QStringLiteral("打击力4")});
    createTable(QStringLiteral("电机振动数据"),
                {QStringLiteral("电机振动1"), QStringLiteral("电机振动2")});
    // 碟簧位移 16 路、油压 4 路：列名按路数动态生成
    {
        QStringList springCols;
        for (int i = 1; i <= kSpringChannels; ++i)
            springCols << QStringLiteral("碟簧位移%1").arg(i);
        createTable(QStringLiteral("碟簧位移数据"), springCols);
    }
    {
        QStringList pressureCols;
        for (int i = 1; i <= kPressureChannels; ++i)
            pressureCols << QStringLiteral("油压%1").arg(i);
        createTable(QStringLiteral("油压数据"), pressureCols);
    }
    {
        QStringList tempCols;
        for (int i = 1; i <= kTempChannels; ++i)
            tempCols << QStringLiteral("螺母温度%1").arg(i);
        createTable(QStringLiteral("螺母温度数据"), tempCols);
    }
}

void database::saveDataToDatabase_dis(qint64 timestampMs, const QVector<float> &Values1, const QVector<float> &Values2)
{
    if (!ensureConnected())
        return;

    if (Values1.isEmpty())
        return;

    // 板1 只写第 1/2 列（与 value1 的速度列各自独立 upsert，同一时间戳自动同合并成一行）
    upsertRow(timestampMs, QStringLiteral("滑块位移数据"),
              {QStringLiteral("滑块位移1"), QStringLiteral("滑块位移2")},
              {toCsv(Values1), toCsv(Values2)});
}

/** PLC 采的滑块速度+位移：只写第 3/4 列，与板1 是否在线、谁先到都无关 */
void database::saveSpeedDisToDatabase(qint64 timestampMs,
                                      const QVector<QVector<float>> &speed,
                                      const QVector<QVector<float>> &dis)
{
    if (!ensureConnected())
        return;

    if ((speed.isEmpty() || speed[0].isEmpty()) && (dis.isEmpty() || dis[0].isEmpty()))
        return;

    const QVector<float> empty;
    upsertRow(timestampMs, QStringLiteral("滑块速度数据"),
              {QStringLiteral("滑块速度3"), QStringLiteral("滑块速度4")},
              {toCsv(speed.value(0, empty)), toCsv(speed.value(1, empty))});
    upsertRow(timestampMs, QStringLiteral("滑块位移数据"),
              {QStringLiteral("滑块位移3"), QStringLiteral("滑块位移4")},
              {toCsv(dis.value(0, empty)), toCsv(dis.value(1, empty))});
}

/**
 * @brief 按时间戳写入自己的列（板1 与 PLC 各写各的列的公共实现）
 *
 * 该时间戳已有行 → UPDATE 只更新 cols 这些列（对方已写的列不动）；
 * 无行 → INSERT，其余列留空。全部槽在本线程串行执行，先到建行、后到补列，无并发竞争；
 * 不用 UPDATE 受影响行数判断（部分 ODBC 驱动返回 -1），先 SELECT 再决定，行为确定。
 */
bool database::upsertRow(qint64 ts, const QString &table, const QStringList &cols,
                         const QStringList &csvs)
{
    const QString timeStr = QDateTime::fromMSecsSinceEpoch(ts).toString("yyyy-MM-dd HH:mm:ss.zzz");

    bool exists = false;
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT COUNT(*) FROM \"%1\" WHERE \"时间\" = ?").arg(table));
        q.addBindValue(timeStr);
        const bool ok = q.exec() && q.next();
        reportWrite(ok, QStringLiteral("查询批次行失败："), q.lastError());
        if (!ok)
            return false;
        exists = (q.value(0).toInt() > 0);
    }

    if (exists) {
        QSqlQuery u(db);
        QStringList sets;
        for (const QString &c : cols)
            sets << QStringLiteral("\"%1\" = ?").arg(c);
        u.prepare(QStringLiteral("UPDATE \"%1\" SET %2 WHERE \"时间\" = ?")
                      .arg(table, sets.join(QStringLiteral(", "))));
        for (const QString &s : csvs)
            u.addBindValue(s);
        u.addBindValue(timeStr);
        const bool ok = u.exec();
        reportWrite(ok, QStringLiteral("更新批次列失败："), u.lastError());
        return ok;
    }

    QSqlQuery ins(db);
    QStringList colSql{QStringLiteral("\"时间\"")};
    for (const QString &c : cols)
        colSql << QStringLiteral("\"%1\"").arg(c);
    QStringList ph;
    for (int i = 0; i < colSql.size(); ++i)
        ph << QStringLiteral("?");
    ins.prepare(QStringLiteral("INSERT INTO \"%1\" (%2) VALUES (%3)")
                    .arg(table, colSql.join(QStringLiteral(",")), ph.join(QStringLiteral(","))));
    ins.addBindValue(timeStr);
    for (const QString &s : csvs)
        ins.addBindValue(s);
    const bool ok = ins.exec();
    reportWrite(ok, QStringLiteral("插入批次行失败："), ins.lastError());
    return ok;
}

void database::device2saveDataToDatabase(qint64 timestampMs, const QVector<float> &Values1, const QVector<float> &Values2, const QVector<float> &Values3, const QVector<float> &Values4)
{
    if (!ensureConnected())
        return;   // 连接不可用：已弹窗提示，丢弃本批

    if (Values1.isEmpty())
        return;

    QString tableName = "打击力数据";
    // 把2000个数据拼成字符串
    QStringList list1,list2,list3,list4;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    for (float f : Values3) {
        list3 << QString::number(f);
    }
    for (float f : Values4) {
        list4 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    QString dataStr3 = list3.join(",");
    QString dataStr4 = list4.join(",");
    // 时间 = 设备端记录的本批首采样点时间（真实采样时刻，非入库时刻）
    QString timeStr = QDateTime::fromMSecsSinceEpoch(timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query(db);
    query.prepare("INSERT INTO " + tableName + " (时间,打击力1,打击力2,打击力3,打击力4) "
                                               "VALUES (?, ?,?,?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);
    query.addBindValue(dataStr3);
    query.addBindValue(dataStr4);
    reportWrite(query.exec(), QStringLiteral("保存打击力失败："), query.lastError());
}

void database::device3saveDataToDatabase(qint64 timestampMs, const QVector<float> &Values1, const QVector<float> &Values2)
{
    if (!ensureConnected())
        return;   // 连接不可用：已弹窗提示，丢弃本批

    if (Values1.isEmpty())
        return;

    QString tableName = "电机振动数据";

    QStringList list1,list2;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    // 时间 = 设备端记录的本批首采样点时间（真实采样时刻，非入库时刻）
    QString timeStr = QDateTime::fromMSecsSinceEpoch(timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query(db);
    query.prepare("INSERT INTO " + tableName + " (时间,电机振动1,电机振动2) "
                                               "VALUES (?, ?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);
    reportWrite(query.exec(), QStringLiteral("保存电机振动失败："), query.lastError());
}

void database::saveSpringToDatabase(qint64 timestampMs, const QVector<QVector<float>> &channels)
{
    if (!ensureConnected())
        return;   // 连接不可用：已弹窗提示，丢弃本批

    if (channels.isEmpty() || channels[0].isEmpty())
        return;

    QString tableName = "碟簧位移数据";
    QString timeStr = QDateTime::fromMSecsSinceEpoch(timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 列名与占位符按通道数动态生成：时间 + 碟簧位移1..N
    QStringList cols{"时间"};
    for (int i = 1; i <= channels.size(); ++i)
        cols << QString("碟簧位移%1").arg(i);

    QStringList placeholders;
    for (int i = 0; i < cols.size(); ++i)
        placeholders << QStringLiteral("?");
    QString sql = "INSERT INTO " + tableName + " (" + cols.join(",") + ") VALUES ("
                  + placeholders.join(",") + ")";

    QSqlQuery query(db);
    query.prepare(sql);
    query.addBindValue(timeStr);
    for (const QVector<float> &ch : channels) {
        QStringList parts;
        for (float f : ch)
            parts << QString::number(f);
        query.addBindValue(parts.join(","));
    }

    reportWrite(query.exec(), QStringLiteral("保存碟簧位移失败："), query.lastError());
}

void database::savePressureToDatabase(qint64 timestampMs, const QVector<QVector<float>> &channels)
{
    if (!ensureConnected())
        return;

    if (channels.isEmpty() || channels[0].isEmpty())
        return;

    QString tableName = "油压数据";
    QString timeStr = QDateTime::fromMSecsSinceEpoch(timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");

    QStringList cols{"时间"};
    for (int i = 1; i <= channels.size(); ++i)
        cols << QString("油压%1").arg(i);

    QStringList placeholders;
    for (int i = 0; i < cols.size(); ++i)
        placeholders << QStringLiteral("?");
    QString sql = "INSERT INTO " + tableName + " (" + cols.join(",") + ") VALUES ("
                  + placeholders.join(",") + ")";

    QSqlQuery query(db);
    query.prepare(sql);
    query.addBindValue(timeStr);
    for (const QVector<float> &ch : channels) {
        QStringList parts;
        for (float f : ch)
            parts << QString::number(f);
        query.addBindValue(parts.join(","));
    }

    reportWrite(query.exec(), QStringLiteral("保存油压失败："), query.lastError());
}


/** PLC 采的螺母温度入库：跟随板1 批次，[时间]列 = 批次起始时间（与碟簧/油压表一致） */
void database::saveTempToDatabase(qint64 timestampMs, const QVector<QVector<float>> &channels)
{
    if (!ensureConnected())
        return;   // 连接不可用：已弹窗提示，丢弃本批

    if (channels.isEmpty() || channels[0].isEmpty())
        return;

    QString tableName = "螺母温度数据";
    QString timeStr = QDateTime::fromMSecsSinceEpoch(timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");

    QStringList cols{"时间"};
    for (int i = 1; i <= channels.size(); ++i)
        cols << QString("螺母温度%1").arg(i);

    QStringList placeholders;
    for (int i = 0; i < cols.size(); ++i)
        placeholders << QStringLiteral("?");
    QString sql = "INSERT INTO " + tableName + " (" + cols.join(",") + ") VALUES ("
                  + placeholders.join(",") + ")";

    QSqlQuery query(db);
    query.prepare(sql);
    query.addBindValue(timeStr);
    for (const QVector<float> &ch : channels) {
        QStringList parts;
        for (float f : ch)
            parts << QString::number(f);
        query.addBindValue(parts.join(","));
    }

    reportWrite(query.exec(), QStringLiteral("保存螺母温度失败："), query.lastError());
}


// ================= 查询服务（全部在本线程串行执行） =================

/**
 * @brief 确保数据库连接可用（懒重连）
 *
 * 软件启动早于数据库服务的场景：启动时的 open 失败不致命，
 * 每次真正需要数据库时在此重试。连接失败只在"由正常转异常"时发一次
 * databaseHealthChanged（UI 弹一次窗 + 状态栏常驻红字），之后静默重试，
 * 不再逐批发弹窗；恢复连接时发一次恢复通知。
 */
bool database::ensureConnected()
{
    if (db.isOpen())
        return true;   // 连接在：健康状态由写入结果（reportWrite）维护
    if (db.open()) {
        if (!m_dbHealthy) {
            m_dbHealthy = true;
            emit databaseHealthChanged(true, QStringLiteral("数据库连接已恢复"));
        }
        return true;
    }
    if (m_dbHealthy) {
        m_dbHealthy = false;
        emit databaseHealthChanged(false,
                                   QStringLiteral("数据库连接失败：") + db.lastError().text());
    }
    return false;   // 本批丢弃；状态栏已常驻提示
}

/** 写入/查询结果上报：失败仅在健康状态翻转时通知一次，成功则恢复状态 */
void database::reportWrite(bool ok, const QString &what, const QSqlError &err)
{
    if (ok) {
        if (!m_dbHealthy) {
            m_dbHealthy = true;
            emit databaseHealthChanged(true, QStringLiteral("数据库恢复正常"));
        }
        return;
    }
    qDebug() << what << err.text();
    if (m_dbHealthy) {
        m_dbHealthy = false;
        emit databaseHealthChanged(false, what + err.text());
    }
}

/** 逗号分隔数值串 -> 数值数组（最耗时的解析放在数据库线程完成） */
void database::parseChannel(const QString &csv, QVector<double> &out)
{
    for (const QString &token : csv.split(QLatin1Char(','))) {
        bool ok = false;
        const double v = token.toDouble(&ok);
        if (ok)
            out.append(v);
    }
}

/**
 * @brief 回放查询：每张表取 ts ±500ms 内最近的一行，解析后一次性回传
 *
 * 联合采集时各表批次时间戳相同（精确命中）；单独采集时各设备批次起始时间
 * 相差数百毫秒，就近取行也能把同一击的数据调出来。有哪路数据置哪路 ok 标志，
 * UI 按路绘制（板1 缺席时 PLC 单独成行的数据同样能回放）。
 */
void database::queryStrike(qint64 tsMs)
{
    StrikeReplay replay;
    if (!ensureConnected()) {
        emit strikeReady(replay);   // 全部 ok=false：UI 清空曲线
        return;
    }

    // 时间列为定长 "yyyy-MM-dd HH:mm:ss.zzz"，字典序即时间序，直接字符串比较
    const QString fmt = QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz");
    const QString loStr = QDateTime::fromMSecsSinceEpoch(tsMs - 500).toString(fmt);
    const QString hiStr = QDateTime::fromMSecsSinceEpoch(tsMs + 500).toString(fmt);
    const QString cond = QStringLiteral("\"时间\" BETWEEN :lo AND :hi");
    auto rowMs = [&fmt](const QString &s) {
        return QDateTime::fromString(s, fmt).toMSecsSinceEpoch();
    };

    // 窗口内遍历取与 ts 最近的一行：窗口通常只有一行（批次间隔远大于 1s），
    // 写成 C++ 侧择近，不依赖 LIMIT/TOP 方言，也不依赖批次间隔恰好 8s 的隐含前提

    // ---- 1. 滑块速度（1/2 路板1、3/4 路 PLC）----
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",\"滑块速度1\",\"滑块速度2\",\"滑块速度3\",\"滑块速度4\" "
                                 "FROM \"滑块速度数据\" WHERE %1 ORDER BY \"时间\"").arg(cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.speedOk = true;
                    replay.speedStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.speed)
                        v.clear();
                    parseChannel(q.value(1).toString(), replay.speed[0]);
                    parseChannel(q.value(2).toString(), replay.speed[1]);
                    parseChannel(q.value(3).toString(), replay.speed[2]);
                    parseChannel(q.value(4).toString(), replay.speed[3]);
                }
            }
        }
    }

    // ---- 2. 滑块位移（1/2 路板1、3/4 路 PLC）----
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",\"滑块位移1\",\"滑块位移2\",\"滑块位移3\",\"滑块位移4\" "
                                 "FROM \"滑块位移数据\" WHERE %1 ORDER BY \"时间\"").arg(cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.disOk = true;
                    replay.disStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.dis)
                        v.clear();
                    parseChannel(q.value(1).toString(), replay.dis[0]);
                    parseChannel(q.value(2).toString(), replay.dis[1]);
                    parseChannel(q.value(3).toString(), replay.dis[2]);
                    parseChannel(q.value(4).toString(), replay.dis[3]);
                }
            }
        }
    }

    // ---- 3. 打击力（板2）----
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",\"打击力1\",\"打击力2\",\"打击力3\",\"打击力4\" "
                                 "FROM \"打击力数据\" WHERE %1 ORDER BY \"时间\"").arg(cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.forceOk = true;
                    replay.forceStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.force)
                        v.clear();
                    parseChannel(q.value(1).toString(), replay.force[0]);
                    parseChannel(q.value(2).toString(), replay.force[1]);
                    parseChannel(q.value(3).toString(), replay.force[2]);
                    parseChannel(q.value(4).toString(), replay.force[3]);
                }
            }
        }
    }

    // ---- 4. 碟簧位移（PLC）----
    {
        QStringList cols;
        for (int i = 1; i <= kSpringChannels; ++i)
            cols << QStringLiteral("\"碟簧位移%1\"").arg(i);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",%1 FROM \"碟簧位移数据\" WHERE %2 ORDER BY \"时间\"")
                      .arg(cols.join(QStringLiteral(",")), cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        replay.spring.resize(kSpringChannels);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.springOk = true;
                    replay.springStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.spring)
                        v.clear();
                    for (int i = 0; i < kSpringChannels; ++i)
                        parseChannel(q.value(1 + i).toString(), replay.spring[i]);
                }
            }
        }
    }

    // ---- 5. 油压（PLC）----
    {
        QStringList cols;
        for (int i = 1; i <= kPressureChannels; ++i)
            cols << QStringLiteral("\"油压%1\"").arg(i);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",%1 FROM \"油压数据\" WHERE %2 ORDER BY \"时间\"")
                      .arg(cols.join(QStringLiteral(",")), cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        replay.pressure.resize(kPressureChannels);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.pressureOk = true;
                    replay.pressureStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.pressure)
                        v.clear();
                    for (int i = 0; i < kPressureChannels; ++i)
                        parseChannel(q.value(1 + i).toString(), replay.pressure[i]);
                }
            }
        }
    }

    // ---- 6. 螺母温度（PLC）----
    {
        QStringList cols;
        for (int i = 1; i <= kTempChannels; ++i)
            cols << QStringLiteral("\"螺母温度%1\"").arg(i);
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT \"时间\",%1 FROM \"螺母温度数据\" WHERE %2 ORDER BY \"时间\"")
                      .arg(cols.join(QStringLiteral(",")), cond));
        q.bindValue(":lo", loStr);
        q.bindValue(":hi", hiStr);
        replay.temp.resize(kTempChannels);
        if (q.exec()) {
            bool found = false;
            qint64 best = 0;
            while (q.next()) {
                const qint64 diff = qAbs(rowMs(q.value(0).toString()) - tsMs);
                if (!found || diff < best) {
                    found = true;
                    best = diff;
                    replay.tempOk = true;
                    replay.tempStartMs = rowMs(q.value(0).toString());
                    for (auto &v : replay.temp)
                        v.clear();
                    for (int i = 0; i < kTempChannels; ++i)
                        parseChannel(q.value(1 + i).toString(), replay.temp[i]);
                }
            }
        }
    }

    emit strikeReady(replay);
}

/**
 * @brief 列表查询：五张数据表（速度/打击力/碟簧/油压/温度）合并去重 + 数据来源标志
 *
 * 振动表不参与（板3 批次不对齐且不回放）。总数与当前页都基于按时间去重后的结果；
 * 来源标志：速度表按"滑块速度1/滑块速度3 列是否非空"细分板1 与 PLC，
 * 打击力表 → 板卡2，碟簧/油压/温度表 → PLC。
 */
void database::queryList(const QString &startTime, const QString &endTime,
                         int page, int pageSize)
{
    ListResult result;
    if (!ensureConnected()) {
        emit listReady(result);
        return;
    }

    // 1. 总条数（UNION 去重；占位符各自独立命名，避免 ODBC 重复命名绑定问题）
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
                      "SELECT COUNT(*) FROM ("
                      "SELECT \"时间\" FROM \"滑块速度数据\" WHERE \"时间\" BETWEEN :s1 AND :e1"
                      " UNION SELECT \"时间\" FROM \"打击力数据\" WHERE \"时间\" BETWEEN :s2 AND :e2"
                      " UNION SELECT \"时间\" FROM \"碟簧位移数据\" WHERE \"时间\" BETWEEN :s3 AND :e3"
                      " UNION SELECT \"时间\" FROM \"油压数据\" WHERE \"时间\" BETWEEN :s4 AND :e4"
                      " UNION SELECT \"时间\" FROM \"螺母温度数据\" WHERE \"时间\" BETWEEN :s5 AND :e5"
                      ")"));
        for (int i = 1; i <= 5; ++i) {
            q.bindValue(QStringLiteral(":s%1").arg(i), startTime);
            q.bindValue(QStringLiteral(":e%1").arg(i), endTime);
        }
        if (!(q.exec() && q.next())) {
            emit databaseError(QStringLiteral("统计总数失败：") + q.lastError().text());
            emit listReady(result);
            return;
        }
        result.totalRecords = q.value(0).toInt();
    }

    // 2. 当前页（时间去重 + 来源标志）
    {
        QSqlQuery q(db);
        // 分页方言：达梦用 LIMIT/OFFSET，SQL Server 用 OFFSET/FETCH；
        // 整数直接内联（非用户输入，无注入风险）
        QString pageSql = QStringLiteral(
                              "SELECT \"时间\", MAX(b1), MAX(b2), MAX(plc) FROM ("
                              "SELECT \"时间\","
                              " CASE WHEN NVL(LENGTH(\"滑块速度1\"),0) > 0 THEN 1 ELSE 0 END AS b1,"
                              " 0 AS b2,"
                              " CASE WHEN NVL(LENGTH(\"滑块速度3\"),0) > 0 THEN 1 ELSE 0 END AS plc"
                              " FROM \"滑块速度数据\" WHERE \"时间\" BETWEEN :s1 AND :e1"
                              " UNION ALL SELECT \"时间\", 0, 1, 0 FROM \"打击力数据\" WHERE \"时间\" BETWEEN :s2 AND :e2"
                              " UNION ALL SELECT \"时间\", 0, 0, 1 FROM \"碟簧位移数据\" WHERE \"时间\" BETWEEN :s3 AND :e3"
                              " UNION ALL SELECT \"时间\", 0, 0, 1 FROM \"油压数据\" WHERE \"时间\" BETWEEN :s4 AND :e4"
                              " UNION ALL SELECT \"时间\", 0, 0, 1 FROM \"螺母温度数据\" WHERE \"时间\" BETWEEN :s5 AND :e5"
                              ") GROUP BY \"时间\" ORDER BY \"时间\" ");
        if (m_useDm)
            pageSql += QStringLiteral("LIMIT %1 OFFSET %2")
                           .arg(pageSize)
                           .arg((page - 1) * pageSize);
        else
            pageSql += QStringLiteral("OFFSET %1 ROWS FETCH NEXT %2 ROWS ONLY")
                           .arg((page - 1) * pageSize)
                           .arg(pageSize);
        q.prepare(pageSql);
        for (int i = 1; i <= 5; ++i) {
            q.bindValue(QStringLiteral(":s%1").arg(i), startTime);
            q.bindValue(QStringLiteral(":e%1").arg(i), endTime);
        }
        if (!q.exec()) {
            emit databaseError(QStringLiteral("分页查询失败：") + q.lastError().text());
            emit listReady(result);
            return;
        }
        while (q.next()) {
            result.timeRows << q.value(0).toString();
            QStringList src;
            if (q.value(1).toInt() > 0)
                src << QStringLiteral("板卡1");
            if (q.value(2).toInt() > 0)
                src << QStringLiteral("板卡2");
            if (q.value(3).toInt() > 0)
                src << QStringLiteral("PLC");
            result.sourceRows << (src.isEmpty()
                                      ? QStringLiteral("—")
                                      : src.join(QStringLiteral("+")));
        }
    }

    result.ok = true;
    emit listReady(result);
}

// ================= 报警阈值配置（超限报警判据，设置页编辑） =================

/**
 * @brief 读取报警阈值配置
 *
 * 表不存在则先建（静默，兜底）；表空则预置出厂默认值。
 * 返回行以默认值序列为骨架（保证类别/顺序稳定），数据库值按通道名覆盖，
 * 数据库中的未知通道追加在末尾。结果经 alarmConfigReady 回传 UI 线程。
 */
void database::loadAlarmConfig()
{
    QVector<AlarmThreshold> rows = defaultAlarmThresholds();

    if (ensureConnected()) {
        // 兜底建表（已存在则建表失败，静默跳过）
        QSqlQuery q(db);
        q.exec(QStringLiteral("CREATE TABLE \"报警阈值配置\" ("
                              "\"序号\" INTEGER, \"通道名\" VARCHAR(50), "
                              "\"上限\" VARCHAR(20), \"下限\" VARCHAR(20), \"启用\" VARCHAR(2))"));

        // 表空则预置默认值
        if (q.exec(QStringLiteral("SELECT COUNT(*) FROM \"报警阈值配置\"")) && q.next()
                && q.value(0).toInt() == 0)
            writeAlarmConfigRows(rows);   // 静默预置，不发 saved 信号

        QHash<QString, int> index;
        for (int i = 0; i < rows.size(); ++i)
            index.insert(rows[i].channel, i);

        QSqlQuery q2(db);
        if (q2.exec(QStringLiteral("SELECT \"通道名\",\"上限\",\"下限\",\"启用\" FROM \"报警阈值配置\" "
                                   "ORDER BY \"序号\""))) {
            while (q2.next()) {
                const QString ch = q2.value(0).toString();
                AlarmThreshold r;
                r.channel = ch;
                r.upper = parseStoredThreshold(q2.value(1).toString());
                r.lower = parseStoredThreshold(q2.value(2).toString());
                r.enabled = (q2.value(3).toString() == QStringLiteral("1"));
                const int at = index.value(ch, -1);
                if (at >= 0) {
                    r.category = rows[at].category;
                    rows[at] = r;
                } else {
                    rows << r;   // 数据库里多出的通道（手工插入等）追加展示
                }
            }
        } else {
            qDebug() << "读取报警阈值配置失败：" << q2.lastError().text();
        }
    }

    emit alarmConfigReady(rows);
}

/** 整体覆盖写入报警阈值配置（事务内先清后插），调用前须已确保连接 */
bool database::writeAlarmConfigRows(const QVector<AlarmThreshold> &rows)
{
    db.transaction();
    QSqlQuery q(db);
    bool ok = q.exec(QStringLiteral("DELETE FROM \"报警阈值配置\""));
    if (ok) {
        q.prepare(QStringLiteral("INSERT INTO \"报警阈值配置\" "
                                 "(\"序号\",\"通道名\",\"上限\",\"下限\",\"启用\") "
                                 "VALUES (?,?,?,?,?)"));
        for (int i = 0; i < rows.size(); ++i) {
            const AlarmThreshold &r = rows[i];
            q.addBindValue(i);
            q.addBindValue(r.channel);
            // "不检查"存空串（这样才能与阈值 0 区分开），数字原样入库（含 0 与负数）
            q.addBindValue(qIsNaN(r.upper) ? QString() : QString::number(r.upper));
            q.addBindValue(qIsNaN(r.lower) ? QString() : QString::number(r.lower));
            q.addBindValue(r.enabled ? QStringLiteral("1") : QStringLiteral("0"));
            ok = q.exec();
            if (!ok) {
                qDebug() << "保存报警阈值失败：" << q.lastError().text();
                break;
            }
        }
    } else {
        qDebug() << "清空报警阈值失败：" << q.lastError().text();
    }

    if (ok)
        db.commit();
    else
        db.rollback();
    return ok;
}

/** 整体覆盖保存报警阈值配置，完成经 alarmConfigSaved 回传 */
void database::saveAlarmConfig(const QVector<AlarmThreshold> &rows)
{
    if (!ensureConnected()) {
        emit alarmConfigSaved(false);
        return;
    }
    emit alarmConfigSaved(writeAlarmConfigRows(rows));
}
