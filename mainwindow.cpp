#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "monitor.h"
#include "logindialog.h"

#include <QDateTime>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
#include <QHostAddress>
#include <QAbstractAxis>
#include <QPushButton>
#include <QGridLayout>
#include <QLineEdit>
#include <QCheckBox>
#include <QTimer>
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    ui->stackedWidget->setCurrentIndex(0);

    // ===== 登录封面：主窗口打开即显示登录页（第 4 页），隐藏功能入口 =====
    m_loginPage = new LoginPage(this);
    ui->loginPageLayout->setContentsMargins(0, 0, 0, 0);   // 渐变背景铺满整个窗口
    ui->loginPageLayout->addWidget(m_loginPage);
    connect(m_loginPage, &LoginPage::loginSucceeded, this, [this](bool isGuest) {
        Q_UNUSED(isGuest);
        showToolbarChrome(true);              // 恢复工具栏与状态栏
        ui->stackedWidget->setCurrentIndex(0); // 进入实时显示页
    });
    showToolbarChrome(false);
    statusBar()->hide();
    ui->stackedWidget->setCurrentIndex(4);

    // 故障监测页：独立 Monitor 组件（故障树 + 故障信息，可拖动分割条调整比例）
    m_monitor = new MonitorWidget(this);
    ui->gridLayout_5->addWidget(m_monitor);

    initialstate();
    initialchart();
    ui->sever1close->setDisabled(true);

    // 窗口标题与顶部导航按钮统一风格
    setWindowTitle(QStringLiteral("螺旋压力机数据采集与监测系统"));
    const QString navBtnStyle = QStringLiteral(
        "QPushButton{background:#ffffff;color:#1f2329;border:1px solid #d7dbe2;"
        "border-radius:6px;padding:5px 14px;}"
        "QPushButton:hover{border-color:#2a78d6;color:#2a78d6;}"
        "QPushButton:pressed{background:#eef4fb;}"
        "QPushButton:disabled{color:#b0b6c0;background:#f0f1f3;border-color:#e3e6eb;}");
    for (QPushButton *b : {ui->pushButton_14, ui->device1connect, ui->sever1close,
                           ui->pushButton_6, ui->pushButton, ui->pushButton_2})
        b->setStyleSheet(navBtnStyle);

    // 数据库查询页：卡片式布局 + 统一配色
    styleQueryPage();

    m_device1 = new device1();
    m_device1thread=new QThread(this);
    m_device1->moveToThread(m_device1thread);
    m_device1thread->start();

    m_device2 = new device2();
    m_device2thread=new QThread(this);
    m_device2->moveToThread(m_device2thread);
    m_device2thread->start();

    m_device3 = new device3();
    m_device3thread=new QThread(this);
    m_device3->moveToThread(m_device3thread);
    m_device3thread->start();

    m_plc = new PlcWorker();
    m_plcthread = new QThread(this);
    m_plc->moveToThread(m_plcthread);
    m_plcthread->start();

    m_database =new database();
    m_databasethread =new QThread(this);
    m_database->moveToThread(m_databasethread);
    m_databasethread->start();

    // connect(m_device1thread, &QThread::started,m_device1, &device1::initDevice);
    // connect(m_device2thread, &QThread::started,m_device2, &device2::initDevice);
    // connect(m_device3thread, &QThread::started,m_device3, &device3::initDevice);

    connect(m_device1,&device1::device1connect,this,&MainWindow::statechangeok1);
    connect(m_device1,&device1::device1disconnect,this,&MainWindow::statechange1);

    connect(m_device2,&device2::device2connect,this,&MainWindow::statechangeok2);
    connect(m_device2,&device2::device2disconnect,this,&MainWindow::statechange2);

    connect(m_device3,&device3::device3connect,this,&MainWindow::statechangeok3);
    connect(m_device3,&device3::device3disconnect,this,&MainWindow::statechange3);

    // PLC（Modbus TCP）：连接状态 -> 状态栏图标；轮询数据 -> 碟簧位移/油压图表
    connect(m_plc, &PlcWorker::plcConnected, this, &MainWindow::statechangeok4);
    connect(m_plc, &PlcWorker::plcDisconnected, this, &MainWindow::statechange4);
    // 数据层连通（收到有效应答）后从左侧重新开始绘制，不继承上一次会话的波形
    connect(m_plc, &PlcWorker::plcConnected, this, [this] { clearPlcCharts(); });
    connect(m_plc, &PlcWorker::plcData, this, &MainWindow::drawPlc);

    // PLC 数据按打击切行：跟随开发板1（滑块速度/位移）的打击边界采集入库，
    // [时间]列用同一打击起始时间，与速度/位移/打击力表对齐，回放时一并调出
    connect(m_device1, &BoardWorker::strikeStarted, m_plc, &PlcWorker::startStrikeCollection);
    connect(m_device1, &BoardWorker::strikeFinished, m_plc, &PlcWorker::finishStrikeCollection);
    // PLC 批次边界跟随板1 满 8000 点刷库：用板1 同一时间戳，消除 8.00s vs 8.03s 漂移
    connect(m_device1, &device1::sendDataToDatabase, m_plc, &PlcWorker::followBatch);
    // 板2/板3 打击窗口：板1 掉线但板2/3 仍在发数据时，PLC 跟随其打击边界继续采集
    connect(m_device2, &BoardWorker::strikeStarted, m_plc, &PlcWorker::followStrike2Started);
    connect(m_device2, &BoardWorker::strikeFinished, m_plc, &PlcWorker::followStrike2Finished);
    connect(m_device3, &BoardWorker::strikeStarted, m_plc, &PlcWorker::followStrike3Started);
    connect(m_device3, &BoardWorker::strikeFinished, m_plc, &PlcWorker::followStrike3Finished);
    // PLC 自判打击开始（无任何板卡客户端连接时）：清 PLC 曲线、从头绘制
    connect(m_plc, &PlcWorker::selfStrikeStarted, this, [this](qint64) { clearPlcCharts(); });

    // 同一工作线程发出的开始/数据/结束信号按顺序进入UI队列。
    // 仅下一击开始时清屏；结束后保留全部波形供查看。
    connect(m_device1, &BoardWorker::strikeStarted, this, [this](qint64 startTimeMs) {
        // 速度图、位移图全部曲线清空（各 4 路：板1 2 + PLC 2）
        for (int c = 0; c <= 1; ++c)
            for (auto *s : m_charts[c].series)
                s->clear();
        m_globalTime = startTimeMs;
        // PLC 图也随打击开始清空、从头填充（PLC 只在打击窗口内绘图）
        clearPlcCharts();
    });
    connect(m_device2, &BoardWorker::strikeStarted, this, [this](qint64 startTimeMs) {
        for (auto *series : {m_charts[2].series[0], m_charts[2].series[1], m_charts[2].series[2], m_charts[2].series[3]})
            series->clear();
        m_globalTime1 = startTimeMs;
        clearPlcCharts();   // PLC 跟随板2 窗口，同步清空从头填充
    });
    // 板3 打击开始：板3 无实时图，仅清 PLC 曲线（PLC 跟随板3 窗口时从头填充）
    connect(m_device3, &BoardWorker::strikeStarted, this, [this](qint64) { clearPlcCharts(); });

    connect(m_device1,&device1::senddata,this,[=](QVector<float> Values1,
                                                     QVector<float> Values2,
                                                     QVector<float> Values3,
                                                     QVector<float> Values4,
                                                     QVector<float> Values5,
                                                     QVector<float> Values6,
                                                     QVector<float> Values7,
                                                     QVector<float> Values8){
        //绘制曲线
        drawdevice1(Values1,Values2,Values3,Values4,Values5,Values6,Values7,Values8);
    });

    connect(m_device2,&device2::senddata,this,[=](QVector<float> Values1,
                                                     QVector<float> Values2,
                                                     QVector<float> Values3,
                                                     QVector<float> Values4,
                                                     QVector<float> Values5,
                                                     QVector<float> Values6,
                                                     QVector<float> Values7,
                                                     QVector<float> Values8){
        //绘制曲线
        drawdevice2(Values1,Values2,Values3,Values4,Values5,Values6,Values7,Values8);
    });

    // 数据库线程启动时，初始化数据库
    connect(m_databasethread, &QThread::started, m_database, &database::initDatabaseThread);

    connect(m_device1, &device1::sendDataToDatabase,m_database, &database::saveDataToDatabase_value1);
    connect(m_device1, &device1::sendDataToDatabase_dis,m_database, &database::saveDataToDatabase_dis);

    // 板2（打击力）批次跟随板1：板1 每满 8000 点刷库时，板2 用同一时间戳刷库对齐
    connect(m_device1, &device1::sendDataToDatabase, m_device2, &BoardWorker::followBatchFlush);

    connect(m_device2, &device2::sendDataToDatabase,m_database, &database::device2saveDataToDatabase);

    connect(m_device3, &device3::sendDataToDatabase,m_database, &database::device3saveDataToDatabase);

    connect(m_plc, &PlcWorker::sendSpringToDatabase, m_database, &database::saveSpringToDatabase);
    connect(m_plc, &PlcWorker::sendPressureToDatabase, m_database, &database::savePressureToDatabase);
    connect(m_plc, &PlcWorker::sendSpeedDisToDatabase, m_database, &database::saveSpeedDisToDatabase);
    connect(m_plc, &PlcWorker::sendTempToDatabase, m_database, &database::saveTempToDatabase);

    // 数据库查询结果回传（数据库线程 -> UI 线程，队列连接）
    connect(m_database, &database::strikeReady, this, &MainWindow::onStrikeReady);
    connect(m_database, &database::listReady, this, &MainWindow::onListReady);
    connect(m_database, &database::alarmConfigReady, this, &MainWindow::onAlarmConfigReady);
    connect(m_database, &database::alarmConfigSaved, this, &MainWindow::onAlarmConfigSaved);
    // 报警阈值设置：构建阈值表（先预填默认值，异步加载配置表后覆盖）并发起首次加载。
    // 必须在 m_database 创建、线程启动之后排队（队列调用排在 initDatabaseThread 之后执行）
    setupAlarmThresholdUI();
    QMetaObject::invokeMethod(m_database, "loadAlarmConfig", Qt::QueuedConnection);
    connect(m_database, &database::databaseError, this, [this](const QString &message) {
        ui->pushsearch->setEnabled(true);
        ui->pushspeed->setEnabled(true);
        ui->pushspeed->setText(QStringLiteral("绘制曲线"));
        QMessageBox::warning(this, QStringLiteral("数据库错误"), message);
    });
    // 数据库健康状态：仅状态翻转时提醒（异常弹一次窗），状态栏常驻显示。
    // 后台入库的连接/写入失败不再逐批弹 databaseError，这里不会被打爆。
    connect(m_database, &database::databaseHealthChanged, this,
            [this](bool healthy, const QString &message) {
        if (healthy) {
            m_dbStatusLabel->setText(QStringLiteral("  数据库：正常  "));
            m_dbStatusLabel->setStyleSheet(QStringLiteral("color:#1baf7a;font-weight:600;"));
        } else {
            m_dbStatusLabel->setText(QStringLiteral("  数据库：异常（数据未入库）  "));
            m_dbStatusLabel->setStyleSheet(QStringLiteral("color:#e74c3c;font-weight:600;"));
            QMessageBox::warning(this, QStringLiteral("数据库异常"), message);
        }
    });

    connect(m_databasethread,&QThread::finished,m_database,&database::deleteLater);
    // 线程退出自动释放对象
    connect(m_device1thread, &QThread::finished,m_device1, &device1::deleteLater);
    connect(m_device2thread, &QThread::finished,m_device2, &device2::deleteLater);
    connect(m_device3thread, &QThread::finished,m_device3, &device3::deleteLater);
    connect(m_plcthread, &QThread::finished, m_plc, &PlcWorker::deleteLater);
}

