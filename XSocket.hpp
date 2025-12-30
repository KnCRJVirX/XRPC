#ifndef X_SOCKET
#define X_SOCKET

#include <string>
#include <vector>
#include <sstream>
#include <memory>
#include <iostream>
#include <stdint.h>

#ifdef _WIN32
#include <winsock2.h>
#include <WS2tcpip.h>
#endif

#include "XDebugLog.hpp"

namespace ProtoX {

#ifdef _WIN32
using SOCKET = uint64_t;
#else
using SOCKET = int;
#endif

#ifndef _WIN32
using ULONG = unsigned long;
#endif

class TCPBase {
public:
    virtual int isetsockopt(SOCKET s, int level, int optname, const char* optval, int optlen) {
        return setsockopt(s, level, optname, optval, optlen);
    }
    virtual int ibind(SOCKET s, const sockaddr* addr, int namelen) {
        return bind(s, addr, namelen);
    }
    virtual int ilisten(SOCKET s, int backlog) {
        return listen(s, backlog);
    }
    virtual int iconnect(SOCKET s, const sockaddr* name, int namelen) {
        return connect(s, name, namelen);
    }
    virtual int isend(SOCKET s, const char* buf, int len, int flags) {
        return send(s, buf, len, flags);
    }
    virtual int irecv(SOCKET s, char* buf, int len, int flags) {
        return recv(s, buf, len, flags);
    }
    virtual SOCKET iaccept(SOCKET s, sockaddr* addr, int* addrlen) {
        return accept(s, addr, addrlen);
    }
    virtual int iioctlsocket(SOCKET s, long cmd, u_long* argp) {
        return ioctlsocket(s, cmd, argp);
    }
    virtual int iclose(SOCKET s) {
        return closesocket(s);
    }
    virtual int ipoll(pollfd fdArray[], ULONG fds, int timeOut) {
        #ifdef _WIN32
        return WSAPoll(fdArray, fds, timeOut);
        #else
        return poll(fdArray, fds, timeOut);
        #endif
    }
};

class XSocket
{
private:
    #ifdef _WIN32
    void wsainit() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }
    void wsaclean() {
        WSACleanup();
    }
    #endif

    SOCKET sock;
    std::shared_ptr<TCPBase> base;
    bool needCleanup;
public:
    XSocket(int af = AF_INET, int type = SOCK_STREAM, int protocol = IPPROTO_TCP){
        #ifdef _WIN32
        wsainit();
        #endif

        base = std::make_shared<TCPBase>();

        needCleanup = true;
        sock = socket(af, type, protocol);
        if (af == AF_INET6) {
            BOOL no = FALSE;
            setsockopt(IPPROTO_IPV6, IPV6_V6ONLY, (char*)&no, sizeof(no));
        }
    }
    XSocket(int af, int type, int protocol, std::shared_ptr<TCPBase>&& _base): base(std::move(_base)) {
        #ifdef _WIN32
        wsainit();
        #endif

        needCleanup = true;
        sock = socket(af, type, protocol);
        if (af == AF_INET6) {
            BOOL no = FALSE;
            setsockopt(IPPROTO_IPV6, IPV6_V6ONLY, (char*)&no, sizeof(no));
        }
    }
    XSocket(const SOCKET& sock, std::shared_ptr<TCPBase> _base) {
        base = _base;
        needCleanup = false;
        this->sock = sock;
    }
    XSocket(XSocket&& other) {
        sock = other.sock;
        base = std::move(other.base);
        needCleanup = other.needCleanup;
        other.sock = INVALID_SOCKET;
    }
    XSocket& operator=(XSocket&& other) noexcept {
        if (this != &other) {
            close();
            sock = other.sock;
            base = std::move(other.base);
            needCleanup = other.needCleanup;
            other.sock = INVALID_SOCKET;
        }
        return *this;
    }

    // 禁止拷贝
    XSocket(const XSocket&) = delete;
    XSocket& operator=(const XSocket&) = delete;

