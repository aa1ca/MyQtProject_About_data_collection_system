#include "weibull.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QFrame>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QHeaderView>
#include <QTableWidgetItem>
#include <QSplitter>
#include <QSettings>
#include <QMessageBox>
#include <QDateTime>
#include <QChart>
#include <QChartView>
#include <QAbstractSeries>
#include <QLineSeries>
#include <QScatterSeries>
#include <QValueAxis>

#include <algorithm>
#include <cmath>

namespace {

// 指标卡片：小标题 + 大数字，浅灰圆角底
QFrame *makeTile(const QString &caption, QLabel **valueLabel)
{
    auto *frame = new QFrame;
    frame->setStyleSheet(QStringLiteral(
        "QFrame{background:#f5f6f8;border:1px solid #e3e6eb;border-radius:8px;}"));
    frame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *lay = new QVBoxLayout(frame);
    lay->setContentsMargins(14, 8, 14, 8);
    lay->setSpacing(2);

    auto *cap = new QLabel(caption);
    cap->setStyleSheet(QStringLiteral(
        "color:#8a919c;font-size:12px;background:transparent;border:none;"));
    auto *val = new QLabel(QStringLiteral("—"));
    val->setStyleSheet(QStringLiteral(
        "font-size:20px;font-weight:600;color:#1f2329;background:transparent;border:none;"));

    lay->addWidget(cap);
    lay->addWidget(val);
    *valueLabel = val;
    return frame;
}

} // namespace

// ============ 威布尔两参数估计：中位秩 + 最小二乘线性化 ============
// R(t)=exp(-(t/η)^β) 两次对数线性化: ln(-ln(1-F)) = β·ln(t) - β·ln(η)
// 用 Bernard 中位秩 F_i=(i-0.3)/(n+0.4) 做最小二乘，斜率=β，η=exp(-c/β)
bool WeibullWidget::estimateParameters(const QList<double> &samples, double &beta, double &eta)
{
    const int n = samples.size();
    if (n < 2)
        return false;

    QList<double> t = samples;
    std::sort(t.begin(), t.end());
    for (double v : t)
        if (v <= 0.0)
            return false;

    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int i = 0;
    for (double ti : t) {
        ++i;
        const double F = (i - 0.3) / (n + 0.4);
        const double x = std::log(ti);
        const double y = std::log(-std::log(1.0 - F));
        sx += x;  sy += y;  sxx += x * x;  sxy += x * y;
    }

    const double denom = n * sxx - sx * sx;
    if (std::fabs(denom) < 1e-12)
        return false;

    beta = (n * sxy - sx * sy) / denom;
    const double c = (sy - beta * sx) / n;
    if (beta <= 0.0)
        return false;
    eta = std::exp(-c / beta);
    return eta > 0.0;
}

// ============ 样本持久化：%APPDATA%/PressMonitor/WeibullSamples.ini ============

void WeibullWidget::saveSamples() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("PressMonitor"), QStringLiteral("WeibullSamples"));
    QStringList entries;
    for (int r = 0; r < m_sampleTable->rowCount(); ++r) {
        const QString value = m_sampleTable->item(r, 0)->text();
        const QString ts = m_sampleTable->item(r, 1) ? m_sampleTable->item(r, 1)->text()
                                                     : QString();
        entries << value + QLatin1Char('|') + ts;
    }
    settings.setValue(QStringLiteral("samples"), entries);
}

void WeibullWidget::loadSamples()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("PressMonitor"), QStringLiteral("WeibullSamples"));
    const QStringList entries = settings.value(QStringLiteral("samples")).toStringList();
    for (const QString &e : entries) {
        const QStringList parts = e.split(QLatin1Char('|'));
        if (parts.isEmpty())
            continue;
        bool ok = false;
        const double v = parts.value(0).toDouble(&ok);
        if (ok && v > 0) {
            const int row = m_sampleTable->rowCount();
            m_sampleTable->insertRow(row);
            m_sampleTable->setItem(row, 0, new QTableWidgetItem(parts.value(0)));
            m_sampleTable->setItem(row, 1,
                    new QTableWidgetItem(parts.value(1, QStringLiteral("—"))));
        }
    }
    if (m_sampleTable->rowCount() > 0)
        m_statusLabel->setText(QStringLiteral("已恢复上次保存的 %1 条样本，可直接拟合或继续添加")
                                   .arg(m_sampleTable->rowCount()));
}