MainWindow::~MainWindow()
{
    // 安全退出线程
    m_device1thread->quit();
    m_device1thread->wait();

    m_device2thread->quit();
    m_device2thread->wait();

    m_device3thread->quit();
    m_device3thread->wait();

    m_plcthread->quit();
    m_plcthread->wait();

    m_databasethread->quit();
    m_databasethread->wait();
    delete ui;
}

void MainWindow::initialstate()
{
    // 状态栏：5 个设备连接状态图标（1~3 开发板、4 PLC、5 预留，未连上保持红色）
    m_status1=new QLabel(this);
    m_status1->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态1："));
    ui->statusbar->addWidget(m_status1);
    ui->statusbar->addWidget(new QLabel("      "));

    m_status2=new QLabel(this);
    m_status2->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态2："));
    ui->statusbar->addWidget(m_status2);
    ui->statusbar->addWidget(new QLabel("      "));

    m_status3=new QLabel(this);
    m_status3->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态3："));
    ui->statusbar->addWidget(m_status3);
    ui->statusbar->addWidget(new QLabel("      "));

    m_status4=new QLabel(this);
    m_status4->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("PLC："));
    ui->statusbar->addWidget(m_status4);
    ui->statusbar->addWidget(new QLabel("      "));

    m_status5=new QLabel(this);
    m_status5->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态5："));
    ui->statusbar->addWidget(m_status5);
    ui->statusbar->addWidget(new QLabel("      "));

    // 数据库健康状态（常驻右下角）：连接/写入异常变红、恢复变绿，替代逐批弹窗
    m_dbStatusLabel = new QLabel(QStringLiteral("  数据库：正常  "), this);
    m_dbStatusLabel->setStyleSheet(QStringLiteral("color:#1baf7a;font-weight:600;"));
    ui->statusbar->addPermanentWidget(m_dbStatusLabel);
}

void MainWindow::on_device1connect_clicked()
{
    // 从系统设置页读取三块开发板 + PLC 的地址，全部合法才统一启动（任一不合法则都不启动）
    for (int board = 1; board <= 3; ++board) {
        QString ip;
        quint16 port;
        if (!readBoardAddress(board, ip, port))
            return; // 参数不合法，全部不启动
    }
    QString plcIp; quint16 plcPort;
    if (!readPlcAddress(plcIp, plcPort))
        return;

    QString ip; quint16 port;
    readBoardAddress(1, ip, port); m_device1->setListenAddress(ip, port);
    readBoardAddress(2, ip, port); m_device2->setListenAddress(ip, port);
    readBoardAddress(3, ip, port); m_device3->setListenAddress(ip, port);

    // 跨线程调用启动三块开发板（监听）+ PLC（Modbus TCP 主站连接）
    QMetaObject::invokeMethod(m_device1, "initDevice", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_device2, "initDevice", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_device3, "initDevice", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_plc, "startClient", Qt::QueuedConnection,
                              Q_ARG(QString, plcIp), Q_ARG(quint16, plcPort));
    m_plcRunning = true;
    m_boardRunning[0] = m_boardRunning[1] = m_boardRunning[2] = true;
    updateRunStateUi();

    // 同步设置页每行的按钮状态（3 块开发板 + PLC）
    ui->pushButton_3->setDisabled(true);
    ui->pushButton_4->setDisabled(true);
    ui->pushButton_5->setDisabled(true);
    ui->pushButton_7->setDisabled(false);
    ui->pushButton_8->setDisabled(false);
    ui->pushButton_9->setDisabled(false);
    ui->pushButton_10->setDisabled(true);
    ui->pushButton_11->setDisabled(false);
}

// 从系统设置页读取第 board 块开发板（1~3）的 IP 和端口
bool MainWindow::readBoardAddress(int board, QString &ip, quint16 &port)
{
    QLineEdit *ipEdit = nullptr;
    QLineEdit *portEdit = nullptr;
    if (board == 1) {
        ipEdit = ui->ipLineEdit_1;   portEdit = ui->lineEdit;
    } else if (board == 2) {
        ipEdit = ui->ipLineEdit_2;   portEdit = ui->lineEdit_2;
    } else if (board == 3) {
        ipEdit = ui->ipLineEdit_3;   portEdit = ui->lineEdit_3;
    } else {
        return false; // 预留的开发板4/5暂未接入
    }

    ip = ipEdit->text().trimmed();
    bool portOk = false;
    const int portVal = portEdit->text().trimmed().toInt(&portOk);

    if (ip.isEmpty() || QHostAddress(ip).isNull() || !portOk
            || portVal < 1 || portVal > 65535) {
        QMessageBox::warning(this, "参数错误",
                             QString("开发板%1 的 IP 或端口不合法！\n"
                                     "IP 示例：192.168.1.182，端口范围：1~65535")
                                 .arg(board));
        return false;
    }
    port = static_cast<quint16>(portVal);
    return true;
}

