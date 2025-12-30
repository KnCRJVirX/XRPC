#ifndef X_PACKET
#define X_PACKET

#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include <random>
#include <cmath>

#include "XSocket.hpp"
#include "XDebugLog.hpp"

#define XPACKET_MAGIC "PROTOXPK"
#define XPACKET_VERSION 0

#define X_MAGIC_ERROR   -1
#define X_TIME_ERROR    -2
#define X_CLOSE_ERROR   -3
#define X_CONN_CLOSED   -4
#define X_CONNECTED     -5

#define ERROR_SEC_ALLOW 120

namespace ProtoX
{

enum class XPacketCmd : uint64_t {
    Normal = 0,
    XCreateLink = 1,
    XCloseLink = 2,
    XPing = 3,
    XPong = 4,
    XReset = 5
};

struct XPacketEntry {
    char magic[8];
    uint64_t version;
    uint64_t length;
    uint64_t id;
    XPacketCmd command;
    uint64_t auth;
    uint64_t options;
    char payload[];

    static void deleter(XPacketEntry* pkt) {
        delete[] reinterpret_cast<char*>(pkt);
    }
    static std::shared_ptr<XPacketEntry> allocInstance(uint32_t payloadLength) {
        return std::shared_ptr<XPacketEntry>(reinterpret_cast<XPacketEntry*>(new char[sizeof(XPacketEntry) + payloadLength]), deleter);
    }
};

enum class XPacketProtoCmd : uint64_t {
    Hello = 0,
    HelloACK = 1,
    ClientStart = 2,
    Close = 3,
    CloseWait = 4,
    CloseWaitOK = 5,
    CloseOK = 6
};

struct XPacketProtoPayloadEntry {
    XPacketProtoCmd command;
    uint64_t client_id;
    uint64_t auth;
    uint64_t msgLen;
    char msg[];
    XPacketProtoPayloadEntry(XPacketProtoCmd cmd, uint64_t clid, uint64_t ath) {
        command = cmd;
        client_id = clid;
        auth = ath;
    }
};

class XPacketParser {
private:
    enum class ParseState {
        WAIT_MAGIC,
        READ_HEADER,
        READ_PAYLOAD
    };

