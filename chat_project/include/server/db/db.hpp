#ifndef DB_H
#define DB_H

#include <mysql/mysql.h>
#include <string>
#include <muduo/base/Logging.h>
using namespace std;

// 数据库操作类
class MySQL
{
public:
    // 初始化数据库连接
    MySQL();
    // 释放数据库连接资源
    ~MySQL();
  
    // 连接数据库
    bool connect();

    // 更新操作
    bool update(string sql);
 
    // 查询操作
    MYSQL_RES *query(string sql);

    // 获取连接
    MYSQL *getConnection();

    // 【新增 1】获取上一次插入操作生成的自增ID
    long long getInsertId();

    // 【新增 2】获取上一次操作影响的行数 (用于判断 INSERT IGNORE 是否真的插入了)
    unsigned long long getAffectedRows();

private:
    MYSQL *_conn;
};
#endif