// 启动第 board 块开发板（1~3）的监听
void MainWindow::startBoard(int board)
{
    QString ip;
    quint16 port;
    if (!readBoardAddress(board, ip, port))
        return;

    m_boardRunning[board - 1] = true;
    updateRunStateUi();
    if (board == 1) {
        m_device1->setListenAddress(ip, port);
        QMetaObject::invokeMethod(m_device1, "initDevice", Qt::QueuedConnection);
        ui->pushButton_3->setDisabled(true);
        ui->pushButton_7->setDisabled(false);
    } else if (board == 2) {
        m_device2->setListenAddress(ip, port);
        QMetaObject::invokeMethod(m_device2, "initDevice", Qt::QueuedConnection);
        ui->pushButton_4->setDisabled(true);
        ui->pushButton_8->setDisabled(false);
    } else if (board == 3) {
        m_device3->setListenAddress(ip, port);
        QMetaObject::invokeMethod(m_device3, "initDevice", Qt::QueuedConnection);
        ui->pushButton_5->setDisabled(true);
        ui->pushButton_9->setDisabled(false);
    }
}

// 停止第 board 块开发板（1~3）的监听
void MainWindow::stopBoard(int board)
{
    m_boardRunning[board - 1] = false;
    updateRunStateUi();

    if (board == 1) {
        QMetaObject::invokeMethod(m_device1, "stopServer", Qt::QueuedConnection);
        ui->pushButton_3->setDisabled(false);
        ui->pushButton_7->setDisabled(true);
    } else if (board == 2) {
        QMetaObject::invokeMethod(m_device2, "stopServer", Qt::QueuedConnection);
        ui->pushButton_4->setDisabled(false);
        ui->pushButton_8->setDisabled(true);
    } else if (board == 3) {
        QMetaObject::invokeMethod(m_device3, "stopServer", Qt::QueuedConnection);
        ui->pushButton_5->setDisabled(false);
        ui->pushButton_9->setDisabled(true);
    }
}

void MainWindow::on_pushButton_3_clicked() { startBoard(1); }
void MainWindow::on_pushButton_4_clicked() { startBoard(2); }
void MainWindow::on_pushButton_5_clicked() { startBoard(3); }
void MainWindow::on_pushButton_7_clicked() { stopBoard(1); }
void MainWindow::on_pushButton_8_clicked() { stopBoard(2); }
void MainWindow::on_pushButton_9_clicked() { stopBoard(3); }
void MainWindow::on_pushButton_10_clicked() { startPlc(); }
void MainWindow::on_pushButton_11_clicked() { stopPlc(); }

// ===== PLC（Modbus TCP）：读碟簧位移/油压 =====

// 从系统设置页读取 PLC 的 IP 和端口
bool MainWindow::readPlcAddress(QString &ip, quint16 &port)
{
    ip = ui->ipLineEdit_4->text().trimmed();
    bool portOk = false;
    const int portVal = ui->lineEdit_4->text().trimmed().toInt(&portOk);

    if (ip.isEmpty() || QHostAddress(ip).isNull() || !portOk
            || portVal < 1 || portVal > 65535) {
        QMessageBox::warning(this, "参数错误",
                             "PLC 的 IP 或端口不合法！\n"
                             "IP 示例：192.168.1.120，Modbus TCP 端口通常为 502");
        return false;
    }
    port = static_cast<quint16>(portVal);
    return true;
}

// 启动 PLC 连接：Modbus TCP 主站主动连 PLC，断线自动重连
void MainWindow::startPlc()
{
    QString ip;
    quint16 port;
    if (!readPlcAddress(ip, port))
        return;

    m_plcRunning = true;
    updateRunStateUi();
    QMetaObject::invokeMethod(m_plc, "startClient", Qt::QueuedConnection,
                              Q_ARG(QString, ip), Q_ARG(quint16, port));
    ui->pushButton_10->setDisabled(true);
    ui->pushButton_11->setDisabled(false);
}

// 停止 PLC 连接（停止轮询、断开链路、不再自动重连）
void MainWindow::stopPlc()
{
    m_plcRunning = false;
    updateRunStateUi();
    QMetaObject::invokeMethod(m_plc, "stopClient", Qt::QueuedConnection);
    ui->pushButton_10->setDisabled(false);
    ui->pushButton_11->setDisabled(true);
}

// 三块板卡客户端连接状态汇总 → 通知 PLC（无任何板卡客户端时 PLC 进入自判模式独立采集）
void MainWindow::updatePlcBoardState()
{
    const bool any = m_boardClient[0] || m_boardClient[1] || m_boardClient[2];
    QMetaObject::invokeMethod(m_plc, "setBoardsConnected", Qt::QueuedConnection,
                              Q_ARG(bool, any));
}

// 清空 PLC 相关曲线：碟簧/油压/温度三张图 + 速度/位移图的 PLC 后 2 路
void MainWindow::clearPlcCharts()
{
    m_plcStartMs = 0;
    for (int c = 3; c <= 5; ++c)
        for (auto *s : m_charts[c].series)
            s->clear();
    for (int i = 2; i <= 3; ++i) {
        m_charts[0].series[i]->clear();
        m_charts[1].series[i]->clear();
    }
}

// 运行状态变化后的界面统一刷新（单独启停、一键启停都走这里）：
//   一键启动：三块板+PLC 全部在运行 → 无可再启动；断开连接：全部已停止 → 无可断开
//   采集运行期间禁用"数据库查询"入口，全部停止后恢复
void MainWindow::updateRunStateUi()
{
    const bool anyRunning = m_boardRunning[0] || m_boardRunning[1] || m_boardRunning[2]
                         || m_plcRunning;
    const bool allRunning = m_boardRunning[0] && m_boardRunning[1] && m_boardRunning[2]
                         && m_plcRunning;

    ui->device1connect->setDisabled(allRunning);
    ui->sever1close->setDisabled(!anyRunning);

    ui->pushButton->setDisabled(anyRunning);

    // 若正停留在查询页，切回实时显示页
    if (anyRunning && ui->stackedWidget->currentIndex() == 1) {
        ui->stackedWidget->setCurrentIndex(0);
    }
}

void MainWindow::statechange1()
{
    m_status1->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->stateLabel_1->setPixmap(QPixmap(":/icons/biduicuowutishi.png"));
    m_boardClient[0] = false;
    updatePlcBoardState();
}

void MainWindow::statechangeok1()
{
    m_status1->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
    ui->stateLabel_1->setPixmap(QPixmap(":/icons/duide.png"));
    m_boardClient[0] = true;
    updatePlcBoardState();
}

void MainWindow::statechange2()
{
    m_status2->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->stateLabel_2->setPixmap(QPixmap(":/icons/biduicuowutishi.png"));
    m_boardClient[1] = false;
    updatePlcBoardState();
}

void MainWindow::statechangeok2()
{
    m_status2->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
    ui->stateLabel_2->setPixmap(QPixmap(":/icons/duide.png"));
    m_boardClient[1] = true;
    updatePlcBoardState();
}

void MainWindow::statechange3()
{
    m_status3->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->stateLabel_3->setPixmap(QPixmap(":/icons/biduicuowutishi.png"));
    m_boardClient[2] = false;
    updatePlcBoardState();
}

void MainWindow::statechangeok3()
{
    m_status3->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
    ui->stateLabel_3->setPixmap(QPixmap(":/icons/duide.png"));
    m_boardClient[2] = true;
    updatePlcBoardState();
}

// PLC 连接状态：状态栏图标（设置页 PLC 行无状态点，仅状态栏显示）
void MainWindow::statechange4()
{
    m_status4->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
}

void MainWindow::statechangeok4()
{
    m_status4->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
}


void MainWindow::on_sever1close_clicked()
{
    // 停掉全部（各行幂等）；按钮状态由 updateRunStateUi 统一刷新
    stopBoard(1);
    stopBoard(2);
    stopBoard(3);
    stopPlc();
}

/** 统一的坐标轴外观：浅灰网格、深灰刻度文字（美化） */
static void styleAxis(QAbstractAxis *axis)
{
    axis->setGridLinePen(QPen(QColor("#e8eaee"), 1));
    axis->setLinePen(QPen(QColor("#c3c8d0"), 1));
    axis->setLabelsBrush(QColor("#52514e"));
    axis->setLabelsFont(QFont("Microsoft YaHei", 10));
    axis->setTitleBrush(QColor("#1f2329"));
    axis->setTitleFont(QFont("Microsoft YaHei", 10));
}

