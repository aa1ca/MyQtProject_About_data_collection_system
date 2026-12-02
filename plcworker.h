#ifndef PLCWORKER_H
#define PLCWORKER_H

#include <QObject>
#include <QVector>
#include <QByteArray>

class QTcpSocket;
class QTimer;

/**
 * @brief PLC 通信工作类：Modbus TCP 主站（客户端，运行于独立工作线程）
 *
 * 数据源为 PLC（碟簧位移 + 油压 + 螺母温度），与三块开发板的差异：
 *   - 开发板是 TCP 服务器，板子主动连上来；PLC 侧本软件是客户端，主动连 PLC（默认 502 端口）
 *   - 开发板 1kHz 连续推流；PLC 由本类按固定周期轮询读寄存器
 *
 * 采集窗口（何时轮询、何时缓存/入库、批次边界）有三类来源，按优先级共存：
 *   1. 板1 窗口（最高优先）：strikeStarted/finishStrikeCollection 开关窗口，
 *      followBatch 用板1 批次时间戳切批（四部分联合采集的既定主时钟逻辑）；
 *   2. 板2/板3 窗口：followStrike2/3Started/Finished 跟随其打击边界，
 *      批次时间戳 = 该板打击起始时间（板1 掉线但板2/3 还在发数据时 PLC 不失联）；
 *   3. 自判窗口（仅当没有任何板卡客户端连接时启用）：寄存器数值变化超过
 *      kSelfDeadband 判为打击开始，静止 kSelfIdleMs 判为结束，
 *      批次每 kSelfBatchMs 自切一批——PLC 完全独立采集就靠它。
 *
 * 协议实现（读寄存器，FC03/FC04）：
 *   - MBAP 头：事务号(2) + 协议标识(2)=0 + 长度(2) + 单元号(1)
 *   - 应答按事务号匹配，粘包/拆包用接收缓存处理（同 boardworker 思路）
 *   - 应答超时视为通信异常：断开并每 kReconnectIntervalMs 自动重连，直到手动停止
 *
 * 点表/功能码/量程与实际 PLC 不符时，改下面 kXxx 常量即可。
 */
class PlcWorker : public QObject
{
    Q_OBJECT
public:
    explicit PlcWorker(QObject *parent = nullptr);

    // ================= Modbus 点表配置（按实际 PLC 点表修改这里） =================
    static constexpr quint16 kFunctionCode = 3;      // 3=读保持寄存器(4xxxx) 4=读输入寄存器(3xxxx)
    static constexpr quint16 kStartAddress = 0;      // 起始寄存器地址（0 基）
    static constexpr int kSpringChannels   = 16;     // 碟簧位移路数（寄存器 0~15）
    static constexpr int kPressureChannels = 4;      // 油压路数（寄存器 16~19）
    static constexpr int kSpeedChannels    = 2;      // 滑块速度路数（寄存器 20~21，PLC 采）
    static constexpr int kDisChannels      = 2;      // 滑块位移路数（寄存器 22~23，PLC 采）
    static constexpr int kTempChannels     = 1;      // 螺母温度路数（寄存器 24）
    static constexpr int kQuantity = kSpringChannels + kPressureChannels + kSpeedChannels
                                   + kDisChannels + kTempChannels;  // 25
    static constexpr quint8  kUnitId       = 1;      // 从站号（多数 PLC 为 1，西门子常见 0 或 0xFF）
    static constexpr float   kValueScale   = 0.1f;   // 工程量换算：物理值 = 寄存器原始值(int16) × 该系数

    // ================= 通信节奏 =================
    static constexpr int kPollIntervalMs      = 50;    // 轮询周期（局域网内可到 ~20ms，最稳不建议低于该值）
    static constexpr int kResponseTimeoutMs   = 1000;  // 单次请求应答超时
    static constexpr int kReconnectIntervalMs = 3000;  // 断线自动重连间隔
    static constexpr int kBoardBatchSpanMs    = 8000;  // 板1 每批 8000 点@1kHz 的跨度(ms)，用于推算残余批次起始时间

