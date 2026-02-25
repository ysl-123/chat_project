#include "chatservice.hpp"
#include "public.hpp"
#include "map"
#include <string>

#include <muduo/base/Logging.h>
using namespace muduo;
using namespace std;

// 获取单例对象的接口函数
ChatService *ChatService::instance()
{
    static ChatService service;
    return &service;
}

// 【新增】实现 WebSocket 打包发送
void ChatService::sendWsResponse(const TcpConnectionPtr &conn, string msg)
{
    Buffer sendBuf;
    // 0x81 = 1000 0001 (FIN=1, Opcode=1 文本帧)
    sendBuf.appendInt8(0x81);

    // WebSocket 长度处理
    if (msg.size() < 126)
    {
        sendBuf.appendInt8(msg.size());
    }
    else
    {
        // 如果长度 >= 126 且 < 65536
        sendBuf.appendInt8(126);
        // 转换为网络字节序 (大端)
        uint16_t len = htons((uint16_t)msg.size());
        sendBuf.append(&len, 2);
    }

    // 写入 JSON 字符串
    sendBuf.append(msg);

    // 通过 TCP 发送
    conn->send(&sendBuf);
}

// 注册消息以及对应的Handler回调操作
ChatService::ChatService()
{
    _msgHandlerMap.insert({LOGIN_MSG, std::bind(&ChatService::login, this, _1, _2, _3)});
    _msgHandlerMap.insert({REG_MSG, std::bind(&ChatService::reg, this, _1, _2, _3)});
    _msgHandlerMap.insert({LOGINOUT_MSG, std::bind(&ChatService::loginout, this, _1, _2, _3)});
    _msgHandlerMap.insert({ONE_CHAT_MSG, std::bind(&ChatService::oneChat, this, _1, _2, _3)});
    _msgHandlerMap.insert({ADD_FRIEND_MSG, std::bind(&ChatService::addFriend, this, _1, _2, _3)});

    // 群组业务管理相关事件处理回调注册
    _msgHandlerMap.insert({CREATE_GROUP_MSG, std::bind(&ChatService::createGroup, this, _1, _2, _3)});
    _msgHandlerMap.insert({ADD_GROUP_MSG, std::bind(&ChatService::addGroup, this, _1, _2, _3)});
    _msgHandlerMap.insert({GROUP_CHAT_MSG, std::bind(&ChatService::groupChat, this, _1, _2, _3)});
    
    // 【新增 2】注册获取历史消息的回调 (需要在 public.hpp 定义 GET_HISTORY_MSG)
    _msgHandlerMap.insert({GET_HISTORY_MSG, std::bind(&ChatService::getHistory, this, _1, _2, _3)});

    // ... 其他回调 ...
    _msgHandlerMap.insert({QUIT_GROUP_MSG, std::bind(&ChatService::quitGroup, this, _1, _2, _3)});
     _msgHandlerMap.insert({DELETE_FRIEND_MSG, std::bind(&ChatService::deleteFriend, this, _1, _2, _3)});
     _msgHandlerMap.insert({DELETE_USER_REQ, std::bind(&ChatService::handleDeleteUser, this, _1, _2, _3)});
    // 连接redis服务器
    if (_redis.connect())
    {
        // 设置上报消息的回调
        _redis.init_notify_handler(std::bind(&ChatService::handleRedisSubscribeMessage, this, _1, _2));
    }
}

// 服务器异常，业务重置方法
void ChatService::reset()
{
    // 把online状态的用户，设置成offline
    _userModel.resetState();
}

MsgHandler ChatService::getHandler(int msgid)
{
    // 记录错误日志，msgid没有对应的事件处理回调
    auto it = _msgHandlerMap.find(msgid);
    if (it == _msgHandlerMap.end())
    {
        // 返回一个默认的处理器，空操作
        return [=](const TcpConnectionPtr &conn, json &js, Timestamp)
        {
            LOG_ERROR << "msgid:" << msgid << " can not find handler!";
        };
    }
    else
    {
        return _msgHandlerMap[msgid];
    }
}