/** 生成一块纯色方块图标（自定义图例用） */
static QIcon colorSwatchIcon(const QColor &color)
{
    QPixmap pm(12, 12);
    pm.fill(color);
    return QIcon(pm);
}

/** 更新自定义图例按钮：彩色方块 + 名字颜色（隐藏时置灰） */
static void updateLegendButton(QPushButton *btn, const QColor &color)
{
    btn->setIcon(colorSwatchIcon(color));
    btn->setStyleSheet(QStringLiteral(
        "QPushButton{background:transparent;border:none;padding:2px 6px;color:%1;text-align:left;}")
        .arg(color.name()));
}

/**
 * @brief 创建一张统一风格的实时图表（曲线 + 双轴 + 图例 + 视图）
 *
 * 曲线使用已验证的分类色板（蓝/橙/青/黄），与软件整体配色一致；
 * 保持 OpenGL 加速（注意：OpenGL 模式下线宽固定 1px）。
 */
MainWindow::ChartBundle MainWindow::createChart(const QString &title,
                                                const QStringList &names,
                                                const QString &yTitle,
                                                double yMin, double yMax)
{
    // 16 色分类色板：前 4 色沿用原配色，后 12 色按色相均匀补充
    static const QColor kSeriesColors[16] = {
        QColor("#2a78d6"), QColor("#eb6834"), QColor("#1baf7a"), QColor("#eda100"),
        QColor("#9b59b6"), QColor("#e74c3c"), QColor("#17a2b8"), QColor("#8e6e53"),
        QColor("#5d6d7e"), QColor("#c0392b"), QColor("#148f77"), QColor("#b7950b"),
        QColor("#2980b9"), QColor("#8e44ad"), QColor("#27ae60"), QColor("#ca6f1e"),
    };

    ChartBundle bundle;
    bundle.chart = new QChart();
    bundle.chart->setTitle(title);
    bundle.chart->setTitleFont(QFont("Microsoft YaHei", 12, QFont::Bold));
    bundle.chart->setTitleBrush(QColor("#1f2329"));
    bundle.chart->setMargins(QMargins(2, 2, 2, 2));
    bundle.chart->setAnimationOptions(QChart::NoAnimation);

    for (int i = 0; i < names.size(); ++i) {
        auto *s = new QLineSeries();
        s->setName(names.at(i));
        s->setColor(kSeriesColors[i % 16]);
        s->setUseOpenGL(true);    // 1kHz 曲线性能需要 OpenGL
        s->setPointsVisible(false);
        bundle.series.append(s);
        bundle.chart->addSeries(s);
    }

    bundle.axisX = new QDateTimeAxis();
    bundle.axisX->setFormat("hh:mm:ss");
    bundle.axisX->setTitleText("时间");
    styleAxis(bundle.axisX);

    bundle.axisY = new QValueAxis();
    bundle.axisY->setLabelFormat("%.1f");
    bundle.axisY->setTitleText(yTitle);
    bundle.axisY->setRange(yMin, yMax);
    styleAxis(bundle.axisY);

    bundle.chart->addAxis(bundle.axisX, Qt::AlignBottom);
    bundle.chart->addAxis(bundle.axisY, Qt::AlignLeft);
    for (auto *s : bundle.series) {
        s->attachAxis(bundle.axisX);
        s->attachAxis(bundle.axisY);
    }

    bundle.chart->legend()->setVisible(false);   // 用自定义图例替代内置图例（支持换行）

    bundle.view = new QChartView(bundle.chart);
    bundle.view->setRenderHint(QPainter::Antialiasing);

    // 自定义图例：彩色方块 + 名字，点击切换显隐，每行最多 8 个
    auto *legend = new QWidget();
    auto *legendLayout = new QGridLayout(legend);
    legendLayout->setContentsMargins(4, 2, 4, 2);
    legendLayout->setSpacing(2);
    const int kPerRow = 8;
    for (int i = 0; i < names.size(); ++i) {
        const QColor color = kSeriesColors[i % 16];
        auto *btn = new QPushButton(names.at(i));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setIconSize(QSize(10, 10));
        updateLegendButton(btn, color);
        QLineSeries *series = bundle.series.at(i);
        QObject::connect(btn, &QPushButton::clicked, this, [btn, color, series]() {
            const bool visible = !series->isVisible();
            series->setVisible(visible);
            updateLegendButton(btn, visible ? color : QColor("#b8bdc4"));
        });
        legendLayout->addWidget(btn, i / kPerRow, i % kPerRow);
        bundle.legendButtons.append(btn);
    }

    // 容器：图在上、图例在下
    bundle.container = new QWidget();
    auto *boxLayout = new QVBoxLayout(bundle.container);
    boxLayout->setContentsMargins(0, 0, 0, 0);
    boxLayout->setSpacing(0);
    boxLayout->addWidget(bundle.view, 1);
    boxLayout->addWidget(legend);

    return bundle;
}

void MainWindow::initialchart()
{
    // 五张实时图表统一创建（0速度 1位移 2打击力 3碟簧位移 4油压）
    // 注意：纵轴标题与单位请按传感器实际标定核对
    m_charts[0] = createChart("滑块速度数据",
                              {"滑块速度1", "滑块速度2", "滑块速度3", "滑块速度4"},
                              "速度 (cm/s)", 0, 10);
    m_charts[1] = createChart("滑块位移数据",
                              {"滑块位移1", "滑块位移2", "滑块位移3", "滑块位移4"},
                              "位移 (cm)", 0, 10);
    m_charts[2] = createChart("打击力数据",
                              {"打击力1", "打击力2", "打击力3", "打击力4"},
                              "打击力 (kN)", 0, 10);

    // 碟簧位移 16 路：默认只显示前 4 路，其余点图例再显示（标记变灰但仍可点击）
    QStringList springNames;
    for (int i = 1; i <= PlcWorker::kSpringChannels; ++i)
        springNames << QStringLiteral("碟簧位移%1").arg(i);
    m_charts[3] = createChart("碟簧位移数据", springNames, "位移 (cm)", 0, 10);
    for (int i = 4; i < m_charts[3].series.size(); ++i) {
        m_charts[3].series[i]->setVisible(false);
        updateLegendButton(m_charts[3].legendButtons[i], QColor("#b8bdc4"));
    }

    m_charts[4] = createChart("油压数据",
                              {"油压1", "油压2", "油压3", "油压4"},
                              "油压 (MPa)", 0, 10);

    m_charts[5] = createChart("螺母温度数据",
                              {"螺母温度"},
                              "温度 (℃)", 0, 100);

    // 网格布局：2 列 3 行，六张图填满 2×3 网格
    auto *gridLayout = new QGridLayout(ui->page);
    gridLayout->setSpacing(4);
    gridLayout->setContentsMargins(4, 4, 4, 4);
    gridLayout->setColumnStretch(0, 1);
    gridLayout->setColumnStretch(1, 1);
    gridLayout->setRowStretch(0, 1);
    gridLayout->setRowStretch(1, 1);
    gridLayout->setRowStretch(2, 1);

    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHorizontalStretch(1);
    policy.setVerticalStretch(1);
    const int gridSlots[6][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}, {2, 0}, {2, 1}};
    for (int i = 0; i < 6; ++i) {
        m_charts[i].container->setSizePolicy(policy);
        gridLayout->addWidget(m_charts[i].container, gridSlots[i][0], gridSlots[i][1]);
    }
}

