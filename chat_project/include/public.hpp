#ifndef PUBLIC_H
#define PUBLIC_H

/*
server和client的公共文件
*/
enum EnMsgType
{
    LOGIN_MSG = 1,  // 登录消息
    LOGIN_MSG_ACK,  // 登录响应消息
    LOGINOUT_MSG,   // 注销消息
    REG_MSG,        // 注册消息
    REG_MSG_ACK,    // 注册响应消息
    ONE_CHAT_MSG,   // 聊天消息
    ADD_FRIEND_MSG, // 添加好友消息

    CREATE_GROUP_MSG, // 创建群组
    ADD_GROUP_MSG,    // 加入群组
    GROUP_CHAT_MSG,   // 群聊天

    // === 之前的扩展 ===
    ADD_FRIEND_ACK,        // 11 添加好友回应
    CREATE_GROUP_ACK,      // 12 建群回应
    ADD_GROUP_ACK,         // 13 加群回应
    
    //用来获取历史消息的
    GET_HISTORY_MSG=14,
    GET_HISTORY_ACK=15,

    QUIT_GROUP_MSG=16,
    QUIT_GROUP_ACK=17,

// === 【新增】删除好友 ===
    DELETE_FRIEND_MSG = 18, // 客户端请求：我要删好友
    DELETE_FRIEND_ACK = 19, // 服务端通知：删除好友成功（用于通知发起者和被删者）
    
    DELETE_USER_REQ = 20,  // 客户端请求注销
    DELETE_USER_ACK = 21,  // 服务端注销成功响应
    CHAT_MSG_ACK = 200,    
};
#endif