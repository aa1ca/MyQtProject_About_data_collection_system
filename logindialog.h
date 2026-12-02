#ifndef LOGINDIALOG_H
#define LOGINDIALOG_H

#include <QWidget>

class QLineEdit;
class QLabel;

/**
 * @brief 登录页 —— 主窗口 stackedWidget 的整页封面（不再是独立小对话框）
 *
 * 居中卡片式布局，与主界面风格统一（白色圆角卡片 + 蓝色主按钮）。
 * 三条路径：
 *   账号密码正确 → loginSucceeded(false)
 *   点击游客登录 → loginSucceeded(true)（同时记录日志）
 *   密码错误     → 卡片内红字提示，不进入
 */
class LoginPage : public QWidget
{
    Q_OBJECT
public:
    explicit LoginPage(QWidget *parent = nullptr);

signals:
    /** 登录成功（isGuest=true 表示游客通道），主窗口收到后进入主界面 */
    void loginSucceeded(bool isGuest);

private slots:
    void tryLogin();      // 账号密码登录（密码框回车同）
    void guestLogin();    // 游客登录

protected:
    /** 整页深蓝渐变背景（自绘，保证铺满整个窗口区域） */
    void paintEvent(QPaintEvent *event) override;

private:
    /** 登录事件写入 login.log（沿用原格式，游客也记录） */
    void logLoginEvent(const QString &username, bool success, bool isGuest);

    QLineEdit *m_userNameEdit = nullptr;  ///< 用户名输入框
    QLineEdit *m_passwordEdit = nullptr;  ///< 密码输入框（密文显示）
    QLabel    *m_errorLabel = nullptr;    ///< 错误提示（红字）
};

#endif // LOGINDIALOG_H