QList<double> WeibullWidget::sampleValues() const
{
    QList<double> vals;
    for (int r = 0; r < m_sampleTable->rowCount(); ++r) {
        if (QTableWidgetItem *it = m_sampleTable->item(r, 0))
            vals << it->text().toDouble();
    }
    return vals;
}

// ============ 界面构造 ============

WeibullWidget::WeibullWidget(QWidget *parent)
    : QWidget(parent)
{
    // ===== 左侧：样本管理 =====
    auto *sampleBox = new QGroupBox(QStringLiteral("样本管理 · 无故障时间 (小时)"));
    m_timeEdit = new QLineEdit;
    m_timeEdit->setPlaceholderText(QStringLiteral("输入无故障工作时间，如 120.5"));
    auto *addBtn = new QPushButton(QStringLiteral("添加"));
    connect(addBtn, &QPushButton::clicked, this, &WeibullWidget::addSample);
    connect(m_timeEdit, &QLineEdit::returnPressed, this, &WeibullWidget::addSample);

    m_sampleTable = new QTableWidget(0, 2);
    m_sampleTable->setHorizontalHeaderLabels({QStringLiteral("无故障时间"),
                                              QStringLiteral("录入时间")});
    m_sampleTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_sampleTable->horizontalHeader()->setStretchLastSection(true);
    m_sampleTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_sampleTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_sampleTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    auto *delBtn = new QPushButton(QStringLiteral("删除选中"));
    connect(delBtn, &QPushButton::clicked, this, &WeibullWidget::removeSelected);
    auto *clearBtn = new QPushButton(QStringLiteral("清空"));
    connect(clearBtn, &QPushButton::clicked, this, &WeibullWidget::clearSamples);

    auto *fitBtn = new QPushButton(QStringLiteral("估计参数并绘图"));
    fitBtn->setMinimumHeight(36);
    fitBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#2a78d6;color:white;font-weight:600;border-radius:6px;}"
        "QPushButton:hover{background:#256cc4;}"));
    connect(fitBtn, &QPushButton::clicked, this, &WeibullWidget::fitAndPlot);

    m_statusLabel = new QLabel(QStringLiteral("至少录入 2 条样本后可拟合"));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#8a919c;"));
    m_statusLabel->setWordWrap(true);

    auto *leftLayout = new QVBoxLayout(sampleBox);
    auto *addRow = new QHBoxLayout;
    addRow->addWidget(m_timeEdit, 1);
    addRow->addWidget(addBtn);
    leftLayout->addLayout(addRow);
    leftLayout->addWidget(m_sampleTable, 1);
    auto *listBtnRow = new QHBoxLayout;
    listBtnRow->addWidget(delBtn);
    listBtnRow->addWidget(clearBtn);
    leftLayout->addLayout(listBtnRow);
    leftLayout->addWidget(fitBtn);
    leftLayout->addWidget(m_statusLabel);

    // ===== 右侧上：指标卡片行（β / η / MTTF / B10）=====
    auto *tileRow = new QHBoxLayout;
    tileRow->setSpacing(8);
    tileRow->addWidget(makeTile(QStringLiteral("形状参数 β"), &m_betaVal), 1);
    tileRow->addWidget(makeTile(QStringLiteral("尺度参数 η (h)"), &m_etaVal), 1);
    tileRow->addWidget(makeTile(QStringLiteral("平均无故障时间 MTTF (h)"), &m_mttfVal), 1);
    tileRow->addWidget(makeTile(QStringLiteral("B10 寿命 (R=0.9, h)"), &m_b10Val), 1);

    // ===== 右侧中：运行可靠度联动评估条 =====
    auto *evalBox = new QGroupBox(QStringLiteral("运行可靠度评估（修改运行时长即时更新，无需重绘）"));
    auto *evalRow = new QHBoxLayout(evalBox);
    evalRow->setSpacing(10);

    m_tEdit = new QLineEdit(QStringLiteral("100"));
    m_tEdit->setFixedWidth(110);
    // 联动核心：t 一变化立刻刷新 R/F/λ 和图上的评估点
    connect(m_tEdit, &QLineEdit::textChanged, this, &WeibullWidget::updateLiveResults);

    auto mkVal = [](QLabel **lbl, const QString &color) {
        QLabel *l = new QLabel(QStringLiteral("—"));
        l->setStyleSheet(QStringLiteral("font-size:15px;font-weight:600;color:%1;").arg(color));
        *lbl = l;
        return l;
    };

    evalRow->addWidget(new QLabel(QStringLiteral("运行时长 t (h)：")));
    evalRow->addWidget(m_tEdit);
    evalRow->addSpacing(12);
    evalRow->addWidget(new QLabel(QStringLiteral("可靠度 R(t)：")));
    evalRow->addWidget(mkVal(&m_rLabel, QStringLiteral("#1baf7a")));
    evalRow->addSpacing(12);
    evalRow->addWidget(new QLabel(QStringLiteral("失效概率 F(t)：")));
    evalRow->addWidget(mkVal(&m_fLabel, QStringLiteral("#e34948")));
    evalRow->addSpacing(12);
    evalRow->addWidget(new QLabel(QStringLiteral("故障率 λ(t) (1/h)：")));
    evalRow->addWidget(mkVal(&m_lambdaLabel, QStringLiteral("#2a78d6")));
    evalRow->addStretch(1);

    // ===== 右侧下：概率图 | 故障率图（并排，各自独立坐标轴）=====
    m_chartProb = new QChartView(new QChart());
    m_chartProb->setRenderHint(QPainter::Antialiasing);
    m_chartHazard = new QChartView(new QChart());
    m_chartHazard->setRenderHint(QPainter::Antialiasing);

    auto *chartSplit = new QSplitter(Qt::Horizontal);
    chartSplit->addWidget(m_chartProb);
    chartSplit->addWidget(m_chartHazard);
    chartSplit->setStretchFactor(0, 1);
    chartSplit->setStretchFactor(1, 1);
    chartSplit->setChildrenCollapsible(false);

    auto *rightLayout = new QVBoxLayout;
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);
    rightLayout->addLayout(tileRow);
    rightLayout->addWidget(evalBox);
    rightLayout->addWidget(chartSplit, 1);

    // ===== 整体：左右分割 =====
    auto *splitter = new QSplitter(Qt::Horizontal, this);
    auto *rightHost = new QWidget;
    rightHost->setLayout(rightLayout);
    splitter->addWidget(sampleBox);
    splitter->addWidget(rightHost);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({300, 1100});

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 6, 8, 6);
    rootLayout->setSpacing(6);
    rootLayout->addWidget(splitter);

    loadSamples();             // 恢复上次保存的样本
    drawCharts(0.0, 0.0, {});  // 启动即显示图表框架（坐标轴/图例/标题，不画曲线）
    restoreFitState();         // 恢复上次拟合的曲线与指标（重开软件曲线不变）
}

