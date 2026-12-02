#include "monitor.h"

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsTextItem>
#include <QTextEdit>
#include <QSplitter>
#include <QToolButton>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFontMetrics>
#include <QPainterPath>
#include <QDateTime>
#include <QEvent>
#include <QWheelEvent>
#include <QShowEvent>
#include <QResizeEvent>

#include <functional>
#include <QStackedWidget>
#include <QPushButton>
#include "weibull.h"

namespace {

// 各层字体：根 12pt 粗体 / 系统 10.5pt 粗体 / 现象 10.5pt / 原因 10pt
QFont fontForLevel(int level)
{
    QFont f(QStringLiteral("Microsoft YaHei"));
    f.setPointSizeF(level == 0 ? 12.0 : (level == 1 ? 10.5 : (level == 2 ? 10.5 : 10.0)));
    if (level <= 1)
        f.setBold(true);
    return f;
}

// 三个系统的分类色（已通过色板校验：色盲可分、明度达标；
// 颜色跟随系统实体，现象/原因卡片用同色系强调条/圆点做辅助标识，不只靠颜色区分）
const QColor kSystemColors[3] = {
    QColor("#2a78d6"),   // 动力系统 - 蓝
    QColor("#eb6834"),   // 机械系统 - 橙
    QColor("#1baf7a"),   // 制动系统 - 青
};

const QColor kConnector("#c6cbd4");   // 连线灰
const QColor kCaptionGray("#98a0ab"); // 列标题灰

} // namespace

MonitorWidget::MonitorWidget(QWidget *parent)
    : QWidget(parent)
{
    // ===== 顶部小工具栏 =====
    auto *bar = new QHBoxLayout;
    bar->setSpacing(6);

    auto *btnFit = new QToolButton;  btnFit->setText(QStringLiteral("适应窗口"));
    auto *btn100 = new QToolButton;  btn100->setText(QStringLiteral("实际大小"));
    auto *btnIn  = new QToolButton;  btnIn ->setText(QStringLiteral("放大"));
    auto *btnOut = new QToolButton;  btnOut->setText(QStringLiteral("缩小"));
    for (auto *b : {btnFit, btn100, btnIn, btnOut}) {
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        b->setAutoRaise(true);
    }
    connect(btnFit, &QToolButton::clicked, this, &MonitorWidget::fitWindow);
    connect(btn100, &QToolButton::clicked, this, &MonitorWidget::actualSize);
    connect(btnIn,  &QToolButton::clicked, this, &MonitorWidget::zoomIn);
    connect(btnOut, &QToolButton::clicked, this, &MonitorWidget::zoomOut);

    auto *hint = new QLabel(QStringLiteral("滚轮缩放 · 拖动平移 · 双击适应窗口"));
    hint->setStyleSheet(QStringLiteral("color:#8a919c;"));

    bar->addWidget(btnFit);
    bar->addWidget(btn100);
    bar->addWidget(btnIn);
    bar->addWidget(btnOut);
    bar->addStretch(1);
    bar->addWidget(hint);

    // ===== 故障树视图 + 故障信息区，比例可拖动调整 =====
    m_scene = new QGraphicsScene(this);
    m_view = new QGraphicsView(m_scene);
    m_view->setRenderHint(QPainter::Antialiasing);
    m_view->setDragMode(QGraphicsView::ScrollHandDrag);
    m_view->viewport()->installEventFilter(this);

    m_infoEdit = new QTextEdit;
    m_infoEdit->setReadOnly(true);
    m_infoEdit->setPlaceholderText(QStringLiteral("故障信息"));
    m_infoEdit->setPlainText(QStringLiteral("当前故障为：无"));
    m_infoEdit->setMinimumHeight(70);

    m_splitter = new QSplitter(Qt::Vertical, this);
    m_splitter->addWidget(m_view);
    m_splitter->addWidget(m_infoEdit);
    m_splitter->setStretchFactor(0, 5);        // 树区优先伸展
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setSizes({5000, 1000});        // 默认约 82% : 18%
    m_splitter->setChildrenCollapsible(false);

    // ===== 页0：故障树页（工具栏 + 树/信息分割条）=====
    auto *treePage = new QWidget;
    auto *treeLayout = new QVBoxLayout(treePage);
    treeLayout->setContentsMargins(0, 0, 0, 0);
    treeLayout->setSpacing(4);
    treeLayout->addLayout(bar);
    treeLayout->addWidget(m_splitter);

    // 构建并绘制故障树
    m_root = buildFaultData();
    renderTree();

    // ===== 页1：威布尔健康监测页 =====
    m_weibullPage = new WeibullWidget;

    // ===== 双子页切换（顶部按钮）=====
    m_pages = new QStackedWidget(this);
    m_pages->addWidget(treePage);
    m_pages->addWidget(m_weibullPage);

    const QString pageBtnStyle =
        QStringLiteral("QPushButton{padding:4px 16px;}"
                       "QPushButton:checked{background:#2a78d6;color:white;}");
    m_btnTreePage = new QPushButton(QStringLiteral("故障树"));
    m_btnWeibullPage = new QPushButton(QStringLiteral("健康监测"));
    for (auto *b : {m_btnTreePage, m_btnWeibullPage}) {
        b->setCheckable(true);
        b->setStyleSheet(pageBtnStyle);
    }
    m_btnTreePage->setChecked(true);
    connect(m_btnTreePage, &QPushButton::clicked, this,
            [this] { m_pages->setCurrentIndex(0); });
    connect(m_btnWeibullPage, &QPushButton::clicked, this,
            [this] { m_pages->setCurrentIndex(1); });

    auto *switchRow = new QHBoxLayout;
    switchRow->setSpacing(6);
    switchRow->addWidget(m_btnTreePage);
    switchRow->addWidget(m_btnWeibullPage);
    switchRow->addStretch(1);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 4, 6, 4);
    rootLayout->setSpacing(4);
    rootLayout->addLayout(switchRow);
    rootLayout->addWidget(m_pages);
}

