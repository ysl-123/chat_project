#ifndef HISTORYMODEL_H
#define HISTORYMODEL_H

#include "db.hpp"
#include <string>
#include <vector>

// 历史消息操作类
class HistoryModel
{
public:
    // 存储消息（带防重逻辑）
    // 返回值: 
    // > 0 : 插入成功，返回全局消息ID
    // = 0 : 插入失败（消息重复），说明是重传
    long long saveMessage(int userid, int peerid, string uuid, string content);

    // 查询历史消息（支持翻页）
    // lastId: 当前页面最后一条消息的ID (第一次传 -1)
    // limit:  一次拉多少条
    vector<string> getHistory(int userid, int peerid, long long lastId, int limit);
};

#endif