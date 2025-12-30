#ifndef X_RPC
#define X_RPC

#include <thread>
#include <mutex>
#include <queue>
#include <functional>
#include <condition_variable>

#include "XPacket.hpp"
#include "XBuf.hpp"
#include "XDebugLog.hpp"

#define RPCFN(funcName) #funcName

namespace ProtoX
{
enum class XRPCPacketType : uint64_t {
    Call = 0,
    Return = 1
};

enum class XRPCStatus : uint64_t {
    Success = 0,
    UnknownError = 1,
    FuncNameNotFound = 2,
    CannotConnectServer = 3,
    RemoteFuncException = 4
};

struct XRPCPacketEntry {
    XRPCPacketType type;
    XRPCStatus retStatus;
    uint64_t length;
    uint64_t options;
    char payload[];

    static void deleter(XRPCPacketEntry* pkt) {
        delete[] reinterpret_cast<char*>(pkt);
    }
    static std::shared_ptr<XRPCPacketEntry> getInstance(XRPCPacketType t, XRPCStatus ret, uint32_t payloadLength) {
        auto res = std::shared_ptr<XRPCPacketEntry>(reinterpret_cast<XRPCPacketEntry*>(new char[sizeof(XRPCPacketEntry) + payloadLength + 1]), deleter);
        res->type = t;
        res->retStatus = ret;
        res->length = payloadLength;
        return res;
    }

    uint64_t getTotalLength() {
        return sizeof(XRPCPacketEntry) + length;
    }
};

class XRPCServer {
protected:
    uint64_t workerCount;
    std::unique_ptr<XPacketSocket> listenSock;
    std::unordered_map<std::string, std::function<XRPCStatus(XBuf& args, XBuf& ret)>> funcMap;

    std::thread mainThread;
    std::vector<std::thread> workers;
    std::queue<XPacketSocket> taskQueue;
    std::mutex queueMutex;
    std::condition_variable queueCV;
    bool stopFlag = false;

public:
    int worker() {
        while (true) {
            XPacketSocket client;

            {
                std::unique_lock<std::mutex> lock(queueMutex);
                queueCV.wait(lock, [&] { return stopFlag || !taskQueue.empty(); });

                // 优雅退出
                if (stopFlag && taskQueue.empty()) {
                    return 0;
                }

                client = std::move(taskQueue.front());
                taskQueue.pop();
            }

            while (true) {
                // 判断全局关闭标志
                if (stopFlag) {
                    client.close();
                }

                // 判断连接关闭
                if (client.isClosed()) {
                    #ifndef NDEBUG
                    debugLog() << "Socket " << client.get_origin_socket() << " closed\n";
                    #endif

                    break;
                }

                // 接收消息
                std::string msg = client.recvMessage();
                if (msg == "") {
                    continue;
                }
                XRPCPacketEntry* pkt = reinterpret_cast<XRPCPacketEntry*>(msg.data());

                // 响应Call指令
                if (pkt->type == XRPCPacketType::Call) {
                    XBufEntry* bufEntry = reinterpret_cast<XBufEntry*>(pkt->payload);

                    // 反序列化Xbuf
                    XBuf xbuf;
                    try {
                        xbuf = XBufDecoder(bufEntry).decode();
                    } catch(const std::exception& e) {
                        #ifndef NDEBUG
                        debugLog() << e.what() << '\n';
                        #endif
                        
                        continue;
                    }
                    
                    // 查找函数名
                    if (xbuf.datas.find("__CallFunction") != xbuf.datas.end()) {
                        std::string* funcName = std::get_if<String>(&xbuf.datas["__CallFunction"]);
                        if (funcName) {
                            if (funcMap.find(*funcName) != funcMap.end()) {
                                // 调用
                                XBuf retXBuf; 
                                XRPCStatus retVal = funcMap[*funcName](xbuf, retXBuf);

                                // 序列化返回Xbuf
                                std::shared_ptr<XBufEntry> sendData = XBufEncoder(retXBuf).encode();
                                auto retPkt = XRPCPacketEntry::getInstance(XRPCPacketType::Return, retVal, sendData->getTotalLength());
                                memcpy(retPkt->payload, sendData.get(), sendData->getTotalLength());

                                client.sendMessage(reinterpret_cast<const char*>(retPkt.get()), retPkt->getTotalLength());
                            } else {
                                goto FuncNameNotFoundErr;
                            }
                        } else {
                            goto FuncNameNotFoundErr;
                        }
                    } else {
FuncNameNotFoundErr:
                    // 函数名错误处理
                    auto errPkt = XRPCPacketEntry::getInstance(XRPCPacketType::Return, XRPCStatus::FuncNameNotFound, 0);
                    client.sendMessage(reinterpret_cast<const char*>(errPkt.get()), errPkt->getTotalLength());
                    }
                }
            }   
        }
    }

    int acceptWorker() {
        while (!stopFlag) {
            XPacketSocket conn = listenSock->accept();

            if (conn.get_origin_socket() == INVALID_SOCKET) {
                continue;
            }

            #ifndef NDEBUG
            debugLog() << "Accept Socket " << conn.get_origin_socket() << '\n';
            #endif

            {
                std::lock_guard<std::mutex> lock(queueMutex);
                taskQueue.push(std::move(conn));
            }

            queueCV.notify_one();
        }
        return 0;
    }