// 处理登录业务
void ChatService::login(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int id = js["id"].get<int>();
    string pwd = js["password"];

    User user = _userModel.query(id);
    if (user.getId() == id && user.getPwd() == pwd)
    {

        if (user.getState() == "online")
        {
            // 登录失败
            json response;
            response["msgid"] = LOGIN_MSG_ACK;
            response["errno"] = 2;
            response["errmsg"] = "this account is using, input another!";
            sendWsResponse(conn, response.dump());
        }

        else
        {
            // 登录成功，记录用户连接信息
            {
                lock_guard<mutex> lock(_connMutex);
                _userConnMap.insert({id, conn});
            }

            // id用户登录成功后，向redis订阅channel(id)
            _redis.subscribe(id);

            // 登录成功，更新用户状态信息state
            user.setState("online");
            _userModel.updateState(user);
            json response;
            response["msgid"] = LOGIN_MSG_ACK;
            response["errno"] = 0;
            response["id"] = user.getId();
            response["name"] = user.getName();
            // 查询用户是否有离线消息
            vector<string> vec = _offlineMsgModel.query(id);
            if (!vec.empty())
            {
                response["offlinemsg"] = vec;
                // 读取该用户的离线消息后，把该用户的所有离线消息删除掉
                _offlineMsgModel.remove(id);
            }
            // 查询该用户的好友信息并返回
            vector<User> userVec = _friendModel.query(id);
            if (!userVec.empty())
            {
                vector<string> vec2;
                for (User &user : userVec)
                {
                    json js;
                    js["id"] = user.getId();
                    js["name"] = user.getName();
                    js["state"] = user.getState();
                    vec2.push_back(js.dump());
                }
                response["friends"] = vec2;
            }

            // 查询用户的群组信息
            vector<Group> groupuserVec = _groupModel.queryGroups(id);
            if (!groupuserVec.empty())
            {
                // group:[{groupid:[xxx, xxx, xxx, xxx]}]
                vector<string> groupV;
                for (Group &group : groupuserVec)
                {
                    json grpjson;
                    grpjson["id"] = group.getId();
                    grpjson["groupname"] = group.getName();
                    grpjson["groupdesc"] = group.getDesc();
                    vector<string> userV;
                    for (GroupUser &user : group.getUsers())
                    {
                        json js;
                        js["id"] = user.getId();
                        js["name"] = user.getName();
                        js["state"] = user.getState();
                        js["role"] = user.getRole();
                        userV.push_back(js.dump());
                    }
                    grpjson["users"] = userV;
                    groupV.push_back(grpjson.dump());
                }

                response["groups"] = groupV;
            }
            sendWsResponse(conn, response.dump());
        }
    }
    else
    {
        // 登录失败
        json response;
        response["msgid"] = LOGIN_MSG_ACK;
        response["errno"] = 1;
        response["errmsg"] = "id or password is invalid!";
        sendWsResponse(conn, response.dump());
    }
}

// 处理注册业务
void ChatService::reg(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    string name = js["name"];
    string pwd = js["password"];

    User user;
    user.setName(name);
    user.setPwd(pwd);
    bool state = _userModel.insert(user);
    if (state)
    {
        // 注册成功
        json response;
        response["msgid"] = REG_MSG_ACK;
        response["errno"] = 0;
        response["id"] = user.getId();
        sendWsResponse(conn, response.dump());
    }
    else
    {
        // 注册失败
        json response;
        response["msgid"] = REG_MSG_ACK;
        response["errno"] = 1;
        sendWsResponse(conn, response.dump());
    }
}

// 处理注销业务
void ChatService::loginout(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();

    {
        lock_guard<mutex> lock(_connMutex);
        auto it = _userConnMap.find(userid);
        if (it != _userConnMap.end())
        {
            _userConnMap.erase(it);
        }
    }
    _redis.unsubscribe(userid);
    User user(userid, "", "", "offline");
    _userModel.updateState(user);
}

