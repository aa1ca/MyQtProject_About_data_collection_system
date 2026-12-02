#ifndef WEIBULL_H
#define WEIBULL_H

#include <QWidget>

class QTableWidget;
class QLineEdit;
class QLabel;
class QChartView;
class QScatterSeries;

// 威布尔健康监测页：
// 手动录入无故障时间样本（持久化保存）-> 中位秩+最小二乘估计 beta/eta ->
// 指标卡片(β/η/MTTF/B10) + 运行可靠度联动评估(改 t 即时更新 R/F/λ 及图上评估点)
// 概率图(R/F/经验点)与故障率图(λ)分轴并排绘制
class WeibullWidget : public QWidget
{
    Q_OBJECT
public:
    explicit WeibullWidget(QWidget *parent = nullptr);

private slots:
    void addSample();          // 添加一条无故障时间样本
    void removeSelected();     // 删除选中样本
    void clearSamples();       // 清空样本
    void fitAndPlot();         // 估计参数 + 更新结果 + 绘图
    void updateLiveResults();  // t 变化时即时更新 R/F/λ 和图上评估点（联动）

private:
    bool estimateParameters(const QList<double> &samples, double &beta, double &eta);
    QList<double> sampleValues() const;
    void saveSamples() const;  // 持久化样本到 ini（%APPDATA%/PressMonitor）
    void loadSamples();

    // 绘制两张图（beta<=0 时仅创建空图表框架：坐标轴/图例/标题，不画曲线）
    void drawCharts(double beta, double eta, const QList<double> &samples);
    // 保存/恢复上次拟合状态（β/η/样本快照/t），保证重开软件曲线原样重现
    void saveFitState(double beta, double eta, const QList<double> &samples) const;
    void restoreFitState();

    QLineEdit    *m_timeEdit = nullptr;    // 输入无故障时间
    QTableWidget *m_sampleTable = nullptr; // 样本表格：无故障时间 | 录入时间
    QLineEdit   *m_tEdit = nullptr;        // 运行时长 t（联动）
    QLabel      *m_betaVal = nullptr;      // 指标卡数值
    QLabel      *m_etaVal = nullptr;
    QLabel      *m_mttfVal = nullptr;
    QLabel      *m_b10Val = nullptr;
    QLabel      *m_rLabel = nullptr;       // 联动结果
    QLabel      *m_fLabel = nullptr;
    QLabel      *m_lambdaLabel = nullptr;
    QLabel      *m_statusLabel = nullptr;
    QChartView  *m_chartProb = nullptr;    // 概率图
    QChartView  *m_chartHazard = nullptr;  // 故障率图
    QScatterSeries *m_markerR = nullptr;   // 概率图上的当前评估点
    QScatterSeries *m_markerL = nullptr;   // 故障率图上的当前评估点

    // 当前拟合参数（联动计算用）
    double m_beta = 0.0;
    double m_eta = 0.0;
    bool m_fitted = false;
};

#endif // WEIBULL_H