    // ================= 自判窗口参数（无任何板卡客户端连接时） =================
    static constexpr float kSelfDeadband = 0.3f;   // 数值变化死区：超过视为打击活动（≈3 个原始码）
    static constexpr int   kSelfIdleMs   = 500;    // 连续静止该时长判打击结束（与板卡 500ms 静默判定一致）
    static constexpr int   kSelfBatchMs  = 8000;   // 自切批跨度：无板1 同步信号时每 8s 切一批

public slots:
    /** 连接 PLC 并开始轮询（工作线程中执行；断线自动重连） */
    void startClient(const QString &ip, quint16 port);

    /** 停止轮询并断开连接（不再自动重连） */
    void stopClient();

    /**
     * @brief 板1 打击开始：开板1 窗口并锚定批次起始时间
     *
     * 已有窗口打开（板2/3 或自判）时保留缓存续采，不丢数据；
     * 由开发板1（滑块速度/位移）的 strikeStarted 驱动（跨线程队列调用）。
     */
    void startStrikeCollection(qint64 startMs);

    /** 板1 打击结束：关板1 窗口；无其他窗口则冲刷残余入库并停止采集 */
    void finishStrikeCollection();

    /** 板1 每刷一批（满 8000 点）触发：PLC 用同一时间戳刷当前缓存，保证两表时间戳一致 */
    void followBatch(qint64 batchStartMs);

    /** 板2 打击开始/结束：跟随窗口（板1 不在但板2 在发数据时 PLC 不失联） */
    void followStrike2Started(qint64 startMs);
    void followStrike2Finished();

    /** 板3 打击开始/结束：跟随窗口（同板2） */
    void followStrike3Started(qint64 startMs);
    void followStrike3Finished();

    /**
     * @brief 三块板卡客户端连接状态汇总（MainWindow 维护，连接/断开时推送）
     *
     * anyConnected=false（无任何板卡客户端）→ 启用自判窗口，PLC 可完全独立采集；
     * true → 关闭自判（正在自判的残余先入库），板卡窗口不受影响。
     */
    void setBoardsConnected(bool anyConnected);

signals:
    /**
     * @brief 数据层连通：收到首个格式正确的 Modbus 应答
     *
     * 注意不是 TCP 连上就发——点表配错只回异常码时不算连通，
     * 界面状态灯以此为准（避免"绿灯但收不到数"的假象）。
     */
    void plcConnected();

    /** 连接状态：链路断开（之后会自动重连） */
    void plcDisconnected();

    /** 自判窗口打开（无板卡连接时自己判定的打击开始），UI 清 PLC 曲线用 */
    void selfStrikeStarted(qint64 startMs);

    /** 每次轮询成功且处于采集窗口内发射一次：timestampMs = 收到应答的墙钟时间(ms) */
    void plcData(qint64 timestampMs,
                 const QVector<float> &spring,    // 碟簧位移 1~16
                 const QVector<float> &pressure,  // 油压 1~4
                 const QVector<float> &speed,     // 滑块速度 1~2（PLC 采）
                 const QVector<float> &dis,       // 滑块位移 1~2（PLC 采）
                 const QVector<float> &temp);     // 螺母温度 1

    /** 入库数据：碟簧位移，channels[i] = 第 i 路的一批采样点（跟随板1 批次发射） */
    void sendSpringToDatabase(qint64 timestampMs,
                              const QVector<QVector<float>> &channels);
    /** 入库数据：油压（与碟簧位移同一批发射） */
    void sendPressureToDatabase(qint64 timestampMs,
                                const QVector<QVector<float>> &channels);
    /** 入库数据：螺母温度（与碟簧位移同一批发射，同一时间戳） */
    void sendTempToDatabase(qint64 timestampMs,
                            const QVector<QVector<float>> &channels);
    /** 入库数据：PLC 采的滑块速度 + 位移（各 2 路，与板1 采的合并成速度/位移表） */
    void sendSpeedDisToDatabase(qint64 timestampMs,
                                const QVector<QVector<float>> &speed,
                                const QVector<QVector<float>> &dis);

private slots:
    void onConnected();
    void onSocketDisconnected();   // 统一的"落到未连接态"处理：通知 + 排自动重连
    void onReadyRead();
    void poll();                   // 发一次读寄存器请求
    void onResponseTimeout();      // 应答超时：断开走重连
    void tryReconnect();

private:
    /** 立即断开 socket 并清状态；wasConnected 时补发 plcDisconnected */
    void closeSocket();