void ChatService::clientCloseException(const TcpConnectionPtr &conn)
{
    User user;
    {
        lock_guard<mutex> lock(_connMutex);
        for (auto it = _userConnMap.begin(); it != _userConnMap.end(); ++it)
        {
            if (it->second == conn)
            {
                user.setId(it->first);
                _userConnMap.erase(it);
                break;
            }
        }
    }

    _redis.unsubscribe(user.getId());

    if (user.getId() != -1)
    {
        user.setState("offline");
        _userModel.updateState(user);
        LOG_INFO << "用户 " << user.getId() << " 异常下线（刷新或关闭）";
    }
}

// ===========================================
// 【核心修改】单聊消息
// ===========================================
void ChatService::oneChat(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int toid = js["toid"].get<int>();
    
    // 获取前端传来的 uuid (用于防重)
    string uuid = "";
    if (js.contains("uuid")) {
        uuid = js["uuid"];
    }

    // ======================================================
    // Step 1: 【持久化】先落地 MySQL
    // ======================================================
    // 注意：存入数据库的是原始消息，还是带ID的消息？通常存原始数据，ID由数据库生成。
    // 这里我们存原始的 js.dump()
    long long globalMsgId = 0;
    if (!uuid.empty()) 
    {
        // saveMessage 返回生成的自增主键 ID
        globalMsgId = _historyModel.saveMessage(userid, toid, uuid, js.dump());

        // 返回 0 说明 UUID 重复，是重传消息
        if (globalMsgId == 0)
        {
            LOG_INFO << "拦截到重复消息, UUID: " << uuid;
            // 仅回 ACK，不转发
            json ack;
            ack["msgid"] = CHAT_MSG_ACK; 
            ack["uuid"] = uuid;
            ack["errno"] = 0;
            sendWsResponse(conn, ack.dump());
            return; 
        }
        else if (globalMsgId < 0)
        {
            json response;
            response["msgid"] = CHAT_MSG_ACK; // 还是用 ACK 类型
            response["errno"] = 1;            // 1 表示错误
            response["errmsg"] = "DB Save Error"; 
            sendWsResponse(conn, response.dump());
            return; // 阻断，不转发
        }
    }
     
    // 生成包含 ID 的新 JSON 字符串
    string msgToSend = js.dump(); 

    // ======================================================
    // Step 3: 【缓存】存入 Redis (存的是 msgToSend)
    // ======================================================
    // Key: chat_history:小ID_大ID
    string cacheKey = "chat_history:" + (userid < toid ? 
                      (to_string(userid) + "_" + to_string(toid)) : 
                      (to_string(toid) + "_" + to_string(userid)));
    
    // 存入带有 ID 的 JSON
    _redis.lpush(cacheKey, msgToSend);
    _redis.ltrim(cacheKey, 0, 19); // 只留最近20条

    // ======================================================
    // Step 4: 发送 ACK 给发送者
    // ======================================================
    if (!uuid.empty()) 
    {
        json ack;
        ack["msgid"] = CHAT_MSG_ACK; 
        ack["uuid"] = uuid;
        ack["errno"] = 0;
        ack["msg_store_id"] = globalMsgId; // 返回给发送者
        sendWsResponse(conn, ack.dump()); 
    }

    // ======================================================
    // Step 5: 转发消息给接收者 (转发的是 msgToSend)
    // ======================================================
    {
        lock_guard<mutex> lock(_connMutex);
        auto it = _userConnMap.find(toid);
        if (it != _userConnMap.end())
        {
            // 用户在线，直接转发带 ID 的消息
            sendWsResponse(it->second, msgToSend);
            return;
        }
    }

    // 查询 Redis (跨服务器转发)
    User user = _userModel.query(toid);
    if (user.getState() == "online")
    {
        _redis.publish(toid, msgToSend);
        return;
    }

    // 对方离线 -> 存离线消息 (存带 ID 的)
    _offlineMsgModel.insert(toid, msgToSend);
}
// 处理拉取历史消息请求
// 前端请求示例: 
// 1. 刚点开窗口: { "id":1, "peerid":2, "limit":20, "last_id": -1 }  -> 查 Redis
// 2. 向上滚动:   { "id":1, "peerid":2, "limit":20, "last_id": 10086 } -> 查 MySQL (找比10086小的)
// chatservice.cpp

