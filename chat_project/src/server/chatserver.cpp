#include "chatserver.hpp"
#include "chatservice.hpp"
#include <string>
#include "json.hpp"
#include <functional>
#include <muduo/net/TcpServer.h>
#include <muduo/net/EventLoop.h>
#include <muduo/base/Logging.h>
#include <openssl/sha.h>
#include <openssl/bio.h>
#include <openssl/buffer.h>
#include <openssl/evp.h>
#include <set>
#include <string>
#include <fstream>
#include <sstream>
#include <vector>
using namespace std;
using namespace placeholders;
using json = nlohmann::json;

// --- 工具函数：读取文件 & Base64加密 ---
string readFile(const string &filename)
{
    ifstream in(filename, ios::in | ios::binary);
    if (in)
    {
        ostringstream contents;
        contents << in.rdbuf();
        return contents.str();
    }
    return "";
}
// 对二进制数据做 Base64 编码
string base64Encode(const unsigned char *input, int length)
{
    BIO *bmem, *b64;
    BUF_MEM *bptr;
    b64 = BIO_new(BIO_f_base64());
    bmem = BIO_new(BIO_s_mem());
    b64 = BIO_push(b64, bmem);
    BIO_set_flags(b64, BIO_FLAGS_BASE64_NO_NL);
    BIO_write(b64, input, length);
    BIO_flush(b64);
    BIO_get_mem_ptr(b64, &bptr);
    string res(bptr->data, bptr->length);
    BIO_free_all(b64);
    return res;
}

string getAcceptKey(const string &clientKey)
{
    string magic = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    string src = clientKey + magic;
    unsigned char sha1Result[20];
    SHA1((const unsigned char *)src.c_str(), src.length(), sha1Result);
    return base64Encode(sha1Result, 20);
}

ChatServer::ChatServer(EventLoop *loop,
                       const InetAddress &listenAddr,
                       const string &nameArg)
    : _server(loop, listenAddr, nameArg), _loop(loop)
{
    // 注册链接回调
    _server.setConnectionCallback(std::bind(&ChatServer::onConnection, this, _1));

    // 注册消息回调
    _server.setMessageCallback(std::bind(&ChatServer::onMessage, this, _1, _2, _3));

    // 设置线程数量
    _server.setThreadNum(4);
}

void ChatServer::start()
{
    _server.start();
}

void ChatServer::onConnection(const TcpConnectionPtr &conn)
{
    // 客户端断开链接  这种方式是只有客户端主动断开才行，ctr+c是对服务器进程的 SIGINT，触发不了
    if (!conn->connected())
    {
        ChatService::instance()->clientCloseException(conn);
        conn->shutdown(); // 服务器主动关闭连接
    }
}

void ChatServer::onMessage(const TcpConnectionPtr &conn,
                           Buffer *buffer,
                           Timestamp time)
{
    // 1. 如果这个连接已经是 WebSocket 连接（在集合里），直接处理业务
    if (wsConnections_.count(conn))
    {
        handleWsFrame(conn, buffer, time);
        return;
    }

    // 2. 还没握手，说明是第一次来的请求（可能是握手，也可能是请求网页）
    string msg(buffer->peek(), buffer->readableBytes());

    // 3. 判断是不是 HTTP GET 请求
    if (msg.find("GET") != string::npos)
    {
        // 3.1 进一步判断：是 WebSocket 握手请求吗？
        // (特征：包含 Upgrade: websocket)
        if (msg.find("Upgrade: websocket") != string::npos || 
            msg.find("Upgrade: WebSocket") != string::npos) // 兼容大小写
        {
            handleHandshake(conn, buffer, msg);
        }
        // 3.2 否则：这就是普通的网页请求 (比如请求 index.html)
        else
        {
            // 你感觉漏掉的正是这一句！
            handleHttp(conn, buffer); 
        }
    }
    else
    {
        // 既不是 WebSocket 数据，也不是 GET 请求，可能是垃圾数据
        // 简单处理：清空缓冲区
        buffer->retrieveAll();
    }
}

