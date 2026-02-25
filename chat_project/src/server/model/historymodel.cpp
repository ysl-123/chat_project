#include "historymodel.hpp"
#include <iostream>

// 保存消息
long long HistoryModel::saveMessage(int userid, int peerid, string uuid, string content)
{
    // 1. 组装 session_id (小的在前，大的在后)
    string sessionId = (userid < peerid) ? 
                       (to_string(userid) + "_" + to_string(peerid)) : 
                       (to_string(peerid) + "_" + to_string(userid));

    // 2. 组装 SQL
    // 注意这里用了 INSERT IGNORE
    char sql[1024] = {0};
   sprintf(sql, "INSERT IGNORE INTO chat_message(client_msg_id, session_id, sender_id, receiver_id, content) VALUES('%s', '%s', %d, %d, '%s')",
            uuid.c_str(), sessionId.c_str(), userid, peerid, content.c_str());
    MySQL mysql;
    if (mysql.connect())
    {
        if (mysql.update(sql))
        {
            // 3. 关键判断
            // 如果受影响行数 > 0，说明插入成功
            if (mysql.getAffectedRows() > 0)
            {
                return mysql.getInsertId(); // 返回生成的 ID
            }
            else
            {
                // 受影响行数 == 0，说明 INSERT IGNORE 忽略了这条记录
                // 这意味着 UUID 冲突了，这是一条重传消息！
                return 0; 
            }
        }
    }
    return -1; // 数据库错误
}

// 查询历史
vector<string> HistoryModel::getHistory(int userid, int peerid, long long lastId, int limit)
{
    string sessionId = (userid < peerid) ? 
                       (to_string(userid) + "_" + to_string(peerid)) : 
                       (to_string(peerid) + "_" + to_string(userid));

    char sql[1024] = {0};
    if (lastId == -1) // 查最新的
    {
       sprintf(sql, "SELECT content FROM chat_message WHERE session_id='%s' ORDER BY id DESC LIMIT %d",
                sessionId.c_str(), limit);
    }
    else // 翻页
    {
       sprintf(sql, "SELECT content FROM chat_message WHERE session_id='%s' AND id < %lld ORDER BY id DESC LIMIT %d",
                sessionId.c_str(), lastId, limit);
    }

    vector<string> vec;
    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                vec.push_back(row[0]);
            }
            mysql_free_result(res); // 别忘了释放资源
        }
    }
    return vec;
}