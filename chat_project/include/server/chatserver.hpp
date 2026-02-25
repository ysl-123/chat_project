#ifndef CHATSERVER_H
#define CHATSERVER_H
// 可能防止头文件重复包含 类似program once
#include <muduo/net/TcpServer.h>
#include <muduo/net/EventLoop.h>
#include <vector>
#include <set>
using namespace muduo;
using namespace muduo::net;
using namespace std;
class ChatServer
{
public:
    // 初始化聊天服务器对象
    ChatServer(EventLoop* loop,
               const InetAddress& listenAddr,
               const string& nameArg);

    // 启动服务
    void start();
    
     // 新添加的，处理websocket连接业务
    void handleWsFrame(const TcpConnectionPtr& conn, Buffer* buf, Timestamp time);
    void handleHttp(const TcpConnectionPtr& conn, Buffer* buf);
    void handleHandshake(const TcpConnectionPtr& conn, Buffer* buf, const string& req);
private:
    // 上报链接相关信息的回调函数
    void onConnection(const TcpConnectionPtr&);

    // 上报读写事件相关信息的回调函数
    void onMessage(const TcpConnectionPtr&,
                   Buffer*,
                   Timestamp);
    TcpServer _server;//组合的muduo库，实现服务器功能的类对象
    EventLoop *_loop; 
     //新添加的
    set<TcpConnectionPtr> wsConnections_; // 在线用户列表
    
};
#endif