    virtual ~XSocket() {
        #ifndef NDEBUG
        debugLog() << "Socket " << get_origin_socket() << " destruct\n";
        #endif

        if (sock == INVALID_SOCKET) {
            return;
        }
        
        if (base) {
            base->iclose(sock);
        }
        
        #ifdef _WIN32
        if (needCleanup) {
            wsaclean();
        }
        #endif
    }
    SOCKET get_origin_socket() const {
        return sock;
    }
    virtual int setsockopt(int level, int optname, const char* optval, int optlen) {
        return base->isetsockopt(sock, level, optname, optval, optlen);
    }
    virtual int bind(const sockaddr* addr, int namelen = sizeof(sockaddr)) {
        return base->ibind(sock, addr, namelen);
    }
    virtual int listen(int backlog = SOMAXCONN) {
        return base->ilisten(sock, backlog);
    }
    virtual int connect(const sockaddr* name, int namelen = sizeof(sockaddr)) {
        return base->iconnect(sock, name, namelen);
    }
    virtual int connect(const char* hostname, const char* port) {
        close();
        
        struct addrinfo hints = {}, *result, *rp;
        hints.ai_family   = AF_UNSPEC;     // 既可解析 IPv4 也可 IPv6
        hints.ai_socktype = SOCK_STREAM;   // TCP

        int ret = getaddrinfo(hostname, port, &hints, &result);
        if (ret != 0) {
            return ret;
        }

        // 遍历解析结果，尝试连接
        for (rp = result; rp != NULL; rp = rp->ai_next) {
            sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (sock == INVALID_SOCKET) {
                continue;
            }

            if (connect(rp->ai_addr, (int)rp->ai_addrlen) == 0) {
                freeaddrinfo(result);
                return 0;
            }

            close();
        }

        freeaddrinfo(result);
        return -1;
    }
    virtual int send(const char* buf, int len, int flags = 0) {
        return base->isend(sock, buf, len, flags);
    }
    virtual int recv(char* buf, int len, int flags = 0) {
        return base->irecv(sock, buf, len, flags);
    }
    virtual std::string recv(int len) {
        std::unique_ptr buffer = std::make_unique<char[]>(len);
        int ret = recv(buffer.get(), len);
        if (ret == 0) {
            return "";
        }
        return std::string(buffer.get(), len);
    }
    virtual XSocket accept(sockaddr* addr = nullptr, int* addrlen = nullptr) {
        SOCKET s = base->iaccept(sock, addr, addrlen);
        return XSocket(s, base);
    }
    virtual int ioctlsocket(long cmd, u_long* argp) {
        return base->iioctlsocket(sock, cmd, argp);
    }
    virtual int close() {
        return base->iclose(sock);
        sock = INVALID_SOCKET;
    }
    virtual int sendAll(const char* buf, int len) {
        int totalSent = 0, sent = 0;
        while (totalSent < len) {
            sent = send(buf + totalSent, len - totalSent);
            if (sent == SOCKET_ERROR) {
                #ifdef _WIN32
                return WSAGetLastError();
                #else
                return errno;
                #endif
            }
            totalSent += sent;
        }
        return len;
    }
    virtual int recvAll(char* buf, int len) {
        // 等待
        char wait[1];
        if (recv(wait, sizeof(wait), MSG_PEEK) == 0) {
            return 0;
        }

        // 调节为非阻塞模式
        bool needResume = false;
        u_long mode = 0;
        ioctlsocket(FIONBIO, &mode);
        if (mode == 0) {
            mode = 1;
            ioctlsocket(FIONBIO, &mode);
            needResume = true;
        }
        
        // 循环接收
        int n = 0;
        int totalRecv = 0;
        while ((n = recv(buf, len - totalRecv))) {
            if (n == SOCKET_ERROR) {
                break;
            }
            
            totalRecv += n;
            if (totalRecv >= len) {
                break;
            }
        }

        // 调节回阻塞模式
        if (needResume) {
            mode = 0;
            ioctlsocket(FIONBIO, &mode);
        }
        
        return totalRecv;
    }
    virtual std::string recvAll(int len) {
        // 等待
        char wait[1];
        if (recv(wait, sizeof(wait), MSG_PEEK) == 0) {
            return "";
        }

        // 调节为非阻塞模式
        bool needResume = false;
        u_long mode = 0;
        ioctlsocket(FIONBIO, &mode);
        if (mode == 0) {
            mode = 1;
            ioctlsocket(FIONBIO, &mode);
            needResume = true;
        }
        
        // 循环接收
        std::string res;
        int n = 0;
        bool recvOver = false;
        while (!recvOver) {
            char buf[1024] = {0};
            int totalRecv = 0;
            while ((n = recv(buf, len - totalRecv))) {
                if (n == SOCKET_ERROR) {
                    recvOver = true;
                    break;
                }
                
                totalRecv += n;
                if (totalRecv >= len) {
                    break;
                }
            }
            if (totalRecv) {
                res += std::string(buf, totalRecv);
            }
        }

        // 调节回阻塞模式
        if (needResume) {
            mode = 0;
            ioctlsocket(FIONBIO, &mode);
        }
        
        return res;
    }
    bool isClosed() {
        // 调节为非阻塞模式
        bool needResume = false;
        u_long mode = 0;
        ioctlsocket(FIONBIO, &mode);
        if (mode == 0) {
            mode = 1;
            ioctlsocket(FIONBIO, &mode);
            needResume = true;
        }

        // 检查是否关闭
        char test[5];
        if (recv(test, sizeof(test), MSG_PEEK) <= 0) {
            #ifdef _WIN32
            if (getLastError() != EAGAIN && getLastError() != WSAEWOULDBLOCK) {
                return true;
            }
            #else
            if (getLastError() != EAGAIN && getLastError() != EWOULDBLOCK) {
                return true;
            }
            #endif
        }

        // 调节回阻塞模式
        if (needResume) {
            mode = 0;
            ioctlsocket(FIONBIO, &mode);
        }
        
        return false;
    }
    int getLastError() {
        #ifdef _WIN32
        return WSAGetLastError();
        #else
        return errno;
        #endif
    }
};

class XServerSocket {
private:
    XSocket sock;
public:
    XServerSocket(u_short port): sock(AF_INET6) {
        sockaddr_in6 addr6{};
        addr6.sin6_family = AF_INET6;
        addr6.sin6_port = htons(port);
        addr6.sin6_addr = in6addr_any;

        sock.bind((sockaddr*)&addr6, sizeof(addr6));
        sock.listen();
    }
    SOCKET get_origin_socket() {
        return sock.get_origin_socket();
    }
    XSocket accept(sockaddr* addr = nullptr, int* addrlen = nullptr) {
        return sock.accept(addr, addrlen);
    }
};

}

#endif