    char MAGIC[8];
    ParseState state = ParseState::WAIT_MAGIC;
    std::vector<char> buffer;
    size_t packet_start = 0;
    size_t expected_length = 0;

public:
    XPacketParser() {
        memcpy(MAGIC, XPACKET_MAGIC, 8);
    }
    // 解析流数据
    std::shared_ptr<XPacketEntry> feed(const char* data, size_t len) {
        buffer.insert(buffer.end(), data, data + len);

        while (true) {
            if (state == ParseState::WAIT_MAGIC) {
                auto it = std::search(buffer.begin(), buffer.end(),
                                      MAGIC, MAGIC + 8);
                if (it != buffer.end()) {
                    packet_start = it - buffer.begin();
                    state = ParseState::READ_HEADER;
                } else {
                    // 没找到 magic，保留最后 7 个字节防止 magic 被拆开
                    if (buffer.size() > 7)
                        buffer.erase(buffer.begin(), buffer.end() - 7);
                    break;
                }
            }

            if (state == ParseState::READ_HEADER) {
                if (buffer.size() >= packet_start + sizeof(XPacketEntry)) {
                    XPacketEntry* hdr = reinterpret_cast<XPacketEntry*>(&buffer[packet_start]);
                    expected_length = sizeof(XPacketEntry) + hdr->length;
                    state = ParseState::READ_PAYLOAD;
                } else {
                    // header 不完整，等待更多数据
                    break;
                }
            }

            if (state == ParseState::READ_PAYLOAD) {
                if (buffer.size() >= packet_start + expected_length) {
                    // 拿到完整包
                    XPacketEntry* pkt = reinterpret_cast<XPacketEntry*>(&buffer[packet_start]);
                    // 保存完整包
                    std::shared_ptr<XPacketEntry> pktTmp = XPacketEntry::allocInstance(expected_length);
                    std::copy(buffer.begin() + packet_start, buffer.begin() + packet_start + expected_length, (char*)pktTmp.get());
                    // 移动缓冲区
                    buffer.erase(buffer.begin(), buffer.begin() + packet_start + expected_length);
                    buffer.shrink_to_fit();
                    state = ParseState::WAIT_MAGIC;
                    packet_start = 0;
                    // 返回
                    return pktTmp;
                } else {
                    // payload 不完整，等待更多数据
                    break;
                }
            }
        }
        return nullptr;
    }
};

class XPacketSocket {
private:
    std::unique_ptr<XSocket> sockBase;
    uint64_t id_counter;
    XPacketParser parser;
    int bufSiz;
    uint64_t client_id;
    uint64_t auth;
    uint32_t timeOut;
    bool openFlag = false;
    bool connectedFlag = false;
public:
    XPacketSocket(int af = AF_INET, int type = SOCK_STREAM, int protocol = IPPROTO_TCP, int bufferSize = 65536, uint32_t timeoutMs = 4294967294) {
        id_counter = 0;
        bufSiz = bufferSize;
        timeOut = timeoutMs;
        sockBase = std::make_unique<XSocket>(af, type, protocol);

        openFlag = false;
        connectedFlag = false;

        setTimeOut();
    }
    XPacketSocket(int af, int type, int protocol, int bufferSize, int timeoutMs, std::unique_ptr<XSocket>&& base): sockBase(std::move(base)) {
        id_counter = 0;
        bufSiz = bufferSize;
        timeOut = timeoutMs;

        setTimeOut();
    }
    XPacketSocket(XPacketSocket&& other){
        sockBase = std::move(other.sockBase);
        id_counter = other.id_counter;
        bufSiz = other.bufSiz;
        timeOut = other.timeOut;
        client_id = other.client_id;
        auth = other.auth;
        openFlag = other.openFlag;
        connectedFlag = other.connectedFlag;

        other.openFlag = false;
        other.connectedFlag = false;

        setTimeOut();
    }
    XPacketSocket& operator=(XPacketSocket&& other) {
        if (this == &other) {
            return *this;
        }
        if (openFlag && connectedFlag) {
            close();
        }
        
        sockBase = std::move(other.sockBase);
        id_counter = other.id_counter;
        bufSiz = other.bufSiz;
        timeOut = other.timeOut;
        client_id = other.client_id;
        auth = other.auth;
        openFlag = other.openFlag;
        connectedFlag = other.connectedFlag;

        other.openFlag = false;
        other.connectedFlag = false;

        return *this;
    }

    // 禁止拷贝
    XPacketSocket(const XPacketSocket&) = delete;
    XPacketSocket& operator=(const XPacketSocket&) = delete;