// 放在 ChatServer 类中
void ChatServer::handleWsFrame(const TcpConnectionPtr &conn, Buffer *buf, Timestamp time)
{
    // 循环处理：防止粘包
    while (buf->readableBytes() >= 2)
    {
        // 1. 偷看头部
        const char *data = buf->peek();
        unsigned char byte1 = data[1];

        bool isMasked = (byte1 & 0x80);     // 客户端发来的必须是 Mask 的
        size_t payloadLen = (byte1 & 0x7F); // 初步获取长度

        size_t headLen = 2; // 最小头部 2 字节
        if (payloadLen == 126)
        {
            headLen = 4; // 扩展 2 字节长度
        }
        else if (payloadLen == 127)
        {
            headLen = 10; // 扩展 8 字节长度 (暂不处理超大包，防溢出)
        }

        if (isMasked)
        {
            headLen += 4; // MaskKey 占 4 字节
        }

        // 2. 包不完整，等待下次
        if (buf->readableBytes() < headLen + payloadLen)
        {
            return;
        }

        // --- 开始解包 ---
        string result;
        const char *maskKey = data + headLen - 4;
        const char *payload = data + headLen; // 数据起始位置

        if (isMasked)
        {
            // 解密：异或运算
            for (size_t i = 0; i < payloadLen; ++i)
            {
                result += payload[i] ^ maskKey[i % 4];
            }
        }
        else
        {
            result.append(payload, payloadLen);
        }

        // --- 3. 核心业务分发 (修改了这里) ---
        // 只有在这里拿到了完整的 result 字符串，才能解析 JSON
        try
        {
            if (result.empty())
            {
                // 空包处理
            }
            else
            {
                // [A] 解析 JSON
                json js = json::parse(result);

                // [B] 获取 msgid
                if (js.contains("msgid"))
                {
                    int msgid = js["msgid"].get<int>();

                    // [C] 获取回调函数 (ChatService)
                    auto msgHandler = ChatService::instance()->getHandler(msgid);

                    // [D] 执行业务 (login, reg 等)
                    msgHandler(conn, js, time);
                }
                else
                {
                    LOG_ERROR << "msgid not found in JSON: " << result;
                }
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR << "JSON Parse Error: " << e.what() << " | Data: " << result;
        }

        // 4. 清理缓冲区，准备处理下一条
        buf->retrieve(headLen + payloadLen);
    }
}

// --- HTTP 逻辑：发网页 ---
void ChatServer::handleHttp(const TcpConnectionPtr &conn, Buffer *buf)
{
    LOG_INFO << "收到 HTTP 请求，发送 index.html";
    string content = readFile("index.html"); // 读取外部文件

    string response =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: " +
        to_string(content.size()) + "\r\n"
                                    "Connection: close\r\n\r\n" +
        content;

    conn->send(response);
    buf->retrieveAll(); // 就是移除当前buf的全部东西
}

// --- WebSocket 握手逻辑 ---
void ChatServer::handleHandshake(const TcpConnectionPtr &conn, Buffer *buf, const string &req)
{
    LOG_INFO << "收到 Upgrade 请求，进行握手";

    // 1. 查找 Key 的起始位置
    string flag = "Sec-WebSocket-Key: ";
    size_t pos = req.find(flag);
    if (pos == string::npos) 
    {
        buf->retrieveAll();
        return;
    }

    pos += flag.length();

    // 2. 【关键修改】查找 Key 的结束位置 (\r\n)，而不是硬编码 24
    size_t end = req.find("\r\n", pos);
    if (end == string::npos) 
    {
        return; // 数据可能不完整
    }

    string clientKey = req.substr(pos, end - pos);
    LOG_INFO << "Client Key: " << clientKey; // 打印出来看看

    // 3. 计算 Accept Key
    string acceptKey = getAcceptKey(clientKey);

    // 4. 发送响应
    string resp = "HTTP/1.1 101 Switching Protocols\r\n"
                  "Connection: Upgrade\r\n"
                  "Upgrade: websocket\r\n"
                  "Sec-WebSocket-Accept: " + acceptKey + "\r\n\r\n";

    conn->send(resp);
    
    // 5. 消耗缓冲区
    buf->retrieveAll();
    
    // 6. 标记为 WebSocket 连接
    wsConnections_.insert(conn); 
}