// 处理拉取历史消息请求
// 支持：单聊/群聊、Redis缓存热读、MySQL冷读翻页
void ChatService::getHistory(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    
    // 1. 解析基础参数
    // last_id: -1 代表拉取最新消息；>0 代表拉取比这个ID小的历史消息
    long long lastId = js.contains("last_id") ? js["last_id"].get<long long>() : -1;
    // limit: 单次拉取的条数，默认20
    int limit = js.contains("limit") ? js["limit"].get<int>() : 20;

    // 2. 判断业务类型 (单聊 vs 群聊) 并生成 Redis Key
    // 约定：如果有 groupid 且不为0，则是群聊
    bool isGroup = js.contains("groupid") && (js["groupid"].get<int>() != 0);
    
    int peerid = 0;  // 对方ID (单聊用)
    int groupid = 0; // 群ID (群聊用)
    string cacheKey = "";

    if (isGroup) 
    {
        groupid = js["groupid"].get<int>();
        // 群聊 Key 格式: group_history:101
        cacheKey = "group_history:" + to_string(groupid);
    } 
    else 
    {
        if (js.contains("peerid")) {
            peerid = js["peerid"].get<int>();
            // 单聊 Key 格式: chat_history:小ID_大ID (保证双方Key一致)
            cacheKey = "chat_history:" + (userid < peerid ? 
                       (to_string(userid) + "_" + to_string(peerid)) : 
                       (to_string(peerid) + "_" + to_string(userid)));
        } else {
            // 异常保护：单聊没传 peerid
            LOG_ERROR << "getHistory error: peerid not found for 1v1 chat";
            return; 
        }
    }

    vector<string> historyVec;

    // =======================================================
    // 核心策略：热数据 (Redis) vs 冷数据 (MySQL)
    // =======================================================

    // 【场景 A】：用户请求最新消息 (lastId == -1)
    // 优先查 Redis 缓存
    if (lastId == -1)
    {
        // 从 Redis List 拉取前 limit 条
        // 注意：index 0 是最新的
        historyVec = _redis.lrange(cacheKey, 0, limit - 1);

        if (!historyVec.empty())
        {
            LOG_INFO << "Hit Redis Cache! Key: " << cacheKey << " size: " << historyVec.size();
            std::reverse(historyVec.begin(), historyVec.end());
        }
        else
        {
            // Redis 未命中 (可能是缓存过期、服务刚重启、或本身就没聊天记录)
            // 降级查询 MySQL
            LOG_INFO << "Redis Miss! Fallback to MySQL. Key: " << cacheKey;
            
            if (isGroup) {
                // 查询群聊表 (需要 GroupModel 提供支持)
                historyVec = _groupModel.getGroupHistory(groupid, -1, limit);
            } else {
                // 查询单聊表
                historyVec = _historyModel.getHistory(userid, peerid, -1, limit);
            }
        }
    }
    // 【场景 B】：用户请求更早的历史消息 (翻页)
    // Redis 里只有最新的20条，翻页肯定要查数据库，直接跳过 Redis
    else
    {
        LOG_INFO << "Load Old History from MySQL. lastId: " << lastId;
        
        if (isGroup) {
            historyVec = _groupModel.getGroupHistory(groupid, lastId, limit);
        } else {
            historyVec = _historyModel.getHistory(userid, peerid, lastId, limit);
        }
    }

    // =======================================================
    // 3. 构建响应
    // =======================================================
    json response;
    response["msgid"] = GET_HISTORY_ACK; 
    response["errno"] = 0;
    
    // 把上下文ID传回去，方便前端归档
    if (isGroup) {
        response["groupid"] = groupid;
    } else {
        response["peerid"] = peerid;
    }
    
    response["history"] = historyVec; // 这是一个 json string 数组

    sendWsResponse(conn, response.dump());
}
// 处理添加好友业务
void ChatService::addFriend(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int friendid = js["friendid"].get<int>();

    json response;
    response["msgid"] = ADD_FRIEND_ACK;
    response["id"] = userid; // 回显一下是谁发的请求
    response["friendid"] = friendid;

    // ==========================================
    // 1. 【校验】不能添加自己
    // ==========================================
    if (userid == friendid)
    {
        response["errno"] = 1; 
        response["errmsg"] = "无法添加自己为好友";
        sendWsResponse(conn, response.dump());
        return; 
    }

    // ==========================================
    // 2. 【校验】检查目标用户是否存在
    // ==========================================
    // 必须先查一下这个 friendid 是否在 user 表里
    User userFriend = _userModel.query(friendid);
    if (userFriend.getId() == -1) // 假设 query 失败返回 id 为 -1
    {
        response["errno"] = 2; 
        response["errmsg"] = "该用户不存在";
        sendWsResponse(conn, response.dump());
        return;
    }

    // ==========================================
    // 3. 【校验】检查是否已经是好友 (去重)
    // ==========================================
    if (_friendModel.isFriend(userid, friendid))
    {
        response["errno"] = 3; 
        response["errmsg"] = "对方已经是您的好友，请勿重复添加";
        sendWsResponse(conn, response.dump());
        return;
    }

    // ==========================================
    // 4. 【执行】写入数据库 (双向好友)
    // ==========================================
    // 事务处理：理论上这里应该用事务，保证两条都成功。
    // 简单实现：直接插入两条。
    _friendModel.insert(userid, friendid);
    _friendModel.insert(friendid, userid);

    // ==========================================
    // 5. 【通知】告诉发起者：添加成功
    // ==========================================
    response["errno"] = 0;
    response["errmsg"] = "添加好友成功";
    // 顺便把好友的详细信息返回给发起者，方便前端立刻刷新列表
    response["friend_name"] = userFriend.getName(); 
    sendWsResponse(conn, response.dump());

    // ==========================================
    // 6. 【推送】告诉被添加者：你有个新朋友
    // ==========================================
    User userSelf = _userModel.query(userid);
    
    json responseToFriend;
    responseToFriend["msgid"] = ADD_FRIEND_ACK; // 或者专门定义一个 NEW_FRIEND_NOTIFY
    responseToFriend["id"] = userid;            // 新朋友的ID
    responseToFriend["name"] = userSelf.getName(); // 新朋友的名字
    responseToFriend["errno"] = 0;
    responseToFriend["errmsg"] = "用户 " + userSelf.getName() + " 添加你为好友";

    // 查找对方是否在线
    {
        std::lock_guard<std::mutex> lock(_connMutex);
        auto it = _userConnMap.find(friendid);

        if (it != _userConnMap.end())
        {
            // 对方在线（在当前服务器），直接推送
            sendWsResponse(it->second, responseToFriend.dump());
        }
        else
        {
            // 对方不在线（或在其他服务器），通过 Redis 发布订阅推送
            // 如果是单机服务，这里其实可以省略，或者存离线消息
            _redis.publish(friendid, responseToFriend.dump());
        }
    }
}