    /** 冲刷当前数据库批次：发射入库并清空缓存（不改变采集状态） */
    void flushDbBatch(qint64 batchStartMs);

    /** 任一采集窗口打开（板1/板2/板3/自判） */
    bool collecting() const { return m_winBoard1 || m_winBoard2 || m_winBoard3 || m_winSelf; }

    /** 按当前状态启停轮询定时器：已连接且（有窗口 或 自判模式）才轮询 */
    void updatePollTimer();

    /** 清空全部入库缓存 */
    void clearCaches();

    /** 板2/板3 跟随窗口的公共实现（board=2/3） */
    void openFollowWindow(int board, qint64 startMs);
    void closeFollowWindow(int board);

    QTcpSocket *m_pSocket = nullptr;        ///< 连接 PLC 的客户端 socket（父对象为本 worker）
    QTimer *m_pPollTimer = nullptr;         ///< 轮询定时器（连接建立后启动）
    QTimer *m_pTimeoutTimer = nullptr;      ///< 单次请求应答超时（单次触发）
    QTimer *m_pReconnectTimer = nullptr;    ///< 断线重连定时器（单次触发）
    QByteArray m_recvBuffer;                ///< 接收缓存（解决 TCP 粘包/拆包）
    QString m_ip;                           ///< PLC 地址
    quint16 m_port = 0;                     ///< PLC 端口（Modbus TCP 标准 502）
    bool m_running = false;                 ///< 用户是否要求连接（false 时不再自动重连）
    bool m_connected = false;               ///< socket 是否处于已连接状态
    bool m_dataSeen = false;                ///< 本次连接是否已收到格式正确的应答（状态灯依据）
    quint16 m_transactionId = 0;            ///< MBAP 事务号（递增，应答需匹配）
    bool m_awaitingResponse = false;        ///< 已发请求待应答（避免请求重叠）

    // ===== 采集窗口状态（仅本线程访问） =====
    bool m_winBoard1 = false;               ///< 板1 打击窗口
    bool m_winBoard2 = false;               ///< 板2 打击窗口
    bool m_winBoard3 = false;               ///< 板3 打击窗口
    bool m_winSelf = false;                 ///< 自判打击窗口（仅无板卡连接时）
    bool m_selfMode = true;                 ///< 自判模式（无任何板卡客户端连接）

    // ===== 入库缓存 =====
    QVector<QVector<float>> m_springCache;   ///< 碟簧位移（外层=路、内层=采样点）
    QVector<QVector<float>> m_pressureCache; ///< 油压
    QVector<QVector<float>> m_speedCache;    ///< PLC 采的滑块速度
    QVector<QVector<float>> m_disCache;      ///< PLC 采的滑块位移
    QVector<QVector<float>> m_tempCache;     ///< 螺母温度
    qint64 m_currentBatchTs = 0;           ///< 当前入库批次的起始时间(ms)，作为该行[时间]列

    // ===== 自判活动检测 =====
    QVector<float> m_prevSpring, m_prevPressure, m_prevSpeed, m_prevDis;  ///< 上一拍数值（判变化）
    bool m_hasPrev = false;                ///< 重连后首拍只建基准不判活动
    qint64 m_lastActiveMs = 0;             ///< 最近一次数值变化时刻（判静止）
};

#endif // PLCWORKER_H
