#include "friendmodel.hpp"
#include "db.hpp"

// 添加好友关系
bool FriendModel::insert(int userid, int friendid)
{
    // 1.组装sql语句
    char sql[1024] = {0};
    sprintf(sql, "insert into friend values(%d, %d)", userid, friendid);

    MySQL mysql;
    if (mysql.connect())
    {
        return mysql.update(sql);
    }
    return false; // 连接都没连上，肯定失败
}

// 返回用户好友列表
vector<User> FriendModel::query(int userid)
{
        // 1.组装sql语句
    char sql[1024] = {0};
    sprintf(sql, "select a.id,a.name,a.state from user a inner join friend b on b.friendid = a.id where b.userid = %d", userid);

    vector<User> vec;
    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            // 把userid用户的所有好友信息放入vec中返回
            MYSQL_ROW row;
            while((row = mysql_fetch_row(res)) != nullptr)
            {
                User user;
                user.setId(atoi(row[0]));
                user.setName(row[1]);
                user.setState(row[2]);
                vec.push_back(user);
            }
            mysql_free_result(res);
            return vec;
        }
    }
    return vec;
}

// 检查两个人是否已经是好友关系
// 返回 true: 是好友; false: 不是
bool FriendModel::isFriend(int userid, int friendid)
{
    char sql[1024] = {0};
    sprintf(sql, "select 1 from friend where userid = %d and friendid = %d", userid, friendid);

    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            // ✅ 新代码：直接尝试获取一行
            MYSQL_ROW row = mysql_fetch_row(res);
            
            // 如果 row 不为空，说明查到了数据 -> 是好友
            // 如果 row 为空，说明查不到数据 -> 不是好友
            bool is_friend = (row != nullptr);

            // 【非常重要】
            // 对于 mysql_use_result，必须调用 free_result 
            // 这不仅释放内存，还会告诉服务器“我读完了”，从而释放连接锁
            mysql_free_result(res);
            
            return is_friend;
        }
        // 如果 query 返回 null，也要打日志，可能是 SQL 语法错
        LOG_INFO << "isFriend query failed: " << sql;
    }
    else
    {
        // 🚨 就在这里！如果连接失败，你必须知道！
        LOG_ERROR << "isFriend mysql connect failed!"; 
        // 甚至可以在这里抛出异常，或者让函数返回 int (-1 error, 0 no, 1 yes)
    }
    
    return false;
}

// FriendModel.cpp
bool FriendModel::deleteFriend(int userid, int friendid)
{
    // 删除好友关系：为了彻底断绝，我们删除双向关系
    char sql[1024] = {0};
    sprintf(sql, "delete from friend where (userid=%d and friendid=%d) or (userid=%d and friendid=%d)", 
        userid, friendid, friendid, userid);

    MySQL mysql;
    if (mysql.connect())
    {
        // mysql.update 通常会返回 bool (成功true/失败false)
        // 直接把它返回给调用者
        if (mysql.update(sql))
        {
            return true; // 删除成功
        }
    }
    
    // 连接失败，或者 update 语句执行出错
    return false; 
}

void FriendModel::removeAllRelation(int userid) {
    char sql[1024] = {0};
    // 逻辑：删除 userid 是我，或者 friendid 是我的所有记录
    sprintf(sql, "delete from friend where userid = %d or friendid = %d", userid, userid);
    
    MySQL mysql;
    if (mysql.connect()) {
        mysql.update(sql);
    }
}