void ChatService::createGroup(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    string name = js["groupname"];
    string desc = js["groupdesc"];

    json response;
    response["msgid"] = CREATE_GROUP_ACK;

    // ==========================================
    // 1. 【校验】群名称不能为空
    // ==========================================
    if (name.empty())
    {
        response["errno"] = 1;
        response["errmsg"] = "群名称不能为空";
        sendWsResponse(conn, response.dump());
        return;
    }

    // ==========================================
    // 2. 【执行】创建群组
    // ==========================================
    Group group(-1, name, desc);
    if (_groupModel.createGroup(group))
    {
        // 创建成功后，自动把创建者加入群组，身份为 creator
        // 这里不需要查重，因为群是全新的
        _groupModel.addGroup(userid, group.getId(), "creator");

        response["id"] = group.getId(); // 返回新生成的群ID
        response["groupname"] = name;
        response["errno"] = 0;
        response["errmsg"] = "创建群组成功";
    }
    else
    {
        response["errno"] = 2;
        response["errmsg"] = "创建群组失败";
    }

    sendWsResponse(conn, response.dump());
}

// 加入群组业务
// 加入群组业务
void ChatService::addGroup(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int groupid = js["groupid"].get<int>();

    json response;
    response["msgid"] = ADD_GROUP_ACK;
    response["groupid"] = groupid;
    response["id"] = userid;

    // ==========================================
    // 1. 【校验】群组是否存在
    // ==========================================
    // 防止加入一个不存在的群 ID
    if (!_groupModel.groupExists(groupid))
    {
        response["errno"] = 1;
        response["errmsg"] = "该群组不存在";
        sendWsResponse(conn, response.dump());
        return;
    }

    // ==========================================
    // 2. 【校验】是否已经在群里 (防重复)
    // ==========================================
    // 防止同一个用户重复加入同一个群
    if (_groupModel.isInGroup(userid, groupid))
    {
        response["errno"] = 2;
        response["errmsg"] = "用户已在此群组中，请勿重复加入";
        sendWsResponse(conn, response.dump());
        return;
    }

    // ==========================================
    // 3. 【执行】正式加入
    // ==========================================
    // 注意：addGroup 在 Model 层最好也返回 bool，表示数据库插入是否成功
    bool state = _groupModel.addGroup(userid, groupid, "normal");
    if (state)
    {
        response["errno"] = 0;
        response["errmsg"] = "加入群组成功";

        Group group = _groupModel.query(groupid);
        response["groupname"] = group.getName();
        
    }
    else
    {
        response["errno"] = 3;
        response["errmsg"] = "加入群组失败，系统内部错误";
    }

    sendWsResponse(conn, response.dump());
}
// chatservice.cpp