// ============ 样本管理 ============

void WeibullWidget::addSample()
{
    bool ok = false;
    const double v = m_timeEdit->text().trimmed().toDouble(&ok);
    if (!ok || v <= 0.0) {
        QMessageBox::warning(this, QStringLiteral("输入错误"),
                             QStringLiteral("无故障时间必须是大于 0 的数字！"));
        return;
    }
    const QString now = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    const int row = m_sampleTable->rowCount();
    m_sampleTable->insertRow(row);
    m_sampleTable->setItem(row, 0, new QTableWidgetItem(QString::number(v, 'g', 10)));
    m_sampleTable->setItem(row, 1, new QTableWidgetItem(now));
    m_sampleTable->scrollToBottom();
    m_timeEdit->clear();
    m_timeEdit->setFocus();
    saveSamples();

    const int n = m_sampleTable->rowCount();
    m_statusLabel->setText(n < 2
                               ? QStringLiteral("已录入 %1 条，至少 2 条可拟合").arg(n)
                               : QStringLiteral("已录入 %1 条（已保存），可点击\"估计参数并绘图\"").arg(n));
}

void WeibullWidget::removeSelected()
{
    const QModelIndexList rows = m_sampleTable->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return;
    QList<int> rowNums;
    for (const QModelIndex &idx : rows)
        rowNums << idx.row();
    std::sort(rowNums.begin(), rowNums.end(), std::greater<int>());
    for (int r : rowNums)
        m_sampleTable->removeRow(r);
    saveSamples();
    m_statusLabel->setText(QStringLiteral("剩余 %1 条样本（已保存）").arg(m_sampleTable->rowCount()));
}