MonitorWidget::~MonitorWidget()
{
    std::function<void(FaultNode*)> del = [&](FaultNode *n) {
        for (auto *ch : n->children)
            del(ch);
        delete n;
    };
    if (m_root)
        del(m_root);
}

// ===== 故障树数据（螺旋压力机：3 系统 / 9 故障现象 / 22 可能原因）=====
FaultNode *MonitorWidget::buildFaultData()
{
    auto N = [](const char *s) { return new FaultNode(QString::fromUtf8(s)); };

    FaultNode *root   = N("螺旋压力机故障");
    FaultNode *power  = N("动力系统");
    FaultNode *mach   = N("机械系统");
    FaultNode *brake  = N("制动系统");
    root->children << power << mach << brake;

    // 给某系统挂一个故障现象及其可能原因
    auto addSym = [](FaultNode *sys, const char *name,
                     std::initializer_list<const char *> causes) {
        FaultNode *sym = new FaultNode(QString::fromUtf8(name));
        sys->children << sym;
        for (const char *c : causes)
            sym->children << new FaultNode(QString::fromUtf8(c));
    };

    addSym(power, "轴承早期故障",
           {"轴承内圈故障", "轴承外圈故障", "滚动体故障", "保持架故障"});

    addSym(mach, "螺母温度异常",    {"螺杆-螺母偏心磨损"});
    addSym(mach, "滑块打击速度异常", {"工艺参数设置不当", "制动系统异常干预"});
    addSym(mach, "滑块行程异常",
           {"位移传感器异常", "控制参数偏移", "制动位置不准"});
    addSym(mach, "打击力过载/不足",
           {"螺杆-螺母磨损", "工艺参数设置不当", "飞轮能量异常", "过载保护装置失效"});
    addSym(mach, "打击力偏载",
           {"模具安装不正", "导向轨磨损不均匀", "工件放置偏斜"});

    addSym(brake, "制动力不足/失效", {"换向阀卡滞", "弹簧疲劳", "摩擦片磨损"});
    addSym(brake, "保压失效/内泄",   {"制动缸内泄"});
    addSym(brake, "建压缓慢/响应滞后", {"溢流阀卡滞"});

    return root;
}

