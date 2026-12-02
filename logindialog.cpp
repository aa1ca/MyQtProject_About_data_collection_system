#include "logindialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPainter>
#include <QLinearGradient>
#include <QFile>
#include <QTextStream>
#include <QDateTime>

/** 整页深蓝渐变背景：自绘保证铺满窗口任意大小 */
void LoginPage::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    QLinearGradient gradient(0, 0, 0, height());
    gradient.setColorAt(0.0, QColor("#3a7bc8"));   // 顶部亮蓝
    gradient.setColorAt(1.0, QColor("#1c3d6b"));   // 底部深蓝
    painter.fillRect(rect(), gradient);
}

LoginPage::LoginPage(QWidget *parent)
    : QWidget(parent)
{
    // ===== 页面级标题（白色，画在渐变背景上）=====
    auto *titleLabel = new QLabel(QStringLiteral("螺旋压力机数据采集与监测系统"));
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet(QStringLiteral(
        "font-size:28px;font-weight:700;color:#ffffff;letter-spacing:2px;"));

    // // 标题下的装饰线条
    // auto *accentLine = new QFrame;
    // accentLine->setFixedSize(64, 3);
    // accentLine->setStyleSheet(QStringLiteral(
    //     "background:rgba(255,255,255,200);border:none;border-radius:1px;"));

    auto *subLabel = new QLabel(QStringLiteral("数据采集 · 实时监测 · 可靠性分析"));
    subLabel->setAlignment(Qt::AlignCenter);
    subLabel->setStyleSheet(QStringLiteral(
        "color:rgba(255,255,255,210);font-size:14px;letter-spacing:4px;"));

    // ===== 居中白色登录卡片 =====
    auto *card = new QFrame;
    card->setFixedWidth(360);
    // 注意：不使用 QGraphicsDropShadowEffect——与部分显卡驱动/覆盖层
    // （如 NVIDIA ShadowPlay）组合时会导致 Qt6Gui 延迟崩溃（已实测）
    card->setStyleSheet(QStringLiteral(
        "QFrame{background:#ffffff;border-radius:12px;}"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(32, 28, 32, 26);
    cardLayout->setSpacing(12);

    auto *cardTitle = new QLabel(QStringLiteral("用 户 登 录"));
    cardTitle->setAlignment(Qt::AlignCenter);
    cardTitle->setStyleSheet(QStringLiteral(
        "font-size:16px;font-weight:600;color:#1f2329;background:transparent;"));

    const QString editStyle = QStringLiteral(
        "QLineEdit{border:1px solid #d7dbe2;border-radius:6px;padding:8px 10px;"
        "font-size:13px;background:#fafbfc;}"
        "QLineEdit:focus{border:1px solid #2a78d6;background:#ffffff;}");
    m_userNameEdit = new QLineEdit;
    m_userNameEdit->setPlaceholderText(QStringLiteral("用户名"));
    m_userNameEdit->setMinimumHeight(36);
    m_userNameEdit->setStyleSheet(editStyle);

    m_passwordEdit = new QLineEdit;
    m_passwordEdit->setPlaceholderText(QStringLiteral("密码"));
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setMinimumHeight(36);
    m_passwordEdit->setStyleSheet(editStyle);

    auto *loginBtn = new QPushButton(QStringLiteral("登  录"));
    loginBtn->setMinimumHeight(38);
    loginBtn->setCursor(Qt::PointingHandCursor);
    loginBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#2a78d6;color:white;border:none;border-radius:6px;"
        "font-size:14px;font-weight:600;}"
        "QPushButton:hover{background:#256cc4;}"
        "QPushButton:pressed{background:#1f5cb0;}"));

    auto *guestBtn = new QPushButton(QStringLiteral("游客登录"));
    guestBtn->setMinimumHeight(34);
    guestBtn->setCursor(Qt::PointingHandCursor);
    guestBtn->setStyleSheet(QStringLiteral(
        "QPushButton{background:#ffffff;color:#3a404a;border:1px solid #d7dbe2;"
        "border-radius:6px;font-size:13px;}"
        "QPushButton:hover{border-color:#2a78d6;color:#2a78d6;}"));

    m_errorLabel = new QLabel;
    m_errorLabel->setAlignment(Qt::AlignCenter);
    m_errorLabel->setStyleSheet(QStringLiteral(
        "color:#e34948;font-size:12px;background:transparent;"));

    connect(loginBtn, &QPushButton::clicked, this, &LoginPage::tryLogin);
    connect(m_passwordEdit, &QLineEdit::returnPressed, this, &LoginPage::tryLogin);
    connect(m_userNameEdit, &QLineEdit::returnPressed,
            this, [this] { m_passwordEdit->setFocus(); });
    connect(guestBtn, &QPushButton::clicked, this, &LoginPage::guestLogin);

    cardLayout->addWidget(cardTitle);
    cardLayout->addSpacing(4);
    cardLayout->addWidget(m_userNameEdit);
    cardLayout->addWidget(m_passwordEdit);
    cardLayout->addWidget(m_errorLabel);
    cardLayout->addWidget(loginBtn);
    cardLayout->addWidget(guestBtn);

    // ===== 页脚（半透明小字）=====
    auto *footerLabel = new QLabel(QStringLiteral("螺旋压力机数据采集与监测系统 · v1.0"));
    footerLabel->setAlignment(Qt::AlignCenter);
    footerLabel->setStyleSheet(QStringLiteral(
        "color:rgba(255,255,255,110);font-size:11px;"));

    // ===== 整页布局：标题区 / 卡片 / 页脚 垂直分布，卡片水平居中 =====
    auto *centerRow = new QHBoxLayout;
    centerRow->addStretch(1);
    centerRow->addWidget(card);
    centerRow->addStretch(1);

    auto *titleBlock = new QVBoxLayout;
    titleBlock->setSpacing(10);
    titleBlock->addWidget(titleLabel);
    //titleBlock->addWidget(accentLine, 0, Qt::AlignHCenter);
    titleBlock->addWidget(subLabel);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 18);
    outer->addStretch(30);
    outer->addLayout(titleBlock);
    outer->addSpacing(32);
    outer->addLayout(centerRow);
    outer->addStretch(40);
    outer->addWidget(footerLabel);
}