void MainWindow::drawdevice1(QVector<float> Values1,
                             QVector<float> Values2,
                             QVector<float> Values3,
                             QVector<float> Values4,
                             QVector<float> Values5,
                             QVector<float> Values6,
                             QVector<float> Values7,
                             QVector<float> Values8)
{
    Q_UNUSED(Values5);
    Q_UNUSED(Values6);
    Q_UNUSED(Values7);
    Q_UNUSED(Values8);
    if (Values1.isEmpty())
        return;

    // ========== 使用统一时间基准添加所有通道的数据 ==========
    // 板1 通道：1~2 速度、3~4 位移、5~8 保留
    const int batchCount = Values1.size();
    // 本批起点用真实墙钟时间（收到数据的时刻），避免"点数×1ms"随采样率偏差累积漂移
    const qint64 batchStart = QDateTime::currentMSecsSinceEpoch();
    m_lastBoard1DrawMs = batchStart;   // 标记板1 正在绘图（速度/位移图横轴归板1 管）

    qint64 currentTime = batchStart;
    for (float y : Values1) {
        m_charts[0].series[0]->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    currentTime = batchStart;
    for (float y : Values2) {
        m_charts[0].series[1]->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    currentTime = batchStart;
    for (float y : Values3) {
        m_charts[1].series[0]->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    currentTime = batchStart;
    for (float y : Values4) {
        m_charts[1].series[1]->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    // 本批画完，时间基推进到批末，作为下一批的起点
    m_globalTime = batchStart + batchCount * TIME_STEP;

    // 裁剪：只保留最近约一个窗口宽度的点（板1 的 2 路速度 + 2 路位移）
    const int cap = WINDOW_MS / TIME_STEP + 8;
    for (auto *s : {m_charts[0].series[0], m_charts[0].series[1],
                    m_charts[1].series[0], m_charts[1].series[1]}) {
        const int extra = s->count() - cap;
        if (extra > 0)
            s->removePoints(0, extra);
    }

    // 始终显示最近 8 秒：未满 8s 锚定起点、从左向右填充；满 8s 后滚动（最新点停在右端）
    auto points = m_charts[0].series[0]->points();
    if (!points.isEmpty()) {
        const qint64 start = points.first().x();
        const bool filling = (m_globalTime - start < WINDOW_MS);
        const qint64 axisMin = filling ? start : (m_globalTime - WINDOW_MS);
        const qint64 axisMax = filling ? (start + WINDOW_MS) : m_globalTime;
        m_charts[0].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(axisMin),
            QDateTime::fromMSecsSinceEpoch(axisMax));
        // 同步图表2（位移）的X轴范围
        if (m_charts[1].axisX) {
            m_charts[1].axisX->setRange(
                QDateTime::fromMSecsSinceEpoch(axisMin),
                QDateTime::fromMSecsSinceEpoch(axisMax));
        }
    }

    // 更新图表
    m_charts[0].chart->update();
    if (m_charts[1].chart) {
        m_charts[1].chart->update();
    }
}

void MainWindow::drawdevice2(QVector<float> Values1,
                             QVector<float> Values2,
                             QVector<float> Values3,
                             QVector<float> Values4,
                             QVector<float> Values5,
                             QVector<float> Values6,
                             QVector<float> Values7,
                             QVector<float> Values8)
{
    Q_UNUSED(Values5);
    Q_UNUSED(Values6);
    Q_UNUSED(Values7);
    Q_UNUSED(Values8);
    if (Values1.isEmpty())
        return;

    // ========== 使用统一时间基准添加所有通道的数据 ==========
    // 同一帧内 4 个通道同一瞬间采样：统一从批次起点开始，画完一次性推进时间基
    const int batchCount1 = Values1.size();
    // 本批起点用真实墙钟时间，与板1/PLC 图横轴统一，避免累加漂移
    const qint64 batchStart1 = QDateTime::currentMSecsSinceEpoch();

    qint64 currentTime = batchStart1;
    for (float y : Values1) {
        m_charts[2].series[0]->append(currentTime, y);
        currentTime += TIME_STEP1;
    }

    currentTime = batchStart1;
    for (float y : Values2) {
        m_charts[2].series[1]->append(currentTime, y);
        currentTime += TIME_STEP1;
    }

    currentTime = batchStart1;
    for (float y : Values3) {
        m_charts[2].series[2]->append(currentTime, y);
        currentTime += TIME_STEP1;
    }

    currentTime = batchStart1;
    for (float y : Values4) {
        m_charts[2].series[3]->append(currentTime, y);
        currentTime += TIME_STEP1;
    }

    // 本批画完，时间基推进到批末，作为下一批的起点
    m_globalTime1 = batchStart1 + batchCount1 * TIME_STEP1;

    // 裁剪：只保留最近约一个窗口宽度的点（显示数据与入库数据是两条独立路径，互不影响）
    const int cap1 = WINDOW_MS1 / TIME_STEP1 + 8;
    for (auto *s : {m_charts[2].series[0], m_charts[2].series[1],
                    m_charts[2].series[2], m_charts[2].series[3]}) {
        const int extra = s->count() - cap1;
        if (extra > 0)
            s->removePoints(0, extra);
    }

    // 始终显示最近 8 秒：未满 8s 锚定起点、从左向右填充；满 8s 后滚动（最新点停在右端）
    auto points = m_charts[2].series[0]->points();
    if (!points.isEmpty()) {
        const qint64 start = points.first().x();
        const bool filling = (m_globalTime1 - start < WINDOW_MS1);
        const qint64 axisMin = filling ? start : (m_globalTime1 - WINDOW_MS1);
        const qint64 axisMax = filling ? (start + WINDOW_MS1) : m_globalTime1;
        m_charts[2].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(axisMin),
            QDateTime::fromMSecsSinceEpoch(axisMax));
    }
    // 更新图表
    m_charts[2].chart->update();
}

/**
 * @brief PLC 轮询数据绘制：图表3 碟簧位移 / 图表4 油压
 *
 * 横轴逻辑与开发板一致：以本次会话首个采样点为起点，从左向右填充；
 * 未满 PLC_WINDOW_MS 时横轴固定为 [起点, 起点+窗口]，满窗口后切换为
 * 滚动窗口（最新点停在右端，旧点向左滚出）。每通道按点数裁剪，防止
 * 长时间运行曲线无限增长。
 */
void MainWindow::drawPlc(qint64 timestampMs,
                         const QVector<float> &spring,
                         const QVector<float> &pressure,
                         const QVector<float> &speed,
                         const QVector<float> &dis,
                         const QVector<float> &temp)
{
    if (spring.size() != PlcWorker::kSpringChannels
            || pressure.size() != PlcWorker::kPressureChannels
            || speed.size() != PlcWorker::kSpeedChannels
            || dis.size() != PlcWorker::kDisChannels
            || temp.size() != PlcWorker::kTempChannels)
        return;

    // 首次采样点作为本次会话的起点（重连后由 plcConnected 重置为 0）
    if (m_plcStartMs == 0)
        m_plcStartMs = timestampMs;

    // 碟簧位移 → 图3；油压 → 图4
    for (int i = 0; i < spring.size(); ++i)
        m_charts[3].series[i]->append(timestampMs, spring[i]);
    for (int i = 0; i < pressure.size(); ++i)
        m_charts[4].series[i]->append(timestampMs, pressure[i]);

    // PLC 采的速度 → 速度图后 2 路；位移 → 位移图后 2 路；温度 → 图5
    for (int i = 0; i < speed.size(); ++i)
        m_charts[0].series[2 + i]->append(timestampMs, speed[i]);
    for (int i = 0; i < dis.size(); ++i)
        m_charts[1].series[2 + i]->append(timestampMs, dis[i]);
    for (int i = 0; i < temp.size(); ++i)
        m_charts[5].series[i]->append(timestampMs, temp[i]);

    // 裁剪 PLC 相关曲线（20Hz）：碟簧/油压/温度图 + 速度/位移图的后 2 路
    const int cap = int(PLC_WINDOW_MS / PlcWorker::kPollIntervalMs) + 8;
    for (int c = 3; c <= 5; ++c) {
        for (auto *s : m_charts[c].series) {
            const int extra = s->count() - cap;
            if (extra > 0)
                s->removePoints(0, extra);
        }
    }
    for (int i = 2; i <= 3; ++i) {
        for (auto *s : {m_charts[0].series[i], m_charts[1].series[i]}) {
            const int extra = s->count() - cap;
            if (extra > 0)
                s->removePoints(0, extra);
        }
    }

    // 碟簧/油压/温度图横轴跟随 PLC 时间
    const qint64 axisMin = (timestampMs - m_plcStartMs < PLC_WINDOW_MS)
            ? m_plcStartMs
            : timestampMs - PLC_WINDOW_MS;
    const qint64 axisMax = (timestampMs - m_plcStartMs < PLC_WINDOW_MS)
            ? m_plcStartMs + PLC_WINDOW_MS
            : timestampMs;
    for (int c = 3; c <= 5; ++c) {
        m_charts[c].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(axisMin),
            QDateTime::fromMSecsSinceEpoch(axisMax));
        m_charts[c].chart->update();
    }

    // 速度/位移图横轴：板1 在绘图时由 drawdevice1 控制（联合采集）；
    // 板1 近 1s 未绘图（PLC 单独采、或仅板2/3 在采）时由 PLC 驱动——
    // 否则横轴停在初始默认范围，PLC 的第 3/4 路曲线落在轴外不可见
    if (m_lastBoard1DrawMs == 0 || timestampMs - m_lastBoard1DrawMs > 1000) {
        m_charts[0].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(axisMin),
            QDateTime::fromMSecsSinceEpoch(axisMax));
        m_charts[1].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(axisMin),
            QDateTime::fromMSecsSinceEpoch(axisMax));
    }
    m_charts[0].chart->update();
    m_charts[1].chart->update();
}