// ===== 布局：横向树（根在左，原因在右），同列等宽对齐 =====

void MonitorWidget::measureNode(FaultNode *node, int level)
{
    const QFontMetrics fm(fontForLevel(level));
    // 预留空间：原因列留圆点位置，现象列留左侧强调条
    const qreal pad = (level == 3) ? 36.0 : (level == 2 ? 24.0 : 24.0);
    static const qreal minW[4] = {110.0, 130.0, 150.0, 140.0};

    const qreal w = qMax<qreal>(minW[level], fm.horizontalAdvance(node->name) + pad);
    if (w > m_colWidth[level])
        m_colWidth[level] = w;

    for (auto *ch : node->children)
        measureNode(ch, level + 1);
}

qreal MonitorWidget::layoutNode(FaultNode *node, qreal top, int level)
{
    if (node->children.isEmpty()) {
        m_centerY[node] = top + NodeH / 2;
        return NodeH;
    }
    // 子组间距：系统之间 > 现象之间 > 原因之间
    const qreal gap = (level == 0) ? SysGap : (level == 1 ? GroupGap : LeafGap);

    qreal total = 0;
    for (int i = 0; i < node->children.size(); ++i) {
        if (i > 0)
            total += gap;
        total += layoutNode(node->children[i], top + total, level + 1);
    }
    total = qMax(total, NodeH);           // 父卡片至少占自身高度
    m_centerY[node] = top + total / 2;    // 父节点垂直居中于子树
    return total;
}

qreal MonitorWidget::columnX(int level) const
{
    qreal x = Margin;
    for (int l = 0; l < level; ++l)
        x += m_colWidth[l] + ColGap;
    return x;
}

