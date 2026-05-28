#include "mainwindow.h"
#include "ui_mainwindow.h"

#include <QDateTime>
#include <QMessageBox>
#include <QMutex>
#include <QMutexLocker>
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    initialstate();
    initialchart();
    ui->sever1close->setDisabled(true);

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

    connect(m_device2, &device2::sendDataToDatabase,m_database, &database::device2saveDataToDatabase);

    connect(m_device3, &device3::sendDataToDatabase,m_database, &database::device3saveDataToDatabase);

    connect(m_databasethread,&QThread::finished,m_database,&database::deleteLater);
    // 线程退出自动释放对象
    connect(m_device1thread, &QThread::finished,m_device1, &device1::deleteLater);
    connect(m_device2thread, &QThread::finished,m_device2, &device2::deleteLater);
    connect(m_device3thread, &QThread::finished,m_device3, &device3::deleteLater);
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

    m_databasethread->quit();
    m_databasethread->wait();
    delete ui;
}

void MainWindow::initialstate()
{
    m_status1=new QLabel(this);
    m_status1->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    QLabel *spacerLabel = new QLabel("            ");
    ui->statusbar->addWidget(new QLabel("连接状态1："));
    ui->statusbar->addWidget(m_status1);
    ui->statusbar->addWidget(spacerLabel);

    m_status2=new QLabel(this);
    m_status2->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态2："));
    ui->statusbar->addWidget(m_status2);
    ui->statusbar->addWidget(spacerLabel);

    m_status3=new QLabel(this);
    m_status3->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
    ui->statusbar->addWidget(new QLabel("连接状态3："));
    ui->statusbar->addWidget(m_status3);
    ui->statusbar->addWidget(spacerLabel);
}

void MainWindow::on_device1connect_clicked()
{
    m_device1->setparameter("192.168.1.182",8081);

    m_device2->setparameter("192.168.1.182",8083);

    m_device3->setparameter("192.168.1.182",8080);

    // 跨线程调用启动
    QMetaObject::invokeMethod(m_device1, "initDevice", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_device2, "initDevice", Qt::QueuedConnection);
    QMetaObject::invokeMethod(m_device3, "initDevice", Qt::QueuedConnection);
    ui->sever1close->setDisabled(false);
    ui->device1connect->setDisabled(true);
}

void MainWindow::statechange1()
{
    m_status1->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
}

void MainWindow::statechangeok1()
{
    m_status1->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
}

void MainWindow::statechange2()
{
    m_status2->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
}

void MainWindow::statechangeok2()
{
    m_status2->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
}

void MainWindow::statechange3()
{
    m_status3->setPixmap(QPixmap(":/icons/biduicuowutishi.png").scaled(20,20));
}

void MainWindow::statechangeok3()
{
    m_status3->setPixmap(QPixmap(":/icons/duide.png").scaled(20,20));
}


void MainWindow::on_sever1close_clicked()
{
    ui->sever1close->setDisabled(true);
    ui->device1connect->setDisabled(false);
    if (m_device1) {
        QMetaObject::invokeMethod(m_device1, "stopServer", Qt::QueuedConnection);
    }
    if (m_device2) {
        QMetaObject::invokeMethod(m_device2, "stopServer", Qt::QueuedConnection);
    }
    if (m_device3) {
        QMetaObject::invokeMethod(m_device3, "stopServer", Qt::QueuedConnection);
    }

}

