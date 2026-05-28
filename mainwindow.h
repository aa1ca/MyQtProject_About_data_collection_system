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
#include<QSqlRecord>
QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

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

    void loadPageData(const QString &startTime, const QString &endTime);
    void on_pushspeed_clicked();

    void on_Clicked(int row, int column, QString &timeStr);
    void ConvertStringListToDouble(const QStringList &stringList, QList<double> &doubleList);


    void on_pushButton_jump_clicked();

private:
    Ui::MainWindow *ui;
    QLabel*m_status1,*m_status2,*m_status3;
    device1  *m_device1;
    QThread  *m_device1thread;

    device2  *m_device2;
    QThread  *m_device2thread;

    device3  *m_device3;
    QThread  *m_device3thread;

    database *m_database;
    QThread *m_databasethread;

    QLineSeries *seriesDevice1;
    QLineSeries *seriesDevice2;
    QLineSeries *seriesDevice3;
    QChart *chart;
    QDateTimeAxis *axisX;
    QValueAxis *axisY;
    QChartView *chartView;

    QLineSeries *series1Device1;
    QLineSeries *series1Device2;
    QLineSeries *series1Device3;
    QChart *chart1;
    QDateTimeAxis *axisX1;
    QValueAxis *axisY1;
    QChartView *chartView1;

    QLineSeries *series2Device1;
    QLineSeries *series2Device2;
    QLineSeries *series2Device3;
    QLineSeries *series2Device4;
    QChart *chart2;
    QDateTimeAxis *axisX2;
    QValueAxis *axisY2;
    QChartView *chartView2;

    qint64 m_lastReceiveTime = 0;  // 上一次收到数据的系统时间
    qint64 m_globalTime=0;
    const int MAX_POINTS = 8000;   // 固定最大点数
    qint64 WINDOW_MS = 8000;
    const int TIME_STEP = 1;    // 每个点 1ms

    qint64 m_lastReceiveTime1 = 0;  // 上一次收到数据的系统时间
    qint64 m_globalTime1=0;
    const int MAX_POINTS1 = 8000;   // 固定最大点数
    qint64 WINDOW_MS1 = 8000;
    const int TIME_STEP1 = 1;    // 每个点 1ms

    //查询
    QSqlDatabase db;
    int m_currentPage;    // 当前页
    int m_totalPages;     // 总页数
    int m_pageSize;       // 每页条数
    int m_totalRecords;   // 总记录数
};
#endif // MAINWINDOW_H