void WeibullWidget::clearSamples()
{
    m_sampleTable->setRowCount(0);
    saveSamples();
    m_statusLabel->setText(QStringLiteral("样本已清空（至少录入 2 条后可拟合）"));
}

// ============ 拟合 + 绘图 ============

void WeibullWidget::fitAndPlot()
{
    const QList<double> samples = sampleValues();

    double beta = 0, eta = 0;
    if (!estimateParameters(samples, beta, eta)) {
        m_statusLabel->setText(QStringLiteral("拟合失败：样本至少 2 条且必须为正数"));
        return;
    }
    m_beta = beta;
    m_eta = eta;
    m_fitted = true;

    // ---- 指标卡片 ----
    const double mttf = eta * std::tgamma(1.0 + 1.0 / beta);
    const double b10  = eta * std::pow(-std::log(0.9), 1.0 / beta);
    m_betaVal->setText(QString::number(beta, 'f', 4));
    m_etaVal->setText(QString::number(eta, 'f', 2));
    m_mttfVal->setText(QString::number(mttf, 'f', 2));
    m_b10Val->setText(QString::number(b10, 'f', 2));

    m_statusLabel->setText(QStringLiteral("拟合完成：β=%1  η=%2 h  MTTF=%3 h  样本数 n=%4")
                               .arg(QString::number(beta, 'f', 3),
                                    QString::number(eta, 'f', 1),
                                    QString::number(mttf, 'f', 1))
                               .arg(samples.size()));

    // ---- 绘图并保存拟合状态（下次启动原样恢复曲线）----
    drawCharts(beta, eta, samples);
    saveFitState(beta, eta, samples);

    // 拟合完成，立即按当前 t 刷新联动结果和评估点
    updateLiveResults();
}