void ChatService::groupChat(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int groupid = js["groupid"].get<int>();
    
    string uuid = "";
    if (js.contains("uuid")) uuid = js["uuid"];

    vector<int> useridVec = _groupModel.queryGroupUsers(userid, groupid);

    // 1. 存 MySQL
    long long globalMsgId = 0;
    if (!uuid.empty())
    {
        // 需要 GroupModel 支持 saveMessage
        globalMsgId = _groupModel.saveMessage(userid, groupid, js.dump(), uuid);
        
        if (globalMsgId == 0)
        {
            json ack;
            ack["msgid"] = CHAT_MSG_ACK; 
            ack["uuid"] = uuid;
            ack["errno"] = 0;
            sendWsResponse(conn, ack.dump());
            return; 
        }
        else if (globalMsgId < 0)
        {
            json response;
            response["msgid"] = CHAT_MSG_ACK; // 还是用 ACK 类型
            response["errno"] = 1;            // 1 表示错误
            response["errmsg"] = "DB Save Error"; 
            sendWsResponse(conn, response.dump());
            return; // 阻断，不转发
        }
    }
    
    string msgToSend = js.dump();

    // 3. 存 Redis
    string cacheKey = "group_history:" + to_string(groupid);
    _redis.lpush(cacheKey, msgToSend);
    _redis.ltrim(cacheKey, 0, 19);

    // 4. 回 ACK
    if (!uuid.empty()) 
    {
        json ack;
        ack["msgid"] = CHAT_MSG_ACK; 
        ack["uuid"] = uuid;
        ack["errno"] = 0;
        ack["msg_store_id"] = globalMsgId; 
        sendWsResponse(conn, ack.dump()); 
    }

    // 5. 群发
    lock_guard<mutex> lock(_connMutex);
    for (int id : useridVec)
    {
        if (id == userid) continue;

        auto it = _userConnMap.find(id);
        if (it != _userConnMap.end())
        {
            sendWsResponse(it->second, msgToSend);
        }
        else
        {
            User user = _userModel.query(id);
            if (user.getState() == "online")
            {
                _redis.publish(id, msgToSend);
            }
            else
            {
                _offlineMsgModel.insert(id, msgToSend);
            }
        }
    }
}
// 从redis消息队列中获取订阅的消息
void ChatService::handleRedisSubscribeMessage(int userid, string msg)
{
    lock_guard<mutex> lock(_connMutex);
    auto it = _userConnMap.find(userid);
    if (it != _userConnMap.end())
    {
        sendWsResponse(it->second, msg);
        return;
    }

    _offlineMsgModel.insert(userid, msg);
}
void ChatService::quitGroup(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int groupid = js["groupid"].get<int>();

    bool isGroupDissolved = _groupModel.quitGroup(userid, groupid);

    if (isGroupDissolved)
    {
        // 1. 群解散逻辑
        string cacheKey = "group_history:" + to_string(groupid);
        _redis.del(cacheKey); 
    }
    else
    {
        // 2. 群未解散，通知其他人
        vector<int> useridVec = _groupModel.queryGroupUsers(userid, groupid);
        
        json jsonNotify;
        // 【注意】这里发给别人的，依然是 MSG (16)，让他们在聊天框显示提示
        jsonNotify["msgid"] = QUIT_GROUP_MSG; 
        jsonNotify["groupid"] = groupid;
        jsonNotify["userid"] = userid;
        jsonNotify["msg"] = "用户 " + to_string(userid) + " 退出群组"; // 系统提示语
        string notifyStr = jsonNotify.dump();

        lock_guard<mutex> lock(_connMutex); // 如果你的 userConnMap 需要加锁
        for (int id : useridVec)
        {
            // 不要通知自己（虽然已经被踢出 vector 了，但以防万一）
            if (id == userid) continue; 

            auto it = _userConnMap.find(id);
            if (it != _userConnMap.end())
            {
                // 发送给群友
               sendWsResponse(it->second, notifyStr);
            }
        }
    }

    // 3. 【关键修改】给自己回复 ACK (17)
    json response;
    response["msgid"] = QUIT_GROUP_ACK; // <--- 这里一定要改成 ACK (17)
    response["errno"] = 0;
    response["groupid"] = groupid;
    response["errmsg"] = "退群成功";
    
    // 发送给自己
     sendWsResponse(conn, response.dump());
}

