#include "groupmodel.hpp"
#include "db.hpp"

// 创建群组
bool GroupModel::createGroup(Group &group)
{
    // 1.组装sql语句
    char sql[1024] = {0};
    sprintf(sql, "insert into allgroup(groupname, groupdesc) values('%s', '%s')",
            group.getName().c_str(), group.getDesc().c_str());

    MySQL mysql;
    if (mysql.connect())
    {
        if (mysql.update(sql))
        {
            //mysql_insert_id就是得到刚刚插入进去递增之后的那一行的id
            group.setId(mysql_insert_id(mysql.getConnection()));
            return true;
        }
    }

    return false;
}

bool GroupModel::addGroup(int userid, int groupid, string role)
{
    // 1.组装sql语句
    char sql[1024] = {0};
    sprintf(sql, "insert into groupuser values(%d, %d, '%s')",
            groupid, userid, role.c_str());

    MySQL mysql;
    if (mysql.connect())
    {
        // mysql.update 返回 true 代表执行成功
        if (mysql.update(sql))
        {
            return true;
        }
    }
    return false;
}

// 查询用户所在群组信息
vector<Group> GroupModel::queryGroups(int userid)
{
    /*
    1. 先根据userid在groupuser表中查询出该用户所属的群组信息
    2. 在根据群组信息，查询属于该群组的所有用户的userid，并且和user表进行多表联合查询，查出用户的详细信息
    */
    char sql[1024] = {0};
    sprintf(sql, "select a.id,a.groupname,a.groupdesc from allgroup a inner join \
         groupuser b on a.id = b.groupid where b.userid=%d",
            userid);

    vector<Group> groupVec;

    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row;
            // 查出userid所有的群组信息
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                Group group;
                group.setId(atoi(row[0]));
                group.setName(row[1]);
                group.setDesc(row[2]);
                groupVec.push_back(group);
            }
            mysql_free_result(res);
        }
    }

    // 查询群组的用户信息
    for (Group &group : groupVec)
    {
        sprintf(sql, "select a.id,a.name,a.state,b.grouprole from user a \
            inner join groupuser b on b.userid = a.id where b.groupid=%d",
                group.getId());

        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                GroupUser user;
                user.setId(atoi(row[0]));
                user.setName(row[1]);
                user.setState(row[2]);
                user.setRole(row[3]);
                group.getUsers().push_back(user);
            }
            mysql_free_result(res);
        }
    }
    return groupVec;
}

// 根据指定的groupid查询群组用户id列表，除userid自己，主要用户群聊业务给群组其它成员群发消息
vector<int> GroupModel::queryGroupUsers(int userid, int groupid)
{
    char sql[1024] = {0};
    sprintf(sql, "select userid from groupuser where groupid = %d and userid != %d", groupid, userid);

    vector<int> idVec;
    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                idVec.push_back(atoi(row[0]));
            }
            mysql_free_result(res);
        }
    }
    return idVec;
}

// groupmodel.cpp

long long GroupModel::saveMessage(int userid, int groupid, string msg, string uuid)
{
    // 1. 组装 SQL
    char sql[4096] = {0};
    sprintf(sql, "INSERT INTO GroupMessage(groupid, userid, content, uuid) VALUES(%d, %d, '%s', '%s')",
            groupid, userid, msg.c_str(), uuid.c_str());

    MySQL mysql;
    if (mysql.connect())
    {
        if (mysql.update(sql))
        {
            // 获取刚刚插入的主键 ID
            return mysql_insert_id(mysql.getConnection());
        }
    }
    return 0; // 插入失败（可能是 UUID 重复）
}

vector<string> GroupModel::getGroupHistory(int groupid, long long lastId, int limit)
{
    char sql[1024] = {0};
    
    if (lastId == -1)
    {
        // 查询最新的 limit 条
        sprintf(sql, "SELECT content FROM GroupMessage WHERE groupid=%d "
                     "ORDER BY id DESC LIMIT %d", groupid, limit);
    }
    else
    {
        // 翻页查询 (id < lastId)
        sprintf(sql, "SELECT content FROM GroupMessage WHERE groupid=%d "
                     "AND id < %lld ORDER BY id DESC LIMIT %d", 
                     groupid, lastId, limit);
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
            mysql_free_result(res);
        }
    }
    return vec;
}