void MainWindow::on_pushButton_clicked()
{
    // 查询页入口：数据库访问已全部集中到数据库线程，此处仅切换页面
    ui->stackedWidget->setCurrentIndex(1);
}

void MainWindow::on_pushButton_6_clicked()
{
    ui->stackedWidget->setCurrentIndex(0);
}


/**
 * @brief 数据库查询页统一风格（与登录页/设置页同一套设计语言）
 *
 * 卡片式布局在 mainwindow.ui 中：标题行 + 筛选卡 + 记录表 + 分页栏。
 * 表格固定两列（0=序号 1=打击时间），onListReady 只负责填充内容。
 */
void MainWindow::styleQueryPage()
{
    // 主按钮（查询/绘制曲线）：蓝底白字；次按钮（翻页/跳转）：白底描边
    const QString primaryBtn = QStringLiteral(
        "QPushButton{background:#2a78d6;color:white;border:none;border-radius:6px;"
        "font-size:13px;font-weight:600;padding:4px 16px;}"
        "QPushButton:hover{background:#256cc4;}"
        "QPushButton:pressed{background:#1f5cb0;}"
        "QPushButton:disabled{background:#a8c6ea;}");
    const QString secondaryBtn = QStringLiteral(
        "QPushButton{background:#ffffff;color:#3a404a;border:1px solid #d7dbe2;"
        "border-radius:6px;font-size:13px;padding:4px 14px;}"
        "QPushButton:hover{border-color:#2a78d6;color:#2a78d6;}"
        "QPushButton:pressed{background:#eef4fb;}"
        "QPushButton:disabled{color:#b0b6c0;background:#f0f1f3;border-color:#e3e6eb;}");
    ui->pushsearch->setStyleSheet(primaryBtn);
    ui->pushspeed->setStyleSheet(primaryBtn);
    for (QPushButton *b : {ui->push_left, ui->push_right, ui->pushButton_jump})
        b->setStyleSheet(secondaryBtn);

    // 时间选择与页码输入：与登录页输入框同款（聚焦蓝边白底）
    const QString editStyle = QStringLiteral(
        "QDateTimeEdit,QSpinBox{border:1px solid #d7dbe2;border-radius:6px;"
        "padding:3px 8px;font-size:13px;background:#fafbfc;}"
        "QDateTimeEdit:focus,QSpinBox:focus{border:1px solid #2a78d6;background:#ffffff;}");
    ui->dateTimeEdit->setStyleSheet(editStyle);
    ui->dateTimeEdit_2->setStyleSheet(editStyle);
    ui->spinBox->setStyleSheet(editStyle);

    // 标题 / 提示 / 标签文字
    ui->queryTitleLabel->setStyleSheet(QStringLiteral(
        "font-size:18px;font-weight:700;color:#1f2329;"));
    ui->queryHintLabel->setStyleSheet(QStringLiteral(
        "color:#8a919c;font-size:13px;"));
    ui->label->setStyleSheet(QStringLiteral("color:#52514e;font-size:13px;"));
    ui->label_2->setStyleSheet(QStringLiteral("color:#52514e;font-size:13px;"));
    ui->label_3->setStyleSheet(QStringLiteral("color:#52514e;font-size:13px;"));

    // 记录表：整行选中、隔行变色、固定行高，无竖向网格更清爽
    ui->tableWidget->setStyleSheet(QStringLiteral(
        "QTableWidget{background:#ffffff;border:1px solid #e3e6eb;border-radius:8px;"
        "alternate-background-color:#f8fafc;font-size:13px;"
        "selection-background-color:#e8f1fc;selection-color:#1f2329;}"
        "QTableWidget::item{padding:4px;}"
        "QHeaderView::section{background:#f2f4f7;color:#52514e;border:none;"
        "border-bottom:1px solid #e3e6eb;padding:7px;font-size:13px;font-weight:600;}"));
    ui->tableWidget->setColumnCount(3);
    ui->tableWidget->setHorizontalHeaderLabels({QStringLiteral("序号"),
                                                QStringLiteral("打击时间"),
                                                QStringLiteral("数据来源")});
    ui->tableWidget->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    ui->tableWidget->setColumnWidth(0, 90);
    ui->tableWidget->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    ui->tableWidget->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    ui->tableWidget->setColumnWidth(2, 120);
    ui->tableWidget->horizontalHeader()->setStretchLastSection(false);
    ui->tableWidget->verticalHeader()->setVisible(false);
    ui->tableWidget->verticalHeader()->setDefaultSectionSize(34);
    ui->tableWidget->setAlternatingRowColors(true);
    ui->tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->tableWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    ui->tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->tableWidget->setShowGrid(false);

    // 双击记录行 = 「绘制曲线」（先整行选中，再走按钮同款逻辑）
    connect(ui->tableWidget, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row < 0)
            return;
        ui->tableWidget->selectRow(row);
        on_pushspeed_clicked();
    });
}

// ================= 报警阈值设置（系统设置页） =================

/** 构建阈值表结构与样式，预填出厂默认值，并指定保存按钮风格 */
void MainWindow::setupAlarmThresholdUI()
{
    auto *t = ui->alarmThresholdTable;
    t->setColumnCount(5);
    t->setHorizontalHeaderLabels({QStringLiteral("类别"), QStringLiteral("通道"),
                                  QStringLiteral("上限"), QStringLiteral("下限"),
                                  QStringLiteral("启用")});
    t->setStyleSheet(QStringLiteral(
        "QTableWidget{background:#ffffff;border:1px solid #e3e6eb;border-radius:8px;"
        "font-size:13px;}"
        "QHeaderView::section{background:#f2f4f7;color:#52514e;border:none;"
        "border-bottom:1px solid #e3e6eb;padding:5px;font-size:12px;font-weight:600;}"));
    t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    t->setColumnWidth(0, 82);
    t->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    t->setColumnWidth(1, 110);
    t->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    t->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    t->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    t->setColumnWidth(4, 50);
    t->verticalHeader()->setVisible(false);
    t->verticalHeader()->setDefaultSectionSize(28);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionMode(QAbstractItemView::NoSelection);

    // 预填出厂默认值（占位量程；配置表加载完成后 onAlarmConfigReady 覆盖）
    const auto rows = database::defaultAlarmThresholds();
    t->setRowCount(0);
    for (const AlarmThreshold &r : rows)
        addAlarmThresholdRow(r);

    // 保存按钮：主按钮风格（蓝底白字）
    ui->pushAlarmSave->setStyleSheet(QStringLiteral(
        "QPushButton{background:#2a78d6;color:white;border:none;border-radius:6px;"
        "font-size:13px;font-weight:600;padding:4px 16px;}"
        "QPushButton:hover{background:#256cc4;}"
        "QPushButton:pressed{background:#1f5cb0;}"
        "QPushButton:disabled{background:#a8c6ea;}"));
}