// 实现业务逻辑
void ChatService::deleteFriend(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();
    int friendid = js["friendid"].get<int>();

    // ==========================================
    // 1. 【校验】基础检查 (可选，但建议加)
    // ==========================================
    if (userid == friendid) return; // 没必要删自己，直接忽略

    // ==========================================
    // 2. 【核心】数据库删除 (必须保证双向删除成功)
    // ==========================================
    // 修改 Model：建议让 deleteFriend 返回 bool，表示是否真的删除了数据
    bool ret = _friendModel.deleteFriend(userid, friendid);
    
    if (!ret)
    {
        // 数据库操作失败，给前端报错
        json response;
        response["msgid"] = DELETE_FRIEND_ACK;
        response["errno"] = 1; 
        response["errmsg"] = "删除好友失败，系统繁忙";
        sendWsResponse(conn, response.dump());
        return; 
    }

    // ==========================================
    // 3. 【清理】Redis 缓存 (聊天记录)
    // ==========================================
    // 保持你原来的逻辑，非常好
    int smallId = (userid < friendid) ? userid : friendid;
    int bigId = (userid < friendid) ? friendid : userid;
    string cacheKey = "chat_history:" + to_string(smallId) + "_" + to_string(bigId);
    _redis.del(cacheKey);

    // ==========================================
    // 4. 【反馈】通知发起者 (自己)
    // ==========================================
    json response;
    response["msgid"] = DELETE_FRIEND_ACK;
    response["errno"] = 0;
    response["delete_id"] = friendid; // 告诉前端：把 friendid 从列表里删掉
    response["errmsg"] = "删除成功";
    sendWsResponse(conn, response.dump());

    // ==========================================
    // 5. 【推送】实时通知被删者 (对方)
    // ==========================================
    // 这一步是为了让对方的列表也立刻刷新，不需要等下次登录
    json notifyJs;
    notifyJs["msgid"] = DELETE_FRIEND_ACK; // 这里也可以用专门的 FRIEND_DELETED_NOTIFY
    notifyJs["errno"] = 0;
    notifyJs["delete_id"] = userid; // 告诉对方，把发起者(userid)删掉
    notifyJs["errmsg"] = "你们已解除好友关系"; // 可选

    string notifyStr = notifyJs.dump();

    // 查找对方是否在线
    {
        lock_guard<mutex> lock(_connMutex);
        auto it = _userConnMap.find(friendid);
        
        if (it != _userConnMap.end())
        {
            // A. 对方在本机在线 -> 直接发
            sendWsResponse(it->second, notifyStr);
        }
        else
        {
            // B. 对方不在线或在集群其他机器 -> Redis 发布订阅
            // 这一步是为了和你的 addFriend 逻辑保持一致！非常重要！
            // 如果你不加这行，集群部署时，对方如果连在另一台机器上，他的列表就不会刷新。
            _redis.publish(friendid, notifyStr);
        }
    }
}
//这里的默认思路是注销之后不通知其他人，用户登陆自然会发现
void ChatService::handleDeleteUser(const TcpConnectionPtr &conn, json &js, Timestamp time)
{
    int userid = js["id"].get<int>();

    // =======================================================
    // Step 1: 【快照】先查出关联数据，决定哪些 Redis Key 需要删
    // =======================================================
    
    // 1.1 准备删好友聊天的 Key
    vector<User> friendVec = _friendModel.query(userid);
    vector<string> friendKeysToDelete;
    for (User &friendUser : friendVec) {
        int fid = friendUser.getId();
        int smallId = (userid < fid) ? userid : fid;
        int bigId = (userid < fid) ? fid : userid;
        friendKeysToDelete.push_back("chat_history:" + to_string(smallId) + "_" + to_string(bigId));
    }

    // 1.2 【核心修正】准备删群聊天的 Key (最后一人原则)
    vector<Group> groupVec = _groupModel.queryGroups(userid);
    vector<string> groupKeysToDelete;

    for (Group &group : groupVec) {
        // queryGroups 返回的 Group 对象里包含了 users 列表
        // 如果 vector 里的用户数量 <= 1，说明群里只剩当前这个即将注销的用户了
        if (group.getUsers().size() <= 1) {
            // 他一走，群就空了 -> 标记删除群历史记录
            groupKeysToDelete.push_back("group_history:" + to_string(group.getId()));
        }
        // else: 群里还有别人，历史记录必须保留给剩下的人看，不能删！
    }

    // =======================================================
    // Step 2: 数据库操作 (物理删除)
    // =======================================================
    _groupModel.removeUserFromAllGroups(userid); 
    _friendModel.removeAllRelation(userid);      
    _offlineMsgModel.remove(userid);             
    bool ret = _userModel.remove(userid);        

    json response;
    response["msgid"] = DELETE_USER_ACK;
    
    if (ret) {
        response["errno"] = 0;
        
        // =======================================================
        // Step 3: 清理 Redis 缓存 (执行刚才标记的 Key)
        // =======================================================
        
        // 3.1 删在线表
        {
            std::lock_guard<std::mutex> lock(_connMutex);
            auto it = _userConnMap.find(userid);
            if (it != _userConnMap.end()) {
                _userConnMap.erase(it);
            }
        }

        // 3.2 删好友聊天记录
        for (const string &key : friendKeysToDelete) {
            _redis.del(key);
        }

        // 3.3 删群组聊天记录 (仅限已解散的群)
        for (const string &key : groupKeysToDelete) {
            _redis.del(key);
        }

        // 3.4 取消订阅
        _redis.unsubscribe(userid); 

    } else {
        response["errno"] = 1;
        response["errmsg"] = "注销失败";
    }

    sendWsResponse(conn, response.dump());
    conn->shutdown(); 
}