// 判断用户是否已经在群里
bool GroupModel::isInGroup(int userid, int groupid)
{
    char sql[1024] = {0};
    sprintf(sql, "select 1 from groupuser where userid = %d and groupid = %d", userid, groupid);

    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            //int rows = mysql_num_rows(res);
            MYSQL_ROW rows = mysql_fetch_row(res);
            mysql_free_result(res);
            return rows > 0;
        }
    }
    return false;
}

// 查询群组是否存在 (简单查一下 group 表)
// 找到 GroupModel.cpp，替换这个函数
bool GroupModel::groupExists(int groupid)
{
    char sql[1024] = {0};
    // 1. 确保表名和你的数据库一致 (allgroup)
    // 2. 确保字段名和你的数据库一致 (比如 id)
    sprintf(sql, "select * from allgroup where id = %d", groupid);
    LOG_INFO << "调试：生成的 SQL 语句是: " << sql;
    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            //int rows = mysql_num_rows(res);
            MYSQL_ROW rows = mysql_fetch_row(res);
            mysql_free_result(res);
            LOG_INFO << "查询成功，群组是否存在: " << (rows > 0); // 打印查询结果
            return rows > 0;
        }
    }
   
    return false;
}

// groupmodel.cpp
bool GroupModel::quitGroup(int userid, int groupid)
{
    char sql[1024] = {0};
    bool isGroupDissolved = false; // 标记群是否被解散

    MySQL mysql;
    if (mysql.connect())
    {
        // 1. 【删人】先从 GroupUser 表中删除该用户
        // 注意：表名按照你之前的约定是 GroupUser
        sprintf(sql, "delete from groupuser where userid=%d and groupid=%d", userid, groupid);
        
        if (mysql.update(sql))
        {
            // 2. 【查人】删除成功后，检查该群是否还有其他人
            memset(sql, 0, sizeof(sql));
            sprintf(sql, "select count(*) from groupuser where groupid=%d", groupid);
            
            MYSQL_RES *res = mysql.query(sql);
            if (res != nullptr)
            {
                MYSQL_ROW row = mysql_fetch_row(res);
                if (row != nullptr)
                {
                    int count = atoi(row[0]);
                    mysql_free_result(res); // 此时已经拿到 count，立刻释放资源

                    // 3. 【判断】如果群里没人了 (count == 0)，说明群解散了
                    if (count == 0)
                    {
                        isGroupDissolved = true;

                        // 3.1 删除群的基本信息 (AllGroup)
                        memset(sql, 0, sizeof(sql));
                        sprintf(sql, "delete from allgroup where id=%d", groupid);
                        mysql.update(sql);

                        // 3.2 【新增】删除该群的所有历史消息 (GroupMessage)
                        // 这就是你刚刚给我的那个表
                        memset(sql, 0, sizeof(sql));
                        sprintf(sql, "delete from GroupMessage where groupid=%d", groupid);
                        mysql.update(sql);
                    }
                }
                else
                {
                     mysql_free_result(res);
                }
            }
        }
    }
    
    return isGroupDissolved;
}

void GroupModel::removeUserFromAllGroups(int userid) {
    char sql[1024] = {0};
    sprintf(sql, "delete from groupuser where userid = %d", userid);
    
    MySQL mysql;
    if (mysql.connect()) {
        mysql.update(sql);
    }
}

Group GroupModel::query(int id)
{
    char sql[1024] = {0};
    sprintf(sql, "select id, groupname, groupdesc from allgroup where id = %d", id);

    MySQL mysql;
    if (mysql.connect())
    {
        MYSQL_RES *res = mysql.query(sql);
        if (res != nullptr)
        {
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row != nullptr)
            {
                Group group;
                group.setId(atoi(row[0]));
                group.setName(row[1]);
                group.setDesc(row[2]);
                mysql_free_result(res);
                return group;
            }
            mysql_free_result(res);
        }
    }
    return Group();
}