/** 往阈值表追加一行：类别/通道为只读单元格，上限/下限为行内输入框，启用为行内复选框 */
void MainWindow::addAlarmThresholdRow(const AlarmThreshold &row)
{
    auto *t = ui->alarmThresholdTable;
    const int r = t->rowCount();
    t->insertRow(r);

    auto *cat = new QTableWidgetItem(row.category);
    cat->setTextAlignment(Qt::AlignCenter);
    cat->setForeground(QColor("#8a919c"));
    t->setItem(r, 0, cat);

    auto *ch = new QTableWidgetItem(row.channel);
    ch->setTextAlignment(Qt::AlignCenter);
    t->setItem(r, 1, ch);

    const QString upperText = qIsNaN(row.upper) ? QString() : QString::number(row.upper);
    auto *upper = new QLineEdit(upperText);
    upper->setPlaceholderText(QStringLiteral("留空=不检查"));
    upper->setAlignment(Qt::AlignCenter);
    upper->setStyleSheet(QStringLiteral("QLineEdit{border:none;background:transparent;}"));
    t->setCellWidget(r, 2, upper);

    const QString lowerText = qIsNaN(row.lower) ? QString() : QString::number(row.lower);
    auto *lower = new QLineEdit(lowerText);
    lower->setPlaceholderText(QStringLiteral("留空=不检查"));
    lower->setAlignment(Qt::AlignCenter);
    lower->setStyleSheet(QStringLiteral("QLineEdit{border:none;background:transparent;}"));
    t->setCellWidget(r, 3, lower);

    auto *cb = new QCheckBox;
    cb->setChecked(row.enabled);
    auto *wrap = new QWidget;
    auto *lay = new QHBoxLayout(wrap);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setAlignment(Qt::AlignCenter);
    lay->addWidget(cb);
    t->setCellWidget(r, 4, wrap);
}

/** 阈值输入解析：留空/非法 = 不检查（NaN）；合法数字原样保留（含 0 与负数） */
static double parseThresholdText(const QString &text)
{
    if (text.isEmpty())
        return qQNaN();
    bool ok = false;
    const double v = text.toDouble(&ok);
    return ok ? v : qQNaN();
}

/** 从阈值表收集当前配置（仅"留空"表示不检查；填 0 或负数同样按真实阈值保存） */
QVector<AlarmThreshold> MainWindow::collectAlarmThresholds() const
{
    auto *t = ui->alarmThresholdTable;
    QVector<AlarmThreshold> rows;
    rows.reserve(t->rowCount());
    for (int r = 0; r < t->rowCount(); ++r) {
        AlarmThreshold row;
        row.category = t->item(r, 0)->text();
        row.channel = t->item(r, 1)->text();
        auto *upper = qobject_cast<QLineEdit *>(t->cellWidget(r, 2));
        row.upper = parseThresholdText(upper ? upper->text().trimmed() : QString());
        auto *lower = qobject_cast<QLineEdit *>(t->cellWidget(r, 3));
        row.lower = parseThresholdText(lower ? lower->text().trimmed() : QString());
        const auto *wrap = t->cellWidget(r, 4);
        const auto *cb = wrap ? wrap->findChild<QCheckBox *>() : nullptr;
        row.enabled = cb && cb->isChecked();
        rows << row;
    }
    return rows;
}

/** 配置表加载完成：整体替换表格内容（数据库值优先于默认值） */
void MainWindow::onAlarmConfigReady(const QVector<AlarmThreshold> &rows)
{
    if (rows.isEmpty())
        return;   // 数据库不可用：保留默认值预览，保存时再提示失败

    auto *t = ui->alarmThresholdTable;
    t->setRowCount(0);
    for (const AlarmThreshold &r : rows)
        addAlarmThresholdRow(r);
}

/** 点击"保存阈值"：收集当前表格并交数据库线程整体覆盖写入 */
void MainWindow::on_pushAlarmSave_clicked()
{
    const QVector<AlarmThreshold> rows = collectAlarmThresholds();
    if (rows.isEmpty())
        return;

    ui->pushAlarmSave->setEnabled(false);
    ui->alarmHintLabel->setText(QStringLiteral("正在保存报警阈值..."));
    QMetaObject::invokeMethod(m_database, "saveAlarmConfig", Qt::QueuedConnection,
                              Q_ARG(QVector<AlarmThreshold>, rows));
}

/** 保存结果回传：恢复按钮并给出结果提示（数秒后还原帮助文字） */
void MainWindow::onAlarmConfigSaved(bool ok)
{
    ui->pushAlarmSave->setEnabled(true);
    if (ok)
        ui->alarmHintLabel->setText(QStringLiteral("报警阈值已保存（%1）")
                                        .arg(QDateTime::currentDateTime().toString("HH:mm:ss")));
    else
        ui->alarmHintLabel->setText(QStringLiteral("保存失败，请检查数据库连接后重试"));

    QTimer::singleShot(4000, this, [this] {
        ui->alarmHintLabel->setText(QStringLiteral(
            "通道数值超限触发报警并记录数据库；上限/下限留空表示不检查该方向，填 0 或负数同样生效；"
            "“打击力偏载率”为同批打击力峰值最大相对偏差（%）；修改后点击“保存阈值”生效"));
    });
}

void MainWindow::on_pushsearch_clicked()
{
    // 初始化分页并发起异步查询（数据库线程执行，UI 不阻塞）
    m_pageSize = 30;
    m_currentPage = 1;
    requestListPage();
}

/** 读取筛选时间，向数据库线程请求当前页列表 */
void MainWindow::requestListPage()
{
    const QString startTime = ui->dateTimeEdit->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    const QString endTime   = ui->dateTimeEdit_2->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    ui->pushsearch->setEnabled(false);   // 请求期间防重入
    ui->label_3->setText(QStringLiteral("正在查询..."));
    QMetaObject::invokeMethod(m_database, "queryList", Qt::QueuedConnection,
                              Q_ARG(QString, startTime), Q_ARG(QString, endTime),
                              Q_ARG(int, m_currentPage), Q_ARG(int, m_pageSize));
}

/** 列表结果回传：填充表格（轻量操作，UI 线程执行） */
void MainWindow::onListReady(const ListResult &result)
{
    ui->pushsearch->setEnabled(true);
    if (!result.ok) {
        ui->label_3->setText(QStringLiteral("查询失败（数据库不可用或查询出错）"));
        return;
    }

    m_totalRecords = result.totalRecords;
    m_totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;

    ui->tableWidget->clearContents();
    ui->tableWidget->setRowCount(0);
    // 列结构（0=序号 1=打击时间）在 styleQueryPage() 统一配置，这里只填充内容

    int seq = (m_currentPage - 1) * m_pageSize + 1;   // 跨页连续编号
    for (int i = 0; i < result.timeRows.size(); ++i) {
        const int row = ui->tableWidget->rowCount();
        ui->tableWidget->insertRow(row);
        auto *noItem = new QTableWidgetItem(QString::number(seq));
        noItem->setTextAlignment(Qt::AlignCenter);
        noItem->setForeground(QColor("#8a919c"));
        ui->tableWidget->setItem(row, 0, noItem);
        QTableWidgetItem *item = new QTableWidgetItem(result.timeRows.at(i));
        item->setTextAlignment(Qt::AlignCenter);
        ui->tableWidget->setItem(row, 1, item);
        // 数据来源：该时间戳包含哪几部分（板卡1/板卡2/PLC），单独采集一眼可辨
        auto *srcItem = new QTableWidgetItem(result.sourceRows.value(i));
        srcItem->setTextAlignment(Qt::AlignCenter);
        srcItem->setForeground(QColor("#8a919c"));
        ui->tableWidget->setItem(row, 2, srcItem);
        ++seq;
    }

    ui->label_3->setText(QString("第 %1 页 / 共 %2 页  总计：%3 条")
                             .arg(m_currentPage)
                             .arg(m_totalPages)
                             .arg(m_totalRecords));
}

void MainWindow::on_push_left_clicked()
{
    if (m_currentPage <= 1) return;
    m_currentPage--;
    requestListPage();
}

void MainWindow::on_push_right_clicked()
{
    if (m_currentPage >= m_totalPages) return;
    m_currentPage++;
    requestListPage();
}

void MainWindow::on_Clicked(int row, int column, QString &timeStr)
{
    Q_UNUSED(column);
    // 时间固定在第 1 列（第 0 列是序号），点序号单元格也能取到时间
    QTableWidgetItem *item = ui->tableWidget->item(row, 1);
    if (item) {
        timeStr = item->text();
    }
    else
    {
        qDebug() << "无效的单元格位置:" << row << "," << column;
    }
}

/** 一条曲线批量绘制：QDateTime 只构造一次，循环内纯整数加法 */
static void replaceSeries(QLineSeries *series, qint64 baseMs, const QVector<double> &values)
{
    QVector<QPointF> points;
    points.reserve(values.size());
    for (int i = 0; i < values.size(); ++i)
        points.append(QPointF(qreal(baseMs + i), values.at(i)));
    series->replace(points);   // 一次批量替换，代替逐点 append
}

