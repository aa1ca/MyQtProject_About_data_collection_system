#include "database.h"

database::database(QObject *parent)
    : QObject{parent}
{

}

void database::saveDataToDatabase_value1(const QVector<float> &Values1,const QVector<float> &Values2,const QVector<float> &Values3)
{
    if (Values1.isEmpty())
        return;

    QString tableName = "滑块速度数据";
    // 把2000个数据拼成字符串
    QStringList list1,list2,list3;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    for (float f : Values3) {
        list3 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    QString dataStr3 = list3.join(",");

    // 当前时间
    QString timeStr = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query;
    query.prepare("INSERT INTO " + tableName + " (时间,滑块速度1,滑块速度2,滑块速度3) "
                  "VALUES (?, ?,?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);
    query.addBindValue(dataStr3);

    if (!query.exec()) {
        qDebug() << "保存失败：" << query.lastError().text();
    } else {
        //qDebug() << "2000条数据保存成功！";
    }
}

void database::initDatabaseThread()
{
    // 加载 SQL Server 数据库驱动
    db = QSqlDatabase::addDatabase("QODBC", "threadDB");

    // 设置数据库连接参数
    QString dsn = QString("DRIVER={ODBC Driver 17 for SQL Server};"
                          "SERVER=LAPTOP-3JHOOB7E;"
                          "DATABASE=datatest;"
                          "UID=sa;"
                          "PWD=123456789;");
    db.setDatabaseName(dsn);

    if (!db.open())
    {
        qDebug() << "无法打开数据库: " << db.lastError().text();
        return;
    }

    // 创建数据表
    QSqlQuery query(db);;


    // 创建滑块速度数据表
    if (!query.exec("CREATE TABLE [滑块速度数据] ("
                    "[时间] NVARCHAR(50), "
                    "[滑块速度1] NVARCHAR(max),"
                    "[滑块速度2] NVARCHAR(max),"
                    "[滑块速度3] NVARCHAR(max))"))
    {
        //qDebug() << "创建滑块速度数据表失败: " << query.lastError().text();
    }

    // 创建滑块位移数据表
    if (!query.exec("CREATE TABLE [滑块位移数据] ("
                    "[时间] NVARCHAR(50), "
                    "[滑块位移1] NVARCHAR(max),"
                    "[滑块位移2] NVARCHAR(max),"
                    "[滑块位移3] NVARCHAR(max))"))
    {
        //qDebug() << "创建滑块位移数据表失败: " << query.lastError().text();
    }

    // 创建打击力数据表
    if (!query.exec("CREATE TABLE [打击力数据] ("
                    "[时间] NVARCHAR(50), "
                    "[打击力1] NVARCHAR(max),"
                    "[打击力2] NVARCHAR(max),"
                    "[打击力3] NVARCHAR(max),"
                    "[打击力4] NVARCHAR(max))"))
    {
        //qDebug() << "创建打击力数据表失败: " << query.lastError().text();
    }

    // 创建电机振动数据表
    if (!query.exec("CREATE TABLE [电机振动数据] ("
                    "[时间] NVARCHAR(50), "
                    "[电机振动1] NVARCHAR(max),"
                    "[电机振动2] NVARCHAR(max))"))
    {
        //qDebug() << "创建电机振动数据表失败: " << query.lastError().text();
    }
}

void database::saveDataToDatabase_dis(const QVector<float> &Values1, const QVector<float> &Values2, const QVector<float> &Values3)
{
    if (Values1.isEmpty())
        return;

    QString tableName = "滑块位移数据";
    // 把2000个数据拼成字符串
    QStringList list1,list2,list3;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    for (float f : Values3) {
        list3 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    QString dataStr3 = list3.join(",");

    // 当前时间
    QString timeStr = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query(db);
    query.prepare("INSERT INTO " + tableName + " (时间,滑块位移1,滑块位移2,滑块位移3) "
                                               "VALUES (?, ?,?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);
    query.addBindValue(dataStr3);

    if (!query.exec()) {
        qDebug() << "保存失败：" << query.lastError().text();
    } else {
        //qDebug() << "2000条数据保存成功！";
    }
}

void database::device2saveDataToDatabase(const QVector<float> &Values1, const QVector<float> &Values2, const QVector<float> &Values3, const QVector<float> &Values4)
{
    if (Values1.isEmpty())
        return;

    QString tableName = "打击力数据";
    // 把2000个数据拼成字符串
    QStringList list1,list2,list3,list4;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    for (float f : Values3) {
        list3 << QString::number(f);
    }
    for (float f : Values4) {
        list4 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    QString dataStr3 = list3.join(",");
    QString dataStr4 = list4.join(",");
    // 当前时间
    QString timeStr = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query(db);
    query.prepare("INSERT INTO " + tableName + " (时间,打击力1,打击力2,打击力3,打击力4) "
                                               "VALUES (?, ?,?,?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);
    query.addBindValue(dataStr3);
    query.addBindValue(dataStr4);

    if (!query.exec()) {
        qDebug() << "保存失败：" << query.lastError().text();
    } else {
        //qDebug() << "2000条数据保存成功！";
    }
}

void database::device3saveDataToDatabase(const QVector<float> &Values1, const QVector<float> &Values2)
{
    if (Values1.isEmpty())
        return;

    QString tableName = "电机振动数据";

    QStringList list1,list2;
    for (float f : Values1) {
        list1 << QString::number(f);
    }
    for (float f : Values2) {
        list2 << QString::number(f);
    }
    QString dataStr1 = list1.join(",");
    QString dataStr2 = list2.join(",");
    // 当前时间
    QString timeStr = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // 插入数据库
    QSqlQuery query(db);
    query.prepare("INSERT INTO " + tableName + " (时间,电机振动1,电机振动2) "
                                               "VALUES (?, ?,?)");
    query.addBindValue(timeStr);
    query.addBindValue(dataStr1);
    query.addBindValue(dataStr2);

    if (!query.exec()) {
        qDebug() << "保存失败：" << query.lastError().text();
    } else {
        //qDebug() << "2000条数据保存成功！";
    }
}
