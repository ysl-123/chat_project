#ifndef GROUPMODEL_H
#define GROUPMODEL_H

#include "group.hpp"
#include <string>
#include <vector>
using namespace std;

// 维护群组信息的操作接口方法
class GroupModel
{
public:
    // 创建群组
    bool createGroup(Group &group);
    // 加入群组
    bool addGroup(int userid, int groupid, string role);
    // 查询用户所在群组信息
    vector<Group> queryGroups(int userid);
    // 根据指定的groupid查询群组用户id列表，除userid自己，主要用户群聊业务给群组其它成员群发消息
    vector<int> queryGroupUsers(int userid, int groupid);
    // 【新增】存储群消息
    long long saveMessage(int userid, int groupid, string msg, string uuid);
    // 查询群聊历史记录
    vector<string> getGroupHistory(int groupid, long long lastId, int limit);
    bool isInGroup(int userid, int groupid);
    bool groupExists(int groupid);
    // 退出群组
    bool quitGroup(int userid, int groupid);

    void removeUserFromAllGroups(int userid);
    Group query(int id);
};

#endif