// ============ 绘图：概率图 + 故障率图 ============
// beta<=0 时仅创建空图表框架（坐标轴/图例/标题齐全），保证程序启动时图表就在；
// 正常拟合后绘制 R(t)/F(t)/λ(t) 曲线、样本经验散点和当前评估点
void WeibullWidget::drawCharts(double beta, double eta, const QList<double> &samples)
{
    QList<double> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    const bool hasFit = (beta > 0.0) && (eta > 0.0) && !sorted.isEmpty();
    const double tMax = hasFit ? std::max(2.0 * eta, sorted.last() * 1.2) : 100.0;
    const int N = 300;   // 曲线采样点数

    // ---- 图1：概率图（可靠度/失效概率 + 样本经验点 + 当前评估点）----
    auto *probChart = new QChart();

    auto *relSeries = new QLineSeries;
    relSeries->setName(QStringLiteral("可靠度 R(t)"));
    relSeries->setColor(QColor("#1baf7a"));
    auto *cdfSeries = new QLineSeries;
    cdfSeries->setName(QStringLiteral("失效概率 F(t)"));
    cdfSeries->setColor(QColor("#e34948"));
    if (hasFit) {
        for (int i = 0; i <= N; ++i) {
            const double ti = tMax * i / N;
            const double Ft = 1.0 - std::exp(-std::pow(ti / eta, beta));
            cdfSeries->append(ti, Ft);
            relSeries->append(ti, 1.0 - Ft);
        }
    }

    auto *samplePoints = new QScatterSeries;
    samplePoints->setName(QStringLiteral("样本经验点(中位秩)"));
    samplePoints->setColor(QColor("#52514e"));
    samplePoints->setMarkerSize(7);
    if (hasFit) {
        const int n = sorted.size();
        for (int i = 0; i < n; ++i) {
            const double Fi = (i + 1 - 0.3) / (n + 0.4);   // Bernard 中位秩
            samplePoints->append(sorted[i], Fi);
        }
    }

    m_markerR = new QScatterSeries;   // 当前评估点（联动 t 移动）
    m_markerR->setName(QStringLiteral("当前评估点"));
    m_markerR->setColor(QColor("#eb6834"));
    m_markerR->setMarkerSize(12);

    probChart->addSeries(cdfSeries);
    probChart->addSeries(relSeries);
    probChart->addSeries(samplePoints);
    probChart->addSeries(m_markerR);
    auto *axisX1 = new QValueAxis;
    axisX1->setTitleText(QStringLiteral("时间 t (h)"));
    axisX1->setRange(0, tMax);
    auto *axisY1 = new QValueAxis;
    axisY1->setTitleText(QStringLiteral("概率"));
    axisY1->setRange(0, 1.05);
    probChart->addAxis(axisX1, Qt::AlignBottom);
    probChart->addAxis(axisY1, Qt::AlignLeft);
    QAbstractSeries *probArr[] = {cdfSeries, relSeries, samplePoints, m_markerR};
    for (QAbstractSeries *s : probArr) {
        s->attachAxis(axisX1);
        s->attachAxis(axisY1);
    }
    probChart->setTitle(QStringLiteral("可靠度 / 失效概率"));
    probChart->legend()->setVisible(true);
    probChart->legend()->setAlignment(Qt::AlignBottom);
    QChart *oldProb = m_chartProb->chart();
    m_chartProb->setChart(probChart);
    delete oldProb;

    // ---- 图2：故障率图 λ(t)=(β/η)(t/η)^(β-1)，独立坐标轴 ----
    // β<1 时 t→0 处 λ→∞，曲线从 t>0 起画避开奇异点
    auto *hazardChart = new QChart();
    auto *hazardSeries = new QLineSeries;
    hazardSeries->setName(QStringLiteral("故障率 λ(t)"));
    hazardSeries->setColor(QColor("#2a78d6"));
    double lambdaMax = 1.0;   // 无拟合时的默认轴上限
    if (hasFit) {
        lambdaMax = 0;
        for (int i = 1; i <= N; ++i) {
            const double ti = tMax * i / N;
            const double lam = (beta / eta) * std::pow(ti / eta, beta - 1.0);
            lambdaMax = std::max(lambdaMax, lam);
            hazardSeries->append(ti, lam);
        }
    }

    m_markerL = new QScatterSeries;   // 当前评估点（联动 t 移动）
    m_markerL->setName(QStringLiteral("当前评估点"));
    m_markerL->setColor(QColor("#eb6834"));
    m_markerL->setMarkerSize(12);

    hazardChart->addSeries(hazardSeries);
    hazardChart->addSeries(m_markerL);
    auto *axisX2 = new QValueAxis;
    axisX2->setTitleText(QStringLiteral("时间 t (h)"));
    axisX2->setRange(0, tMax);
    auto *axisY2 = new QValueAxis;
    axisY2->setTitleText(QStringLiteral("故障率 λ (1/h)"));
    axisY2->setRange(0, lambdaMax * 1.1);
    hazardChart->addAxis(axisX2, Qt::AlignBottom);
    hazardChart->addAxis(axisY2, Qt::AlignLeft);
    hazardSeries->attachAxis(axisX2);
    hazardSeries->attachAxis(axisY2);
    m_markerL->attachAxis(axisX2);
    m_markerL->attachAxis(axisY2);
    hazardChart->setTitle(QStringLiteral("故障率函数"));
    hazardChart->legend()->setVisible(true);
    hazardChart->legend()->setAlignment(Qt::AlignBottom);
    QChart *oldHazard = m_chartHazard->chart();
    m_chartHazard->setChart(hazardChart);
    delete oldHazard;
}

// ============ 拟合状态持久化：重开软件曲线原样恢复 ============

