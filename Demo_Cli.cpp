#include <iostream>
#include <string>
#include <random>
#include <chrono>
#include <thread>
#include <fstream>
#include <print>
#include <filesystem>

namespace fs = std::filesystem;

#include "XRPC.hpp"

#define STRINGIFY(x) #x

ProtoX::XRPCClient client;

using ProtoX::XBuf;
using ProtoX::XRPCStatus;
using ProtoX::XBufDataType;

class UserInfo : public ProtoX::DataObjectBase {
public:
    ProtoX::Int id;
    ProtoX::String name;
    ProtoX::Real balance;
    int x_dump(XBuf& xbuf) const noexcept override {
        DSTAttr(id);
        DSTAttr(name);
        DSTAttr(balance);
        return 0;
    }
    int x_load(XBuf& xbuf) noexcept override {
        DGTAttr(id, ProtoX::Int);
        DGTAttr(name, ProtoX::String);
        DGTAttr(balance, ProtoX::Real);
        return 0;
    }
    UserInfo(): id(0), name(), balance(0) {}
    UserInfo(ProtoX::Int _id, const ProtoX::String& _name, ProtoX::Real _bal): id(_id), name(_name), balance(_bal){}
};


UserInfo getUserInfo(ProtoX::Int userId) {
    XBuf args, ret;
    DefSetArg(userId);
    XRPCStatus status = client.call("getUserInfo", args, ret);
    if (status == XRPCStatus::Success) {
        return ret.loadObj<UserInfo>();
    } else {
        throw std::runtime_error("Status: " + static_cast<uint64_t>(status));
    }
}

std::vector<UserInfo> getUserList() {
    XBuf args, ret;
    XRPCStatus status = client.call("getUserList", args, ret);
    if (status == XRPCStatus::Success) {
        ProtoX::Vector vec = ret.getArg<ProtoX::Vector>("result");
        std::vector<UserInfo> res;
        for (auto&& elem : vec) {
            res.push_back(std::get<ProtoX::XBufMsg>(elem).loadObj<UserInfo>());
        }
        return res;
    } else {
        throw std::runtime_error("getUserList(): Status: " + static_cast<uint64_t>(status));
    }
}

#define PING_SIZE 64 * 1024
XRPCStatus bigPing() {
    #ifndef NDEBUG
    std::cerr << "Send Ping\n";
    #endif

    // 生成随机Ping数据
    std::random_device rdd;
    std::mt19937 rng(rdd());
    std::uniform_int_distribution<> dis(33, 127);
    std::string s(PING_SIZE, '\0');
    for (size_t i = 0; i < PING_SIZE; i++) {
        s[i] = dis(rng);
    }
    
    XBuf args, res;
    args.setArg("ping", s);
    XRPCStatus status = client.call("bigPing", args, res);
    if (status == XRPCStatus::Success) {
        #ifndef NDEBUG
        std::cerr << "Recv pong\n";
        #endif

        return XRPCStatus::Success;
    } else {
        throw std::runtime_error("bigPing(): Cannot recv pong");
    }
}

#define FILE_READ_BUFSIZ 128 * 1024
int fileTransfer(const std::string& fileName) {
    std::ifstream sendFile{fileName, std::ios::binary | std::ios::in};
    ProtoX::Binary fileContent;
    auto readBuffer = std::make_unique<char[]>(FILE_READ_BUFSIZ);
    if (sendFile.is_open()) {
        // 获取大小
        sendFile.seekg(0, std::ios_base::end);
        size_t totalSize = sendFile.tellg();
        sendFile.seekg(0, std::ios_base::beg);
        
        while (!sendFile.eof()) {
            sendFile.read(readBuffer.get(), FILE_READ_BUFSIZ);
            fileContent.insert(fileContent.end(), readBuffer.get(), readBuffer.get() + FILE_READ_BUFSIZ);

            // 进度条
            size_t cur = (size_t)sendFile.tellg();
            cur = (cur <= totalSize) ? cur : totalSize;
            std::print("\rRead file {}/{}.", cur, totalSize);
        }
        std::println();

        std::println("Sending...");

        XBuf args, ret;
        fs::path sendFilePath(fileName);
        args.setArg(STRINGIFY(fileName), sendFilePath.filename().string());
        args.setArg(STRINGIFY(fileContent), std::move(fileContent));
        XRPCStatus status = client.call(__func__, args, ret);

        if (status == XRPCStatus::Success) {
            std::println("OK");
            return 0;
        } else {
            throw std::runtime_error("fileTransfer(): Status: " + static_cast<uint64_t>(status));
        }
    } else {
        throw std::runtime_error("fileTransfer(): File open error");
    }
}

int main(int argc, char const *argv[])
{
    client.connect("127.0.0.1", "8888");
    std::string s;
    while (true) {
        std::getline(std::cin, s);
        if (s == "/close") {
            break;
        }
        
        try {
            if (s == "ls") {
                auto res = getUserList();
                for (auto&& elem : res) {
                    std::println("Id: {}, Name: {}, Balance: {}", elem.id, elem.name, elem.balance);
                }
            } else if (s == "ping") {
                while (true) {
                    bigPing();
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            } else if (s == "trans") {
                std::string fileName;
                std::print("File name: ");
                std::getline(std::cin, fileName);
                fileTransfer(fileName);
            } else {
                auto res = getUserInfo(std::stoll(s));
                std::println("Id: {}, Name: {}, Balance: {}", res.id, res.name, res.balance);
            }
        } catch(const std::exception& e) {
            std::cerr << e.what() << '\n';
        }
    }
    
    return 0;
}