    ~XPacketSocket() {
        if (sockBase != nullptr) {
            #ifndef NDEBUG
            debugLog() << "Packet Socket " << get_origin_socket() << " destruct\n";
            #endif

            if (openFlag && connectedFlag) {
                reset();
            }
        }
    }

private:
    void setTimeOut() {
        #ifdef _WIN32
        sockBase->setsockopt(SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeOut, sizeof(timeOut));
        #else
        struct timeval tv;
        tv.tv_sec = timeOut / 1000;                 // 秒
        tv.tv_usec = (timeOut % 1000) * 1000;       // 微秒
        sockBase->setsockopt(SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
        #endif
    }
    // 通过父PacketSocket和新的Socket构造
    XPacketSocket(const XPacketSocket* pps, XSocket&& sBase) {
        if (sBase.get_origin_socket() != INVALID_SOCKET) {
            openFlag = true;
            connectedFlag = true;
        } else {
            openFlag = false;
            connectedFlag = false;
        }
        sockBase = std::make_unique<XSocket>(std::move(sBase));
        id_counter = 0;
        bufSiz = pps->bufSiz;
        timeOut = pps->timeOut;
    }

public:
    // 底层IO封装
    int sendXPacket(XPacketEntry* pkt) {
        if (memcmp(pkt->magic, XPACKET_MAGIC, 8)) {
            return X_MAGIC_ERROR;
        }
        
        int len = sizeof(XPacketEntry) + pkt->length;
        return sockBase->sendAll(reinterpret_cast<char*>(pkt), len);
    }
    int sendXPacket(std::shared_ptr<XPacketEntry> pkt) {
        return sendXPacket(pkt.get());
    }
    std::shared_ptr<XPacketEntry> recvXPacket() {
        int recvLen = 0;
        std::unique_ptr<char[]> buffer = std::make_unique<char[]>(bufSiz);
        std::shared_ptr<XPacketEntry> res{nullptr};

        // 连接已关闭
        if (!openFlag && !connectedFlag) {
            return nullptr;
        }

        for (;;) {
            // 接收
            if ((recvLen = sockBase->recv(buffer.get(), bufSiz)) <= 0) {
                reset();
                return res;
            }

            // 解析
            if ((res = parser.feed(buffer.get(), recvLen)) != nullptr) {
                // 命令包处理
                if (res->command == XPacketCmd::XCloseLink) {       // Close
                    if (!onRecvClosePkt(std::string(res->payload, res->length))) {
                        return nullptr;
                    }
                } else if (res->command == XPacketCmd::XReset) {    // Reset
                    if (!onRecvResetPkt(res)) {
                        return nullptr;
                    }
                }

                break;
            }
        }
        return res;
    }

    // 协议相关
    std::shared_ptr<XPacketEntry> createXPacket(uint32_t payloadLen) {
        std::shared_ptr<XPacketEntry> res = XPacketEntry::allocInstance(payloadLen);
        std::copy(XPACKET_MAGIC, XPACKET_MAGIC + sizeof(res->magic), res->magic);
        res->version = XPACKET_VERSION;
        res->id = id_counter++;
        res->length = payloadLen;
        res->auth = auth;
        res->command = XPacketCmd::Normal;
        return res;
    }

    // 会话级 API
    int sendMessage(const char* payload, int len) {
        auto pkt = createXPacket(len);
        std::copy(payload, payload + len, pkt->payload);
        return sendXPacket(pkt.get());
    }
    int sendMessage(const std::string& payload) {
        return sendMessage(payload.c_str(), payload.length());
    }
    std::string recvMessage() {
        if (!openFlag && !connectedFlag) {
            return "";
        }
        
        std::shared_ptr<ProtoX::XPacketEntry> pkt = recvXPacket();
        if (pkt == nullptr) {
            return "";
        }
        while (pkt->auth != auth) {
            pkt = recvXPacket();
        }
        
        int len = pkt->length;
        char* payload = pkt->payload;
        return std::string(payload, len);
    }

    // 连接
    int connect(const char* hostname, const char* port) {
        // 关闭旧连接
        reset();
        
        // socket连接
        int ret = sockBase->connect(hostname, port);
        if (ret) {
            return ret;
        }
        // 设置超时
        setTimeOut();

        // 设置打开标记
        openFlag = true;

        // 随机数
        std::random_device rdd;
        std::mt19937 rng(rdd());
        
        // 发送Hello
        // 初始化client_id和auth
        client_id = 0;
        auth = rng();
        // 生成Hello payload
        XPacketProtoPayloadEntry helloMsg{XPacketProtoCmd::Hello, client_id, auth};
        // 生成XPacket
        auto helloXPkt = createXPacket(sizeof(helloMsg));
        helloXPkt->command = XPacketCmd::XCreateLink;
        std::copy((char*)&helloMsg, (char*)&helloMsg + sizeof(helloMsg), helloXPkt->payload);
        // 发送
        if ((ret = sendXPacket(helloXPkt.get())) <= 0) {
            reset();
            return -1;
        }
        
        // 接收HelloACK，校验时间
        // 接收XPacket，获取HelloACK payload
        auto helloAckXPkt = recvXPacket();
        if (helloAckXPkt == nullptr) {
            reset();
            return -1;
        }
        auto helloAckMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(helloAckXPkt->payload);
        // 服务器时间和本地时间
        uint64_t srvTime = helloAckMsg->auth ^ auth;
        uint64_t curTime = time(NULL);
        // 校验时间
        if (std::abs(static_cast<long long>(srvTime - curTime)) > ERROR_SEC_ALLOW) {
            reset();
            return X_TIME_ERROR;
        }
        // 刷新auth和client_id
        auth = helloAckMsg->auth;
        client_id = helloAckMsg->client_id ^ rng();

        // 发送ClientStart
        // 生成ClientStart payload
        XPacketProtoPayloadEntry startMsg{XPacketProtoCmd::ClientStart, client_id, auth};
        // 生成XPacket
        auto startXPkt = createXPacket(sizeof(startMsg));
        startXPkt->command = XPacketCmd::XCreateLink;
        std::copy((char*)&startMsg, (char*)&startMsg + sizeof(startMsg), startXPkt->payload);
        // 发送
        if ((ret = sendXPacket(startXPkt.get())) <= 0) {
            reset();
            return ret;
        }

        // 设置连接标记
        connectedFlag = true;

        #ifndef NDEBUG
        debugLog() << "Socket " << get_origin_socket() << " connected\n";
        #endif

        return 0;
    }
    XPacketSocket accept() {
        int ret = 0;
        XSocket sessionSock = sockBase->accept();

        // 构造新的XPacketSocket
        XPacketSocket ns{this, std::move(sessionSock)};

        // 如果是INVALID_SOCKET则直接返回
        if (ns.get_origin_socket() == INVALID_SOCKET) {
            return ns;
        }

        // 设置打开标记
        ns.openFlag = true;

        // 随机数
        std::random_device rdd;
        std::mt19937 rng(rdd());

        // 接收Hello
        auto helloXPkt = ns.recvXPacket();
        if (helloXPkt == nullptr) {
            ns.reset();
            return ns;
        }
        auto helloMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(helloXPkt->payload);
        ns.auth = helloMsg->auth ^ time(NULL);
        ns.client_id = rng();

        // 发送HelloACK
        // 生成HelloACK Payload
        XPacketProtoPayloadEntry helloAckMsg{XPacketProtoCmd::HelloACK, ns.client_id, ns.auth};
        // 生成XPacket
        auto helloAckXPkt = ns.createXPacket(sizeof(helloAckMsg));
        helloAckXPkt->command = XPacketCmd::XCreateLink;
        std::copy((char*)&helloAckMsg, (char*)&helloAckMsg + sizeof(helloAckMsg), helloAckXPkt->payload);
        // 发送
        if ((ret = ns.sendXPacket(helloAckXPkt.get())) <= 0) {
            ns.reset();
            return ret;
        }
        
        // 接收ClientStart
        auto startXPkt = ns.recvXPacket();
        if (startXPkt == nullptr) {
            ns.reset();
            return ns;
        }
        auto startMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(startXPkt->payload);
        client_id = startMsg->client_id;

        // 设置连接标记
        connectedFlag = true;

        #ifndef NDEBUG
        debugLog() << "Accept socket " << ns.get_origin_socket() << '\n';
        #endif

        return ns;
    }

    // 关闭连接
    int close() {
        int ret = 0;

        // 发送Close
        // 生成Close Payload
        XPacketProtoPayloadEntry closeMsg{XPacketProtoCmd::Close, client_id, auth};
        // 生成XPacket
        auto closeXPacket = createXPacket(sizeof(closeMsg));
        closeXPacket->command = XPacketCmd::XCloseLink;
        std::copy((char*)&closeMsg, (char*)&closeMsg + sizeof(closeMsg), closeXPacket->payload);
        // 发送
        if ((ret = sendXPacket(closeXPacket.get())) <= 0) {
            return sockBase->getLastError();
        }
        
        // 接收CloseWait
        auto payload = recvMessage();
        auto closeWaitMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(payload.data());
        if (closeWaitMsg->command != XPacketProtoCmd::CloseWait) {
            reset();
            return X_CLOSE_ERROR;
        }
        
        // 接收CloseWaitOK
        payload = recvMessage();
        auto closeWaitOKMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(payload.data());
        if (closeWaitOKMsg->command != XPacketProtoCmd::CloseWaitOK) {
            reset();
            return X_CLOSE_ERROR;
        }

        // 发送CloseOK
        // 生成Close Payload
        XPacketProtoPayloadEntry closeOKMsg{XPacketProtoCmd::CloseOK, client_id, auth};
        // 生成XPacket
        auto closeOKXPacket = createXPacket(sizeof(closeOKMsg));
        // closeOKXPacket->command = XPacketCmd::XCloseLink;
        std::copy((char*)&closeOKMsg, (char*)&closeOKMsg + sizeof(closeOKMsg), closeOKXPacket->payload);
        // 发送
        if ((ret = sendXPacket(closeOKXPacket.get())) <= 0) {
            reset();
            return sockBase->getLastError();
        }

        // 设置标记
        openFlag = false;
        connectedFlag = false;

        // 关闭socket
        sockBase->close();

        return 0;
    }
protected:
    int onRecvClosePkt(std::string closeMsgData) {
        int ret = 0;

        auto closeMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(closeMsgData.data());
        if (closeMsg->command != XPacketProtoCmd::Close) {
            return X_CLOSE_ERROR;
        }

        #ifndef NDEBUG
        debugLog() << "Recv XClose Req" << '\n';
        #endif
        
        // 发送CloseWait
        // 生成CloseWait Payload
        XPacketProtoPayloadEntry closeWaitMsg{XPacketProtoCmd::CloseWait, client_id, auth};
        // 生成XPacket
        auto closeWaitXPacket = createXPacket(sizeof(closeWaitMsg));
        // closeWaitXPacket->command = XPacketCmd::XCloseLink;
        std::copy((char*)&closeWaitMsg, (char*)&closeWaitMsg + sizeof(closeWaitMsg), closeWaitXPacket->payload);
        // 发送
        if ((ret = sendXPacket(closeWaitXPacket.get())) <= 0) {
            return ret;
        }

        // TODO
        // 设置连接标记
        connectedFlag = false;

        // 发送CloseWaitOK
        // 生成CloseWaitOK Payload
        XPacketProtoPayloadEntry closeWaitOKMsg{XPacketProtoCmd::CloseWaitOK, client_id, auth};
        // 生成XPacket
        auto closeWaitOKXPacket = createXPacket(sizeof(closeWaitOKMsg));
        // closeWaitOKXPacket->command = XPacketCmd::XCloseLink;
        std::copy((char*)&closeWaitOKMsg, (char*)&closeWaitOKMsg + sizeof(closeWaitOKMsg), closeWaitOKXPacket->payload);
        // 发送
        if ((ret = sendXPacket(closeWaitOKXPacket.get())) <= 0) {
            return ret;
        }

        // 接收CloseOK
        auto payload = recvMessage();
        auto closeOKMsg = reinterpret_cast<XPacketProtoPayloadEntry*>(payload.data());
        if (closeOKMsg->command != XPacketProtoCmd::CloseOK) {
            // return X_CLOSE_ERROR;
        }
        
        // 设置打开标记
        openFlag = false;

        // 关闭socket
        sockBase->close();
        
        return 0;
    }
    int onRecvResetPkt(std::shared_ptr<XPacketEntry> pkt) {
        #ifndef NDEBUG
        debugLog() << "Recv XReset Req" << '\n';
        #endif
        
        return reset();
    }

public:
    int bind(const sockaddr* addr, int namelen = sizeof(sockaddr)) {
        return sockBase->bind(addr, namelen);
    }
    int listen(int backlog = SOMAXCONN) {
        return sockBase->listen(backlog);
    }
    int reset() {
        // 发送XReset
        auto xResetPkt = createXPacket(0);
        xResetPkt->command = XPacketCmd::XReset;
        sendXPacket(xResetPkt);

        #ifndef NDEBUG
        debugLog() << "Socket " << get_origin_socket() << " reset" << '\n';
        #endif

        // 发送TCP Reset
        struct linger ling;
        ling.l_onoff = 1;   // 开启
        ling.l_linger = 0;  // 立即断开
        sockBase->setsockopt(SOL_SOCKET, SO_LINGER, (const char*)&ling, sizeof(ling));

        // 关闭socket
        sockBase->close();
        

        // 设置标志
        openFlag = false;
        connectedFlag = false;

        return 0;
    }

    bool isClosed() {
        if (!openFlag && !connectedFlag) {
            return true;
        }
        return sockBase->isClosed();
    }
    SOCKET get_origin_socket() {
        if (sockBase) {
            return sockBase->get_origin_socket();
        }
        return INVALID_SOCKET;
    }
    int getLastError() {
        return sockBase->getLastError();
    }
};

class XPacketServer {
private:
    XPacketSocket sock;
public:
    XPacketServer(u_short port, int bufferSizeKB = 128): sock(AF_INET6, SOCK_STREAM, IPPROTO_TCP, 1024 * bufferSizeKB) {
        sockaddr_in6 addr6{};
        addr6.sin6_family = AF_INET6;
        addr6.sin6_port = htons(port);
        addr6.sin6_addr = in6addr_any;

        if (sock.bind((sockaddr*)&addr6, sizeof(addr6))) {
            throw std::runtime_error("Bind failed! ErrorCode: " + std::to_string(sock.getLastError()));
        }
        
        sock.listen();
    }

    XPacketSocket accept() {
        return sock.accept();
    }
};
} // namespace ProtoX

#endif
