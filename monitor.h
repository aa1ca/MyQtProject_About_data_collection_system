#ifndef MONITOR_H
#define MONITOR_H

#include <QWidget>
#include <QColor>
#include <QHash>
#include <QList>
#include <QString>

class QGraphicsScene;
class QGraphicsView;
class QTextEdit;
class QSplitter;
class QStackedWidget;
class QPushButton;
class WeibullWidget;

// 故障树节点
struct FaultNode
{
    QString name;
    QList<FaultNode*> children;
    explicit FaultNode(const QString &text) : name(text) {}
};

// 故障监测页组件：含两个子页面（顶部按钮切换）
//   页1 故障树：上半部分为故障树（可缩放/平移），下半部分为故障信息区，QSplitter 分割
//   页2 健康监测：威布尔可靠性分析（样本手动录入、内置参数估计）
class MonitorWidget : public QWidget
{
    Q_OBJECT
public:
    explicit MonitorWidget(QWidget *parent = nullptr);
    ~MonitorWidget() override;

    // 追加一条故障信息（自动带时间戳）
    void appendFaultMessage(const QString &message);
    void clearFaultMessages();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void zoomIn();
    void zoomOut();
    void actualSize();
    void fitWindow();

private:
    FaultNode *buildFaultData();                       // 构建故障树数据
    void renderTree();                                 // 计算布局并绘制整棵树
    void measureNode(FaultNode *node, int level);      // 测量节点宽度、统计每层列宽
    qreal layoutNode(FaultNode *node, qreal top, int level); // 垂直布局
    void drawNode(FaultNode *node, int level);         // 画卡片+连线
    qreal columnX(int level) const;                    // 每层列的左边缘 x

    
    void applyViewMode();                              // 按当前模式（适应/自由）刷新视图

    QGraphicsScene *m_scene = nullptr;
    QGraphicsView  *m_view  = nullptr;
    QTextEdit      *m_infoEdit = nullptr;
    QSplitter      *m_splitter = nullptr;
    FaultNode      *m_root = nullptr;

    // 双子页切换
    QStackedWidget *m_pages = nullptr;
    QPushButton    *m_btnTreePage = nullptr;
    QPushButton    *m_btnWeibullPage = nullptr;
    WeibullWidget  *m_weibullPage = nullptr;

    QHash<FaultNode*, qreal>  m_centerY;   // 每个节点的垂直中心
    QList<qreal>              m_colWidth;  // 每层列宽（同列等宽，对齐）
    QHash<FaultNode*, QColor> m_color;     // 颜色跟随所属系统
    bool m_fitMode = true;                 // true=始终适应窗口
    bool m_shown = false;

    // 布局参数（单位：像素）——紧凑行距保证默认窗口下整树可见、字体可读
    static constexpr qreal NodeH    = 30.0;  // 卡片高
    static constexpr qreal LeafGap  = 4.0;   // 同一现象下相邻原因间距
    static constexpr qreal GroupGap = 12.0;  // 相邻现象组间距
    static constexpr qreal SysGap   = 20.0;  // 相邻系统组间距
    static constexpr qreal ColGap   = 48.0;  // 列间距（横向连线长度）
    static constexpr qreal Margin   = 12.0;  // 画布边距
    static constexpr qreal CaptionH = 22.0;  // 顶部列标题高度
};

#endif // MONITOR_H

