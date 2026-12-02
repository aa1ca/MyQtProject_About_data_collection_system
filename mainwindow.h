#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include"device1.h"
#include <QLabel>
#include<QThread>
#include <QChartView>
#include <QLineSeries>
#include <QValueAxis>
#include <QDateTimeAxis>
#include <QVBoxLayout>
#include <QMutex>
#include <device2.h>
#include <device3.h>
#include "database.h"
#include "plcworker.h"

class LoginPage;
class QPushButton;
QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MonitorWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void initialstate();
    void on_device1connect_clicked();
    void statechange1();
    void statechangeok1();
    void statechange2();
    void statechangeok2();
    void statechange3();
    void statechangeok3();

    // ===== PLC（Modbus TCP，碟簧位移/油压）=====
    void statechange4();
    void statechangeok4();
    void drawPlc(qint64 timestampMs,
                 const QVector<float> &spring,
                 const QVector<float> &pressure,
                 const QVector<float> &speed,
                 const QVector<float> &dis,
                 const QVector<float> &temp);
    void on_pushButton_10_clicked();
    void on_pushButton_11_clicked();

    void on_sever1close_clicked();
    void initialchart();
    void drawdevice1(QVector<float> Values1,
                       QVector<float> Values2,
                       QVector<float> Values3,
                       QVector<float> Values4,
                       QVector<float> Values5,
                       QVector<float> Values6,
                       QVector<float> Values7,
                       QVector<float> Values8);
    void drawdevice2(QVector<float> Values1,
                     QVector<float> Values2,
                     QVector<float> Values3,
                     QVector<float> Values4,
                     QVector<float> Values5,
                     QVector<float> Values6,
                     QVector<float> Values7,
                     QVector<float> Values8);
    void on_pushButton_clicked();

    void on_pushButton_6_clicked();

    void on_pushsearch_clicked();

    void on_push_left_clicked();

    void on_push_right_clicked();

    void on_pushspeed_clicked();

    void on_Clicked(int row, int column, QString &timeStr);


    void on_pushButton_jump_clicked();

    // ===== 数据库异步查询回传（数据库线程 -> UI）=====
    void onStrikeReady(const StrikeReplay &replay);
    void onListReady(const ListResult &result);
    void requestListPage();   // 读取筛选时间并向数据库线程请求当前页

    // ===== 报警阈值设置（系统设置页，数据库线程读写配置表）=====
    void onAlarmConfigReady(const QVector<AlarmThreshold> &rows);
    void onAlarmConfigSaved(bool ok);
    void on_pushAlarmSave_clicked();

    // ===== 登录封面控制 =====
    void showToolbarChrome(bool visible);   // 显示/隐藏顶部工具栏与状态栏（登录前隐藏）


    void on_pushButton_2_clicked();
    void on_pushButton_14_clicked();

    // 系统设置页：开发板1~3 单独 启动/关闭 监听
    void on_pushButton_3_clicked();
    void on_pushButton_4_clicked();
    void on_pushButton_5_clicked();
    void on_pushButton_7_clicked();
    void on_pushButton_8_clicked();
    void on_pushButton_9_clicked();