void MainWindow::initialchart()
{
    // 初始化图表和序列（绘制滑块速度曲线）
    seriesDevice1 = new QLineSeries();
    seriesDevice2 = new QLineSeries();
    seriesDevice3 = new QLineSeries();
    // 设置不同颜色
    seriesDevice1->setColor(Qt::red);
    seriesDevice2->setColor(Qt::green);
    seriesDevice3->setColor(Qt::blue);
    // 启用OpenGL
    seriesDevice1->setUseOpenGL(true);
    seriesDevice2->setUseOpenGL(true);
    seriesDevice3->setUseOpenGL(true);
    // 不显示数据点标记（只显示线）
    seriesDevice1->setPointsVisible(false);
    seriesDevice2->setPointsVisible(false);
    seriesDevice3->setPointsVisible(false);

    chart = new QChart();
    chart->addSeries(seriesDevice1);
    chart->addSeries(seriesDevice2);
    chart->addSeries(seriesDevice3);

    chart->setTitle("滑块速度数据");
    //chart->setAnimationOptions(QChart::SeriesAnimations);
    chart->setAnimationOptions(QChart::NoAnimation);
    // 创建坐标轴
    axisX = new QDateTimeAxis();
    axisX->setFormat("hh:mm:ss");
    axisX->setTitleText("时间");
    chart->addAxis(axisX, Qt::AlignBottom);
    seriesDevice1->attachAxis(axisX);
    seriesDevice2->attachAxis(axisX);
    seriesDevice3->attachAxis(axisX);

    axisY = new QValueAxis();
    axisY->setLabelFormat("%.1f");
    axisY->setTitleText("位移(cm)");
    axisY->setRange(0, 10);
    chart->addAxis(axisY, Qt::AlignLeft);
    seriesDevice1->attachAxis(axisY);
    seriesDevice2->attachAxis(axisY);
    seriesDevice3->attachAxis(axisY);

    // 设置图例
    chart->legend()->setVisible(true);
    chart->legend()->setAlignment(Qt::AlignBottom);
    seriesDevice1->setName("滑块速度1");
    seriesDevice2->setName("滑块速度2");
    seriesDevice3->setName("滑块速度3");

    // 创建图表视图
    chartView = new QChartView(chart,ui->page);
    chartView->setRenderHint(QPainter::Antialiasing);


    // 初始化图表和序列（绘制滑块位移曲线）
    series1Device1 = new QLineSeries();
    series1Device2 = new QLineSeries();
    series1Device3 = new QLineSeries();
    // 设置不同颜色
    series1Device1->setColor(Qt::red);
    series1Device2->setColor(Qt::green);
    series1Device3->setColor(Qt::blue);
    // 启用OpenGL
    series1Device1->setUseOpenGL(true);
    series1Device2->setUseOpenGL(true);
    series1Device3->setUseOpenGL(true);
    // 不显示数据点标记（只显示线）
    series1Device1->setPointsVisible(false);
    series1Device2->setPointsVisible(false);
    series1Device3->setPointsVisible(false);

    chart1 = new QChart();
    chart1->addSeries(series1Device1);
    chart1->addSeries(series1Device2);
    chart1->addSeries(series1Device3);

    chart1->setTitle("滑块位移数据");
    //chart->setAnimationOptions(QChart::SeriesAnimations);
    chart1->setAnimationOptions(QChart::NoAnimation);
    // 创建坐标轴
    axisX1 = new QDateTimeAxis();
    axisX1->setFormat("hh:mm:ss");
    axisX1->setTitleText("时间");
    chart1->addAxis(axisX1, Qt::AlignBottom);
    series1Device1->attachAxis(axisX1);
    series1Device2->attachAxis(axisX1);
    series1Device3->attachAxis(axisX1);

    axisY1 = new QValueAxis();
    axisY1->setLabelFormat("%.1f");
    axisY1->setTitleText("位移(cm)");
    axisY1->setRange(0, 10);
    chart1->addAxis(axisY1, Qt::AlignLeft);
    series1Device1->attachAxis(axisY1);
    series1Device2->attachAxis(axisY1);
    series1Device3->attachAxis(axisY1);

    // 设置图例
    chart1->legend()->setVisible(true);
    chart1->legend()->setAlignment(Qt::AlignBottom);
    series1Device1->setName("滑块位移1");
    series1Device2->setName("滑块位移2");
    series1Device3->setName("滑块位移3");

    // 创建图表视图
    chartView1 = new QChartView(chart1,ui->page);
    chartView1->setRenderHint(QPainter::Antialiasing);

    // // 关键：让图表视图 布满整个 page
    // chartView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    // chartView->setVisible(true);
    // // 给页面设置布局，把 chartView 填充满
    // QVBoxLayout *layout = new QVBoxLayout(ui->page);
    // layout->setContentsMargins(0, 0, 0, 0);  // 去掉边距（核心！）
    // layout->addWidget(chartView);            // 把图表塞进布局

    //打击力
    series2Device1= new QLineSeries();
    series2Device2= new QLineSeries();
    series2Device3= new QLineSeries();
    series2Device4= new QLineSeries();
    // 设置不同颜色
    series2Device1->setColor(Qt::red);
    series2Device2->setColor(Qt::green);
    series2Device3->setColor(Qt::blue);
    series2Device4->setColor(Qt::yellow);
    // 启用OpenGL
    series2Device1->setUseOpenGL(true);
    series2Device2->setUseOpenGL(true);
    series2Device3->setUseOpenGL(true);
    series2Device4->setUseOpenGL(true);
    // 不显示数据点标记（只显示线）
    series2Device1->setPointsVisible(false);
    series2Device2->setPointsVisible(false);
    series2Device3->setPointsVisible(false);
    series2Device4->setPointsVisible(false);

    chart2 = new QChart();
    chart2->addSeries(series2Device1);
    chart2->addSeries(series2Device2);
    chart2->addSeries(series2Device3);
    chart2->addSeries(series2Device4);

    chart2->setTitle("打击力数据");
    chart2->setAnimationOptions(QChart::NoAnimation);
    // 创建坐标轴
    axisX2 = new QDateTimeAxis();
    axisX2->setFormat("hh:mm:ss");
    axisX2->setTitleText("时间");
    chart2->addAxis(axisX2, Qt::AlignBottom);
    series2Device1->attachAxis(axisX2);
    series2Device2->attachAxis(axisX2);
    series2Device3->attachAxis(axisX2);
    series2Device4->attachAxis(axisX2);

    axisY2 = new QValueAxis();
    axisY2->setLabelFormat("%.1f");
    axisY2->setTitleText("打击力(KN)");
    axisY2->setRange(0, 10);
    chart2->addAxis(axisY2, Qt::AlignLeft);
    series2Device1->attachAxis(axisY2);
    series2Device2->attachAxis(axisY2);
    series2Device3->attachAxis(axisY2);
    series2Device4->attachAxis(axisY2);

    // 设置图例
    chart2->legend()->setVisible(true);
    chart2->legend()->setAlignment(Qt::AlignBottom);
    series2Device1->setName("打击力1");
    series2Device2->setName("打击力2");
    series2Device3->setName("打击力3");
    series2Device4->setName("打击力4");

    // 创建图表视图
    chartView2 = new QChartView(chart2,ui->page);
    chartView2->setRenderHint(QPainter::Antialiasing);

    // 创建网格布局
    QGridLayout *gridLayout = new QGridLayout(ui->page);
    gridLayout->setSpacing(1);
    gridLayout->setContentsMargins(1, 1, 1, 1);

    // 设置列宽比例为1:1:1
    gridLayout->setColumnStretch(0, 1);
    gridLayout->setColumnStretch(1, 1);

    // 设置行高比例为1:1
    gridLayout->setRowStretch(0, 1);
    gridLayout->setRowStretch(1, 1);
    // 设置所有控件的大小策略为Preferred，并允许拉伸
    QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    policy.setHorizontalStretch(1);
    policy.setVerticalStretch(1);

    chartView->setSizePolicy(policy);
    chartView1->setSizePolicy(policy);
    chartView2->setSizePolicy(policy);

    // 将图表视图添加到网格布局中
    gridLayout->addWidget(chartView , 0, 0);
    gridLayout->addWidget(chartView1, 0, 1);
    gridLayout->addWidget(chartView2, 1, 0);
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
    Q_UNUSED(Values7);
    Q_UNUSED(Values8);
    if (Values1.isEmpty())
        return;

    qint64 now = QDateTime::currentMSecsSinceEpoch();

    // 断开重连检测
    if (m_lastReceiveTime == 0 || now - m_lastReceiveTime > 2000) {
        seriesDevice1->clear();
        seriesDevice2->clear();
        seriesDevice3->clear();
        series1Device1->clear();
        series1Device2->clear();
        series1Device3->clear();
        m_globalTime = now;
    }
    m_lastReceiveTime = now;
    // ========== 使用统一时间基准添加所有通道的数据 ==========
    qint64 currentTime = m_globalTime;
    // 批量添加点
    for (float y : Values1) {
        seriesDevice1->append(m_globalTime, y);
        m_globalTime += TIME_STEP;
    }

    currentTime = m_globalTime;
    for (float y : Values2) {
        seriesDevice2->append(currentTime, y);
        currentTime += TIME_STEP;
    }


    currentTime = m_globalTime;
    for (float y : Values3) {
        seriesDevice3->append(currentTime, y);
        currentTime += TIME_STEP;
    }


    currentTime = m_globalTime;
    for (float y : Values4) {
        series1Device1->append(currentTime, y);
        currentTime += TIME_STEP;
    }


    currentTime = m_globalTime;
    for (float y : Values5) {
        series1Device2->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    currentTime = m_globalTime;
    for (float y : Values6) {
        series1Device3->append(currentTime, y);
        currentTime += TIME_STEP;
    }

    // 达到最大点数，清空重新开始
    if (seriesDevice1->count() >= MAX_POINTS) {
        seriesDevice1->clear();
        seriesDevice2->clear();
        seriesDevice3->clear();
        series1Device1->clear();
        series1Device2->clear();
        series1Device3->clear();
        // ✅ 加上这句！清空后立刻把时间拉回当前系统时间
        m_globalTime = now;
    }

    // X轴固定显示范围（从第一个点开始，显示8秒）
    auto points = seriesDevice1->points();
    if (!points.isEmpty()) {
        qint64 start = points.first().x();
        axisX->setRange(
            QDateTime::fromMSecsSinceEpoch(start),
            QDateTime::fromMSecsSinceEpoch(start + WINDOW_MS)
            );
        // 同步图表2的X轴范围（如果图表2有独立的X轴）
        if (axisX1) {
            axisX1->setRange(
                QDateTime::fromMSecsSinceEpoch(start),
                QDateTime::fromMSecsSinceEpoch(start + WINDOW_MS)
                );
        }
    }

    // 更新图表
    chart->update();
    if (chart1) {
        chart1->update();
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

    qint64 now = QDateTime::currentMSecsSinceEpoch();

    // 断开重连检测
    if (m_lastReceiveTime1 == 0 || now - m_lastReceiveTime1 > 2000) {
        series2Device1->clear();
        series2Device2->clear();
        series2Device3->clear();
        series2Device4->clear();
        m_globalTime1 = now;
    }
    m_lastReceiveTime1 = now;
    // ========== 使用统一时间基准添加所有通道的数据 ==========
    qint64 currentTime = m_globalTime1;
    // 批量添加点
    for (float y : Values1) {
        series2Device1->append(m_globalTime1, y);
        m_globalTime1 += TIME_STEP1;
    }

    currentTime = m_globalTime1;
    for (float y : Values2) {
        series2Device2->append(currentTime, y);
        currentTime += TIME_STEP1;
    }


    currentTime = m_globalTime1;
    for (float y : Values3) {
        series2Device3->append(currentTime, y);
        currentTime += TIME_STEP1;
    }


    currentTime = m_globalTime1;
    for (float y : Values4) {
        series2Device4->append(currentTime, y);
        currentTime += TIME_STEP1;
    }


    // 达到最大点数，清空重新开始
    if (series2Device1->count() >= MAX_POINTS1) {
        series2Device1->clear();
        series2Device2->clear();
        series2Device3->clear();
        series2Device4->clear();
        m_globalTime1 = now;
    }

    // X轴固定显示范围（从第一个点开始，显示8秒）
    auto points = series2Device1->points();
    if (!points.isEmpty()) {
        qint64 start = points.first().x();
        axisX2->setRange(
            QDateTime::fromMSecsSinceEpoch(start),
            QDateTime::fromMSecsSinceEpoch(start + WINDOW_MS1)
            );
    }
    // 更新图表
    chart2->update();
}

void MainWindow::on_pushButton_clicked()
{
    ui->stackedWidget->setCurrentIndex(1);

    static bool dbInited = false;
    if (dbInited) {
        return; // 已经初始化过，直接返回，不重复创建
    }

    // 只在第一次进入界面时创建数据库连接
    db = QSqlDatabase::addDatabase("QODBC");

    QString dsn = "DRIVER={ODBC Driver 17 for SQL Server};"
                  "SERVER=LAPTOP-3JHOOB7E;"
                  "DATABASE=datatest;"
                  "UID=sa;"
                  "PWD=123456789;"
                  "TrustServerCertificate=Yes;";

    db.setDatabaseName(dsn);

    if (!db.open()) {
        qDebug() << "无法打开数据库: " << db.lastError().text();
    } else {
        qDebug() << "数据库连接成功！";
        dbInited = true; // 标记已初始化
    }
}


void MainWindow::on_pushButton_6_clicked()
{
    ui->stackedWidget->setCurrentIndex(0);
}


void MainWindow::on_pushsearch_clicked()
{
    // 初始化分页
    m_pageSize = 30;
    m_currentPage = 1;

    QString startTime = ui->dateTimeEdit->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString endTime = ui->dateTimeEdit_2->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // ====================== 1. 先查总条数 ======================
    QSqlQuery countQuery;
    QString countStr = "SELECT COUNT(*) FROM [滑块速度数据] WHERE [时间] BETWEEN :start AND :end";
    countQuery.prepare(countStr);
    countQuery.bindValue(":start", startTime);
    countQuery.bindValue(":end", endTime);

    if (countQuery.exec() && countQuery.next()) {
        m_totalRecords = countQuery.value(0).toInt();
        m_totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    } else {
        qDebug() << "统计总数失败：" << countQuery.lastError().text();
        return;
    }

    // ====================== 2. 分页查询数据 ======================
    loadPageData(startTime, endTime);
}

// 新增：加载指定页数据
void MainWindow::loadPageData(const QString &startTime, const QString &endTime)
{
    int offset = (m_currentPage - 1) * m_pageSize;

    QString queryStr = "SELECT [时间] FROM [滑块速度数据] "
                       "WHERE [时间] BETWEEN :start AND :end "
                       "ORDER BY [时间] "
                       "OFFSET :offset ROWS FETCH NEXT :size ROWS ONLY";

    QSqlQuery query;
    query.prepare(queryStr);
    query.bindValue(":start", startTime);
    query.bindValue(":end", endTime);
    query.bindValue(":offset", offset);
    query.bindValue(":size", m_pageSize);

    if (query.exec()) {
        ui->tableWidget->clearContents();
        ui->tableWidget->setRowCount(0);

        int columnCount = query.record().count();
        ui->tableWidget->setColumnCount(columnCount);

        ui->tableWidget->horizontalHeader()->setStretchLastSection(true);
        ui->tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

        // 用 QStringList 存已添加的行，实现去重（修复编译错误）
        QStringList existRows;

        while (query.next()) {
            // 把整行转成字符串，用于去重
            QString rowStr;
            QList<QVariant> currentRow;

            for (int col = 0; col < columnCount; ++col) {
                QVariant v = query.value(col);
                currentRow << v;
                rowStr += v.toString();
            }

            // 去重：已存在就跳过
            if (existRows.contains(rowStr)) {
                continue;
            }
            existRows.append(rowStr);

            // 插入表格
            int row = ui->tableWidget->rowCount();
            ui->tableWidget->insertRow(row);
            for (int col = 0; col < columnCount; ++col) {
                QVariant value = currentRow[col];
                QString cellValue;

                if (value.canConvert<QDateTime>()) {
                    cellValue = value.toDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
                } else {
                    cellValue = value.toString();
                }

                QTableWidgetItem *item = new QTableWidgetItem(cellValue);
                item->setTextAlignment(Qt::AlignCenter); // 文字水平+垂直居中

                ui->tableWidget->setItem(row, col, item);
            }
        }

        ui->tableWidget->resizeColumnsToContents();
        ui->tableWidget->resizeRowsToContents();

        ui->label_3->setText(QString("第 %1 页 / 共 %2 页  总计：%3 条")
                                 .arg(m_currentPage)
                                 .arg(m_totalPages)
                                 .arg(m_totalRecords));
    } else {
        qDebug() << "分页查询失败：" << query.lastError().text();
    }

}


void MainWindow::on_push_left_clicked()
{
    if (m_currentPage <= 1) return;

    m_currentPage--;
    QString startTime = ui->dateTimeEdit->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString endTime = ui->dateTimeEdit_2->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    loadPageData(startTime, endTime);
}


void MainWindow::on_push_right_clicked()
{
    if (m_currentPage >= m_totalPages) return;

    m_currentPage++;
    QString startTime = ui->dateTimeEdit->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString endTime = ui->dateTimeEdit_2->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    loadPageData(startTime, endTime);
}

void MainWindow::on_Clicked(int row, int column, QString &timeStr)
{
    QTableWidgetItem *item = ui->tableWidget->item(row, column);
    if (item) {
        timeStr = item->text();
    }
    else
    {
        qDebug() << "无效的单元格位置:" << row << "," << column;
    }
}

void MainWindow::ConvertStringListToDouble(const QStringList &stringList, QList<double> &doubleList)
{
    for (const QString& str : stringList) {
        if (str.isEmpty()) {
            continue; // 跳过空字符串
        }
        bool ok;
        double value = str.toDouble(&ok);
        if (ok)
        { // 只添加成功转换的数值
            doubleList.append(value);
        }
    }
}
void MainWindow::on_pushspeed_clicked()
{
        // 获取当前选中行时间
        int row = ui->tableWidget->currentRow();
        int column = ui->tableWidget->currentColumn();
        QString timeStr;
        on_Clicked(row, column, timeStr);

        QDateTime dt = QDateTime::fromString(timeStr, "yyyy-MM-dd HH:mm:ss.zzz");
        QString matchTime = dt.toString("yyyy-MM-dd HH:mm:ss");

        // ===================== 1. 查询滑块速度 =====================
        QSqlQuery querySpeed;
        querySpeed.prepare(R"(
        SELECT [时间], [滑块速度1], [滑块速度2], [滑块速度3]
        FROM [滑块速度数据]
        WHERE LEFT([时间], 19) = :sec
    )");
        querySpeed.bindValue(":sec", matchTime);

        if (querySpeed.exec() && querySpeed.next()) {
            QString s1 = querySpeed.value(1).toString();
            QString s2 = querySpeed.value(2).toString();
            QString s3 = querySpeed.value(3).toString();

            QList<double> speed1, speed2, speed3;
            ConvertStringListToDouble(s1.split(","), speed1);
            ConvertStringListToDouble(s2.split(","), speed2);
            ConvertStringListToDouble(s3.split(","), speed3);

            seriesDevice1->clear();
            seriesDevice2->clear();
            seriesDevice3->clear();

            for (int i = 0; i < speed1.size(); ++i) {
                qint64 t = dt.addMSecs(i).toMSecsSinceEpoch();
                seriesDevice1->append(t, speed1[i]);
                seriesDevice2->append(t, speed2[i]);
                seriesDevice3->append(t, speed3[i]);
            }
            axisX->setRange(dt, dt.addMSecs(speed1.size()));
            chart->update();
        }

        // ===================== 2. 查询滑块位移 =====================
        QSqlQuery queryDis;
        queryDis.prepare(R"(
        SELECT [时间], [滑块位移1], [滑块位移2], [滑块位移3]
        FROM [滑块位移数据]
        WHERE LEFT([时间], 19) = :sec
    )");
        queryDis.bindValue(":sec", matchTime);

        if (queryDis.exec() && queryDis.next()) {
            QString d1 = queryDis.value(1).toString();
            QString d2 = queryDis.value(2).toString();
            QString d3 = queryDis.value(3).toString();

            QList<double> dis1, dis2, dis3;
            ConvertStringListToDouble(d1.split(","), dis1);
            ConvertStringListToDouble(d2.split(","), dis2);
            ConvertStringListToDouble(d3.split(","), dis3);

            series1Device1->clear();
            series1Device2->clear();
            series1Device3->clear();

            for (int i = 0; i < dis1.size(); ++i) {
                qint64 t = dt.addMSecs(i).toMSecsSinceEpoch();
                series1Device1->append(t, dis1[i]);
                series1Device2->append(t, dis2[i]);
                series1Device3->append(t, dis3[i]);
            }
            axisX1->setRange(dt, dt.addMSecs(dis1.size()));
            chart1->update();
        }

        // ===================== 3. 查询打击力 =====================
        QSqlQuery queryForce;
        queryForce.prepare(R"(
        SELECT [时间], [打击力1], [打击力2], [打击力3], [打击力4]
        FROM [打击力数据]
        WHERE LEFT([时间], 19) = :sec
    )");
        queryForce.bindValue(":sec", matchTime);

        if (queryForce.exec() && queryForce.next()) {
            QString f1 = queryForce.value(1).toString();
            QString f2 = queryForce.value(2).toString();
            QString f3 = queryForce.value(3).toString();
            QString f4 = queryForce.value(4).toString();

            QList<double> force1, force2, force3, force4;
            ConvertStringListToDouble(f1.split(","), force1);
            ConvertStringListToDouble(f2.split(","), force2);
            ConvertStringListToDouble(f3.split(","), force3);
            ConvertStringListToDouble(f4.split(","), force4);

            series2Device1->clear();
            series2Device2->clear();
            series2Device3->clear();
            series2Device4->clear();

            for (int i = 0; i < force1.size(); ++i) {
                qint64 t = dt.addMSecs(i).toMSecsSinceEpoch();
                series2Device1->append(t, force1[i]);
                series2Device2->append(t, force2[i]);
                series2Device3->append(t, force3[i]);
                series2Device4->append(t, force4[i]);
            }
            axisX2->setRange(dt, dt.addMSecs(force1.size()));
            chart2->update();
        }

        // 切回实时显示页面
        ui->stackedWidget->setCurrentIndex(0);
}



void MainWindow::on_pushButton_jump_clicked()
{
    // 获取输入的页码
    int targetPage = ui->spinBox->value();

    // 范围限制
    if (targetPage < 1) targetPage = 1;
    if (targetPage > m_totalPages) targetPage = m_totalPages;

    // 跳转到目标页
    m_currentPage = targetPage;

    // 获取当前筛选时间
    QString startTime = ui->dateTimeEdit->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
    QString endTime = ui->dateTimeEdit_2->dateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 重新加载页面
    loadPageData(startTime, endTime);
}

