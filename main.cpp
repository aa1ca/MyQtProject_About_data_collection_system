#include "mainwindow.h"
#include <QApplication>
#include <QFont>

/**
 * @brief 程序入口
 *
 * 主窗口直接启动并显示登录封面页（整页登录，不再是独立对话框），
 * 登录成功或游客登录后进入主界面；设备/数据库线程随主窗口构造启动。
 */
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    // 全局字体回退链：Windows 用微软雅黑，麒麟/Linux 自动落到 Noto/文泉驿
    QFont appFont = app.font();
    appFont.setFamilies({"Microsoft YaHei", "Noto Sans CJK SC", "WenQuanYi Micro Hei"});
    app.setFont(appFont);

    MainWindow mainWindow;
    mainWindow.show();

    return app.exec();
}