void MonitorWidget::drawNode(FaultNode *node, int level)
{
    const qreal x  = columnX(level);
    const qreal w  = m_colWidth[level];
    const qreal yC = m_centerY[node];
    const qreal y  = yC - NodeH / 2;
    const QColor sys = m_color.value(node);
    const QFont font = fontForLevel(level);

    // 1) 连线（先画，位于卡片下层）：父右缘 → 直角折线 → 子左缘
    if (!node->children.isEmpty()) {
        const qreal px = x + w;
        for (auto *ch : node->children) {
            const qreal childY = m_centerY[ch];
            const qreal childX = columnX(level + 1);
            const qreal midX = (px + childX) / 2;
            QPen pen(kConnector, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            m_scene->addLine(px, yC, midX, yC, pen);
            m_scene->addLine(midX, yC, midX, childY, pen);
            m_scene->addLine(midX, childY, childX, childY, pen);
        }
    }

    // 2) 卡片样式按层级
    QColor fill, border, textColor;
    switch (level) {
    case 0:  // 根：深色
        fill = QColor("#3f4650");  border = QColor("#333944");  textColor = Qt::white;
        break;
    case 1:  // 系统：分类色实底
        fill = sys;  border = sys.darker(110);  textColor = Qt::white;
        break;
    case 2:  // 故障现象：白底 + 左侧强调条
        fill = QColor("#ffffff");  border = QColor("#d7dbe2");  textColor = QColor("#1f2329");
        break;
    default: // 可能原因：浅灰底 + 圆点
        fill = QColor("#f7f8fa");  border = QColor("#e3e6eb");  textColor = QColor("#3a404a");
        break;
    }

    QPainterPath path;
    path.addRoundedRect(QRectF(x, y, w, NodeH), 5, 5);
    m_scene->addPath(path, QPen(border, 1), QBrush(fill));

    if (level == 2)  // 现象卡片左侧强调条（与所属系统同色）
        m_scene->addRect(QRectF(x + 1.5, y + 6, 3.5, NodeH - 12),
                         QPen(Qt::NoPen), QBrush(sys));
    if (level == 3)  // 原因卡片圆点（与所属系统同色）
        m_scene->addEllipse(QRectF(x + 10, yC - 3.2, 6.4, 6.4),
                            QPen(Qt::NoPen), QBrush(sys));

    // 3) 文字（水平+垂直居中）
    auto *t = m_scene->addText(node->name, font);
    t->setDefaultTextColor(textColor);
    const qreal textX = (level == 3) ? x + 22 : x;          // 圆点右侧起
    const qreal textW = (level == 3) ? w - 22 - 6 : w;
    const QRectF br = t->boundingRect();
    t->setPos(textX + (textW - br.width()) / 2, yC - br.height() / 2);

    for (auto *ch : node->children)
        drawNode(ch, level + 1);
}

void MonitorWidget::renderTree()
{
    m_scene->clear();
    m_centerY = QHash<FaultNode*, qreal>();
    m_colWidth = {0, 0, 0, 0};
    m_color.clear();

    // 颜色跟随系统实体：该系统下所有现象/原因节点使用同一分类色
    std::function<void(FaultNode*, const QColor&)> tint =
        [&](FaultNode *n, const QColor &c) {
        m_color[n] = c;
        for (auto *ch : n->children)
            tint(ch, c);
    };
    for (int i = 0; i < m_root->children.size(); ++i)
        tint(m_root->children[i], kSystemColors[i % 3]);

    // 测量列宽 → 垂直布局 → 绘制
    measureNode(m_root, 0);
    const qreal top = Margin + CaptionH;
    const qreal totalH = layoutNode(m_root, top, 0);
    const qreal totalW = columnX(3) + m_colWidth[3] + Margin;
    m_scene->setSceneRect(0, 0, totalW, top + totalH + Margin);

    // 列标题
    QFont capFont(QStringLiteral("Microsoft YaHei"));
    capFont.setPointSizeF(9.0);
    const QString caps[4] = {"", QStringLiteral("故障系统"),
                             QStringLiteral("故障现象"), QStringLiteral("可能原因")};
    for (int l = 1; l <= 3; ++l) {
        auto *cap = m_scene->addText(caps[l], capFont);
        cap->setDefaultTextColor(kCaptionGray);
        cap->setPos(columnX(l), Margin - 2);
    }

    drawNode(m_root, 0);
}

// ===== 视图缩放控制 =====

void MonitorWidget::applyViewMode()
{
    if (m_fitMode) {
        m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_view->resetTransform();
        m_view->fitInView(m_scene->sceneRect(), Qt::KeepAspectRatio);
    } else {
        m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    }
}

void MonitorWidget::fitWindow()
{
    m_fitMode = true;
    applyViewMode();
}

void MonitorWidget::actualSize()
{
    m_fitMode = false;
    m_view->setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    m_view->resetTransform();
    applyViewMode();
}

void MonitorWidget::zoomIn()
{
    m_fitMode = false;
    applyViewMode();
    m_view->setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    m_view->scale(1.2, 1.2);
}

void MonitorWidget::zoomOut()
{
    m_fitMode = false;
    applyViewMode();
    m_view->setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    m_view->scale(1.0 / 1.2, 1.0 / 1.2);
}

bool MonitorWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view->viewport()) {
        if (event->type() == QEvent::Wheel) {
            auto *w = static_cast<QWheelEvent *>(event);
            m_fitMode = false;
            applyViewMode();
            m_view->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
            const double f = (w->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
            m_view->scale(f, f);
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            fitWindow();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MonitorWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_fitMode && m_shown)
        applyViewMode();   // 适应模式下跟随窗口/分割条变化
}

void MonitorWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_shown) {
        m_shown = true;
        applyViewMode();   // 首次显示时完整适应窗口
    }
}

// ===== 故障信息区 =====

void MonitorWidget::appendFaultMessage(const QString &message)
{
    const QString stamp =
        QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_infoEdit->append(QStringLiteral("[%1] %2").arg(stamp, message));
}

void MonitorWidget::clearFaultMessages()
{
    m_infoEdit->setPlainText(QStringLiteral("当前故障为：无"));
}