/** 账号密码登录：正确进入，错误卡片内红字提示 */
void LoginPage::tryLogin()
{
    // 固定账号（与原版一致；如需修改用户名/密码只改这两行）
    const QString kUserName = QStringLiteral("螺旋压力机系统");
    const QString kPassword = QStringLiteral("123456");

    const QString userName = m_userNameEdit->text().trimmed();
    const QString password = m_passwordEdit->text();

    if (userName == kUserName && password == kPassword) {
        logLoginEvent(userName, true, false);
        emit loginSucceeded(false);
    } else {
        logLoginEvent(userName.isEmpty() ? QStringLiteral("(空)") : userName,
                      false, false);
        m_errorLabel->setText(QStringLiteral("用户名或密码错误，请重试！"));
        m_passwordEdit->clear();
        m_passwordEdit->setFocus();
    }
}

/** 游客登录：直接进入（记录日志） */
void LoginPage::guestLogin()
{
    logLoginEvent(QStringLiteral("游客"), true, true);
    emit loginSucceeded(true);
}

/** 登录事件写入 login.log（沿用原有文件与格式，游客也记录） */
void LoginPage::logLoginEvent(const QString &username, bool success, bool isGuest)
{
    QFile logFile(QStringLiteral("login.log"));
    if (!logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;
    QTextStream out(&logFile);
    const QString time =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss"));
    out << time << " - 用户 " << username
        << (isGuest ? QStringLiteral(" 游客登录 ") : QStringLiteral(" 登录 "))
        << (success ? QStringLiteral("成功") : QStringLiteral("失败")) << "\n";
}