/** 一条曲线批量绘制（指定采样间隔）：PLC 轮询数据用（开发板数据 step=1ms） */
static void replaceSeriesAtStep(QLineSeries *series, qint64 baseMs, qint64 stepMs,
                                const QVector<double> &values)
{
    QVector<QPointF> points;
    points.reserve(values.size());
    for (int i = 0; i < values.size(); ++i)
        points.append(QPointF(qreal(baseMs + i * stepMs), values.at(i)));
    series->replace(points);
}

void MainWindow::on_pushspeed_clicked()
{
    // 获取当前选中行时间（毫秒精度）
    const int row = ui->tableWidget->currentRow();
    const int column = ui->tableWidget->currentColumn();
    QString timeStr;
    on_Clicked(row, column, timeStr);

    const QDateTime dt = QDateTime::fromString(timeStr, "yyyy-MM-dd HH:mm:ss.zzz");
    if (!dt.isValid()) {
        QMessageBox::warning(this, "提示", "请先在表格中选中一条时间记录再绘制曲线！");
        return;
    }

    // 查询+解析交给数据库线程；UI 收到结果后批量绘图
    ui->pushspeed->setEnabled(false);
    ui->pushspeed->setText(QStringLiteral("查询中..."));
    QMetaObject::invokeMethod(m_database, "queryStrike", Qt::QueuedConnection,
                              Q_ARG(qint64, dt.toMSecsSinceEpoch()));
}

/** 回放数据回传：批量绘制三张图（未命中的表清空对应曲线） */
void MainWindow::onStrikeReady(const StrikeReplay &replay)
{
    ui->pushspeed->setEnabled(true);
    ui->pushspeed->setText(QStringLiteral("绘制曲线"));

    // ---- 速度图（前 2 路板1@1kHz，后 2 路 PLC@20Hz；有哪路画哪路，空数据画空）----
    if (replay.speedOk && (!replay.speed[0].isEmpty() || !replay.speed[1].isEmpty()
                           || !replay.speed[2].isEmpty() || !replay.speed[3].isEmpty())) {
        const qint64 base = replay.speedStartMs;
        replaceSeries(m_charts[0].series[0], base, replay.speed[0]);
        replaceSeries(m_charts[0].series[1], base, replay.speed[1]);
        // PLC 采的速度后2路：一批名义 8 秒，按实际点数等分（PLC 轮询率会波动，不能用固定 50ms）
        const int n = replay.speed[2].size();
        const qint64 plcStep = (n > 1) ? (8000 / (n - 1)) : PlcWorker::kPollIntervalMs;
        replaceSeriesAtStep(m_charts[0].series[2], base, plcStep, replay.speed[2]);
        replaceSeriesAtStep(m_charts[0].series[3], base, plcStep, replay.speed[3]);
        // 横轴：板1 数据按点数（1ms/点）；仅 PLC 时按名义 8s
        const qint64 span = replay.speed[0].isEmpty() ? 8000 : replay.speed[0].size();
        m_charts[0].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + span));
    } else {
        for (auto *s : m_charts[0].series)
            s->clear();
    }
    m_charts[0].chart->update();

    // ---- 位移图（前 2 路板1@1kHz，后 2 路 PLC@20Hz；同速度图）----
    if (replay.disOk && (!replay.dis[0].isEmpty() || !replay.dis[1].isEmpty()
                         || !replay.dis[2].isEmpty() || !replay.dis[3].isEmpty())) {
        const qint64 base = replay.disStartMs;
        replaceSeries(m_charts[1].series[0], base, replay.dis[0]);
        replaceSeries(m_charts[1].series[1], base, replay.dis[1]);
        const int n = replay.dis[2].size();
        const qint64 plcStep = (n > 1) ? (8000 / (n - 1)) : PlcWorker::kPollIntervalMs;
        replaceSeriesAtStep(m_charts[1].series[2], base, plcStep, replay.dis[2]);
        replaceSeriesAtStep(m_charts[1].series[3], base, plcStep, replay.dis[3]);
        const qint64 span = replay.dis[0].isEmpty() ? 8000 : replay.dis[0].size();
        m_charts[1].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + span));
    } else {
        for (auto *s : m_charts[1].series)
            s->clear();
    }
    m_charts[1].chart->update();

    // ---- 打击力图（板2；有任意一路即画）----
    if (replay.forceOk && (!replay.force[0].isEmpty() || !replay.force[1].isEmpty()
                           || !replay.force[2].isEmpty() || !replay.force[3].isEmpty())) {
        const qint64 base = replay.forceStartMs;
        replaceSeries(m_charts[2].series[0], base, replay.force[0]);
        replaceSeries(m_charts[2].series[1], base, replay.force[1]);
        replaceSeries(m_charts[2].series[2], base, replay.force[2]);
        replaceSeries(m_charts[2].series[3], base, replay.force[3]);
        const qint64 span = replay.force[0].isEmpty() ? 8000 : replay.force[0].size();
        m_charts[2].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + span));
    } else {
        for (auto *s : m_charts[2].series)
            s->clear();
    }
    m_charts[2].chart->update();

    // ---- 碟簧位移图（PLC）----
    if (replay.springOk && !replay.spring.isEmpty() && !replay.spring[0].isEmpty()) {
        const qint64 base = replay.springStartMs;
        // 一批名义 8 秒，按实际点数等分，横轴与板1 图一致
        const int n = replay.spring[0].size();
        const qint64 plcStep = (n > 1) ? (8000 / (n - 1)) : PlcWorker::kPollIntervalMs;
        for (int i = 0; i < replay.spring.size(); ++i)
            replaceSeriesAtStep(m_charts[3].series[i], base, plcStep, replay.spring[i]);
        m_charts[3].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + 8000));
    } else {
        for (auto *s : m_charts[3].series)
            s->clear();
    }
    m_charts[3].chart->update();

    // ---- 油压图（PLC）----
    if (replay.pressureOk && !replay.pressure.isEmpty() && !replay.pressure[0].isEmpty()) {
        const qint64 base = replay.pressureStartMs;
        const int n = replay.pressure[0].size();
        const qint64 plcStep = (n > 1) ? (8000 / (n - 1)) : PlcWorker::kPollIntervalMs;
        for (int i = 0; i < replay.pressure.size(); ++i)
            replaceSeriesAtStep(m_charts[4].series[i], base, plcStep, replay.pressure[i]);
        m_charts[4].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + 8000));
    } else {
        for (auto *s : m_charts[4].series)
            s->clear();
    }
    m_charts[4].chart->update();

    // ---- 螺母温度图（PLC）----
    if (replay.tempOk && !replay.temp.isEmpty() && !replay.temp[0].isEmpty()) {
        const qint64 base = replay.tempStartMs;
        const int n = replay.temp[0].size();
        const qint64 plcStep = (n > 1) ? (8000 / (n - 1)) : PlcWorker::kPollIntervalMs;
        for (int i = 0; i < replay.temp.size(); ++i)
            replaceSeriesAtStep(m_charts[5].series[i], base, plcStep, replay.temp[i]);
        m_charts[5].axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(base),
            QDateTime::fromMSecsSinceEpoch(base + 8000));
    } else {
        for (auto *s : m_charts[5].series)
            s->clear();
    }
    m_charts[5].chart->update();

    // 切回实时显示页面
    ui->stackedWidget->setCurrentIndex(0);
}

void MainWindow::on_pushButton_jump_clicked()
{
    // 获取输入的页码并限制范围
    int targetPage = ui->spinBox->value();
    if (targetPage < 1) targetPage = 1;
    if (targetPage > m_totalPages) targetPage = m_totalPages;
    m_currentPage = targetPage;
    requestListPage();
}

void MainWindow::on_pushButton_2_clicked()
{
    ui->stackedWidget->setCurrentIndex(2);
}



void MainWindow::on_pushButton_14_clicked()
{
    ui->stackedWidget->setCurrentIndex(3);
}

/** 显示/隐藏顶部工具栏按钮与状态栏：登录封面期间隐藏全部功能入口 */
void MainWindow::showToolbarChrome(bool visible)
{
    for (int i = 0; i < ui->horizontalLayout->count(); ++i) {
        if (QWidget *w = ui->horizontalLayout->itemAt(i)->widget())
            w->setVisible(visible);
    }
    statusBar()->setVisible(visible);
}