/** 保存拟合参数 β/η、拟合时的样本快照和当前 t（存入同一个 ini 文件） */
void WeibullWidget::saveFitState(double beta, double eta, const QList<double> &samples) const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("PressMonitor"), QStringLiteral("WeibullSamples"));
    settings.setValue(QStringLiteral("fit/valid"), true);
    settings.setValue(QStringLiteral("fit/beta"), beta);
    settings.setValue(QStringLiteral("fit/eta"), eta);
    settings.setValue(QStringLiteral("fit/t"), m_tEdit->text().toDouble());
    QStringList snapshot;
    for (double v : samples)
        snapshot << QString::number(v, 'g', 10);
    settings.setValue(QStringLiteral("fit/samples"), snapshot);
}

/** 启动时恢复上次拟合：直接用保存的 β/η 和样本快照重画（不重新拟合，保证曲线不变） */
void WeibullWidget::restoreFitState()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("PressMonitor"), QStringLiteral("WeibullSamples"));
    if (!settings.value(QStringLiteral("fit/valid"), false).toBool())
        return;   // 上次没有拟合过

    bool okB = false, okE = false;
    const double beta = settings.value(QStringLiteral("fit/beta")).toDouble(&okB);
    const double eta  = settings.value(QStringLiteral("fit/eta")).toDouble(&okE);
    if (!okB || !okE || beta <= 0.0 || eta <= 0.0)
        return;

    // 恢复拟合时的样本快照（用于经验散点；与样本表格独立，曲线因此不受后续增删影响）
    QList<double> samples;
    const QStringList snapshot = settings.value(QStringLiteral("fit/samples")).toStringList();
    for (const QString &s : snapshot) {
        bool ok = false;
        const double v = s.toDouble(&ok);
        if (ok && v > 0.0)
            samples << v;
    }
    if (samples.size() < 2)
        return;

    m_beta = beta;
    m_eta = eta;
    m_fitted = true;

    // 恢复指标卡片（MTTF/B10 由 β/η 直接重算，结果与上次完全一致）
    m_betaVal->setText(QString::number(beta, 'f', 4));
    m_etaVal->setText(QString::number(eta, 'f', 2));
    m_mttfVal->setText(QString::number(eta * std::tgamma(1.0 + 1.0 / beta), 'f', 2));
    m_b10Val->setText(QString::number(eta * std::pow(-std::log(0.9), 1.0 / beta), 'f', 2));

    // 恢复上次的评估时刻 t（textChanged 会自动触发联动刷新）
    const double t = settings.value(QStringLiteral("fit/t"), 100.0).toDouble();
    m_tEdit->setText(QString::number(t));

    m_statusLabel->setText(QStringLiteral("已恢复上次拟合结果（修改样本后请重新点击\"估计参数并绘图\"）"));

    // 用保存的参数与快照重画曲线 —— 与上次显示完全相同
    drawCharts(beta, eta, samples);
    updateLiveResults();
}

// ============ 联动：t 变化 -> R/F/λ 及图上评估点即时更新 ============

void WeibullWidget::updateLiveResults()
{
    if (!m_fitted) {
        m_rLabel->setText(QStringLiteral("—"));
        m_fLabel->setText(QStringLiteral("—"));
        m_lambdaLabel->setText(QStringLiteral("—"));
        return;
    }

    bool ok = false;
    const double t = m_tEdit->text().trimmed().toDouble(&ok);
    if (!ok || t < 0) {
        m_rLabel->setText(QStringLiteral("—"));
        m_fLabel->setText(QStringLiteral("—"));
        m_lambdaLabel->setText(QStringLiteral("—"));
        if (m_markerR) m_markerR->clear();
        if (m_markerL) m_markerL->clear();
        return;
    }

    const double F = 1.0 - std::exp(-std::pow(t / m_eta, m_beta));
    const double R = 1.0 - F;
    const double lam = (t > 0.0) ? (m_beta / m_eta) * std::pow(t / m_eta, m_beta - 1.0) : 0.0;

    m_rLabel->setText(QString::number(R, 'f', 4));
    m_fLabel->setText(QString::number(F, 'f', 4));
    m_lambdaLabel->setText(t > 0 ? QString::number(lam, 'g', 4)
                                 : QStringLiteral("—"));

    // 图上评估点跟随移动
    if (m_markerR) {
        m_markerR->clear();
        m_markerR->append(t, R);
    }
    if (m_markerL) {
        m_markerL->clear();
        if (t > 0)
            m_markerL->append(t, lam);
    }
}
