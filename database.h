#ifndef DATABASE_H
#define DATABASE_H

#include <QObject>
#include<QSqlDatabase>//用来链接和打开数据库；
#include<QSqlQuery>//用来真正访问操作数据库
#include<QSqlError>
#include<QDebug>
#include<QDateTime>

class database : public QObject
{
    Q_OBJECT
public:
    explicit database(QObject *parent = nullptr);

signals:

public slots:
    void saveDataToDatabase_value1(const QVector<float>& Values1,const QVector<float>& Values2,const QVector<float>& Values3);
    void initDatabaseThread();
    void saveDataToDatabase_dis(const QVector<float>& Values1,const QVector<float>& Values2,const QVector<float>& Values3);
    void device2saveDataToDatabase(const QVector<float>& Values1,
                                   const QVector<float>& Values2,
                                   const QVector<float>& Values3,
                                   const QVector<float>& Values4);
    void device3saveDataToDatabase(const QVector<float>& Values1,
                                   const QVector<float>& Values2);
private:
    QSqlDatabase db;
};

#endif // DATABASE_H