private:
    // 从系统设置页读取第 board 块开发板（1~3）的 IP+端口，不合法则弹窗提示并返回 false
    bool readBoardAddress(int board, QString &ip, quint16 &port);
    // 启动/停止第 board 块开发板（1~3）的监听
    void startBoard(int board);
    void stopBoard(int board);
    // 运行状态变化后的界面统一刷新：工具栏"一键启动/断开连接"按实际运行状态推导
    //（单独启停与一键启停共用），采集运行期间禁用"数据库查询"入口（只在空闲时查询历史）
    void updateRunStateUi();
    // 数据库查询页统一配色（卡片布局在 mainwindow.ui 中，这里只管样式与表格列结构）
    void styleQueryPage();
    // 报警阈值设置：构建阈值表（类别/通道/上限/下限/启用）并触发首次加载
    void setupAlarmThresholdUI();
    // 往阈值表追加一行（上限/下限为行内 QLineEdit，启用为行内 QCheckBox）
    void addAlarmThresholdRow(const AlarmThreshold &row);
    // 从阈值表收集当前配置（供保存）
    QVector<AlarmThreshold> collectAlarmThresholds() const;

    bool m_boardRunning[3] = {false, false, false}; // 各开发板监听状态
    bool m_boardClient[3] = {false, false, false};  // 各开发板客户端是否接入（PLC 自判模式依据）
    bool m_plcRunning = false;                      // PLC 连接状态（轮询中）

    // 从系统设置页读取 PLC 的 IP+端口，不合法则弹窗提示并返回 false
    bool readPlcAddress(QString &ip, quint16 &port);
    // 启动/停止 PLC 连接（Modbus TCP 轮询）
    void startPlc();
    void stopPlc();
    // 三块板卡客户端连接状态变化后汇总通知 PLC（无任何板卡 → PLC 自判模式）
    void updatePlcBoardState();
    // 清空 PLC 相关曲线（碟簧/油压/温度图 + 速度/位移图的 PLC 后 2 路）
    void clearPlcCharts();

    MonitorWidget *m_monitor = nullptr; // 故障监测页组件（故障树+故障信息）

    LoginPage *m_loginPage = nullptr;   // 登录封面页（stackedWidget 第 4 页）

    Ui::MainWindow *ui;
    QLabel*m_status1,*m_status2,*m_status3,*m_status4,*m_status5;
    QLabel *m_dbStatusLabel = nullptr;   ///< 数据库健康状态（状态栏常驻，异常变红）
    device1  *m_device1;
    QThread  *m_device1thread;

    device2  *m_device2;
    QThread  *m_device2thread;

    device3  *m_device3;
    QThread  *m_device3thread;

    PlcWorker *m_plc;            ///< PLC 通信工作对象（Modbus TCP 主站）
    QThread   *m_plcthread;      ///< PLC 工作线程

    database *m_database;
    QThread *m_databasethread;

    /** 一张实时图表的完整组件集合，由 createChart() 统一创建 */
    struct ChartBundle {
        QChart *chart = nullptr;           ///< 图表对象
        QDateTimeAxis *axisX = nullptr;    ///< 时间轴
        QValueAxis *axisY = nullptr;       ///< 数值轴
        QChartView *view = nullptr;        ///< 图表视图
        QVector<QLineSeries *> series;     ///< 各通道曲线
        QWidget *container = nullptr;      ///< 图 + 自定义图例 的容器
        QVector<QPushButton *> legendButtons; ///< 自定义图例按钮（每通道一个，可换行）
    };

    /** 创建一张统一风格的实时图表（标题 / 曲线名 / 纵轴标题与量程） */
    ChartBundle createChart(const QString &title, const QStringList &names,
                            const QString &yTitle, double yMin, double yMax);

    ChartBundle m_charts[6];   ///< 实时图表：0速度 1位移 2打击力 3碟簧位移 4油压 5螺母温度

    qint64 m_globalTime=0;
    qint64 WINDOW_MS = 8000;
    const int TIME_STEP = 1;    // 每个点 1ms

    qint64 m_globalTime1=0;
    qint64 WINDOW_MS1 = 8000;
    const int TIME_STEP1 = 1;    // 每个点 1ms

    qint64 PLC_WINDOW_MS = 8000; ///< PLC 曲线滚动窗口宽度（ms）
    qint64 m_plcStartMs = 0;     ///< 本次 PLC 会话首个采样点时间戳（用于从左向右填充）
    qint64 m_lastBoard1DrawMs = 0; ///< 板1 最近一次绘图时刻（0=从未）；超 1s 未绘时速度/位移图横轴由 PLC 驱动

    int m_currentPage;    // 当前页
    int m_totalPages;     // 总页数
    int m_pageSize;       // 每页条数
    int m_totalRecords;   // 总记录数
};
#endif // MAINWINDOW_H
