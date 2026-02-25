#include "db.hpp"


// 数据库配置信息
static string server = "127.0.0.1";
static string user = "root";
static string password = "123456";
static string dbname = "chat";

// 初始化数据库连接
MySQL::MySQL()
{
    _conn = mysql_init(nullptr);
}
// 释放数据库连接资源
MySQL::~MySQL()
{
    if (_conn != nullptr)
        mysql_close(_conn);
}
// 连接数据库
bool MySQL::connect()
{
    MYSQL *p = mysql_real_connect(_conn, server.c_str(), user.c_str(),
                                  password.c_str(), dbname.c_str(), 3306, nullptr, 0);
    if (p != nullptr)
    {
        // 为了支持中文，防止中文输入就乱码
        mysql_query(_conn, "set names utf8mb4");
        LOG_INFO <<"connect mysql success";
    }
    else{
         LOG_INFO <<"connect mysql fail";
    }
    return p;
}
// 更新操作
bool MySQL::update(string sql)
{
    if (mysql_query(_conn, sql.c_str()))
    {
        LOG_INFO << __FILE__ << ":" << __LINE__ << ":"
                 << sql << "更新失败!";
        return false;
    }
    return true;
}
// 查询操作
MYSQL_RES *MySQL::query(string sql)
{
    if (mysql_query(_conn, sql.c_str()))
    {
        LOG_INFO << __FILE__ << ":" << __LINE__ << ":"
                 << sql << "查询失败!";
        return nullptr;
    }
    return mysql_use_result(_conn);
}

 MYSQL *MySQL::getConnection(){
    return _conn;
 }

 long long MySQL::getInsertId()
{
    // mysql_insert_id 返回上一步 INSERT 操作生成的 AUTO_INCREMENT 值
    return mysql_insert_id(_conn);
}

// 【新增 2】获取影响行数
unsigned long long MySQL::getAffectedRows()
{
    // mysql_affected_rows 返回上一步 SQL 影响的行数
    // 对于 INSERT IGNORE：
    // 如果插入成功，返回 1
    // 如果因重复被忽略，返回 0
    return mysql_affected_rows(_conn);
}