    XRPCServer(u_short port, uint64_t workerCount, uint32_t timeOutMs = 5000) {
        listenSock = std::make_unique<XPacketSocket>(AF_INET6, SOCK_STREAM, IPPROTO_TCP, 8 * 1024, timeOutMs);
        this->workerCount = workerCount;

        sockaddr_in6 addr6{};
        addr6.sin6_family = AF_INET6;
        addr6.sin6_port = htons(port);
        addr6.sin6_addr = in6addr_any;
        if (listenSock->bind((sockaddr*)&addr6, sizeof(addr6))) {
            throw std::runtime_error("Bind failed! ErrorCode: " + std::to_string(listenSock->getLastError()));
        }
    }
    int start() {
        // 开始监听
        listenSock->listen();
        
        // 启动worker线程
        for (size_t i = 0; i < workerCount; ++i) {
            workers.emplace_back(&XRPCServer::worker, this);
        }
        
        // 启动主线程
        mainThread = std::thread(&XRPCServer::acceptWorker, this);

        return 0;
    }
    int stop() {
        // 写入停止标志
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            stopFlag = true;
        }
        
        // 通知所有线程
        queueCV.notify_all();

        // 关闭socket
        listenSock->reset();
        // 等待主线程停止
        mainThread.join();
        // 等待所有worker停止
        for (auto& w : workers) {
            w.join();
        }
        
        return 0;
    }
    // 注册全局函数
    int registerFunc(const std::string& funcName, std::function<XRPCStatus(XBuf& args, XBuf& ret)> func) {
        funcMap[funcName] = func;
        return 0;
    }
    // 注册成员函数
    template <typename T>
    int registerFunc(const std::string& funcName, XRPCStatus(T::*func)(XBuf& args, XBuf& ret), T* objPtr) {
        funcMap[funcName] = std::bind(func, objPtr, std::placeholders::_1, std::placeholders::_2);
        return 0;
    }
};

class XRPCClient {
protected:
    std::string addr;
    std::string port;
    std::unique_ptr<XPacketSocket> sock;
public:
    XRPCClient(const char* ip_addr = nullptr, const char* port = nullptr, uint32_t timeOutMs = 100000000) {
        if (ip_addr && port) {
            this->addr = ip_addr;
            this->port = port;
        }
        sock = std::make_unique<XPacketSocket>(AF_INET, SOCK_STREAM, IPPROTO_TCP, 8 * 1024, timeOutMs);
    }

    int connect(const char* ip_addr, const char* port) {
        if (ip_addr && port) {
            this->addr = ip_addr;
            this->port = port;
        }
        return sock->connect(ip_addr, port);
    }

    XRPCStatus call(const char* funcName, XBuf& args, XBuf& ret) {
        // 检查关闭
        if (sock->isClosed()) {
            if (sock->connect(addr.c_str(), port.c_str())) {
                return XRPCStatus::CannotConnectServer;
            }
        }
        
        // 写入函数名
        args.datas["__CallFunction"] = std::string(funcName);
        // 序列化数据
        std::shared_ptr<XBufEntry> sendData = XBufEncoder(args).encode();
        // 构造包
        auto pkt = XRPCPacketEntry::getInstance(XRPCPacketType::Call, XRPCStatus::Success, sendData->getTotalLength());
        // 写入payload
        memcpy(pkt->payload, sendData.get(), sendData->getTotalLength());

        // 检查关闭
        if (sock->isClosed()) {
            if (sock->connect(addr.c_str(), port.c_str())) {
                return XRPCStatus::CannotConnectServer;
            }
        }
        // 发送包
        sock->sendMessage(reinterpret_cast<const char*>(pkt.get()), pkt->getTotalLength());

        // 接收返回信息
        while (true) {
            // 检查关闭
            if (sock->isClosed()) {
                return XRPCStatus::CannotConnectServer;
            }
            // 接收返回包
            std::string retMsg = sock->recvMessage();
            // 获取XPRC包
            XRPCPacketEntry* retPkt = reinterpret_cast<XRPCPacketEntry*>(retMsg.data());
            // 处理返回类型包
            if (retPkt->type == XRPCPacketType::Return) {
                if (retPkt->retStatus == XRPCStatus::Success || retPkt->retStatus == XRPCStatus::RemoteFuncException) {
                    // 获取XBuf包
                    XBufEntry* retXBufEntry = reinterpret_cast<XBufEntry*>(retPkt->payload);

                    // 反序列化返回包
                    ret = XBufDecoder(retXBufEntry).decode();
                    // 返回
                    return retPkt->retStatus;
                } else {
                    return retPkt->retStatus;
                }
                break;
            }
        }
    }
};

#define RPCCall(clientRef, argsRef, retRef) (clientRef).call(__func__, argsRef, retRef)
#define DefRPCCall(clientRef) RPCCall(clientRef, args, ret)
    
} // namespace ProtoX


#endif
