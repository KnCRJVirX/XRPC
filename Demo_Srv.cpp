#include <iostream>
#include <string>
#include <fstream>
#include <filesystem>
#include <print>
namespace fs = std::filesystem;

#include "XRPC.hpp"

#define STRINGIFY(x) #x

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

class UserMgr {
public:
    std::map<ProtoX::Int, UserInfo> userInfoList;

    UserInfo getUserInfo(ProtoX::Int userId) {
        if (userInfoList.find(userId) != userInfoList.end()) {
            #ifndef NDEBUG
            std::cerr << "Result: " << userInfoList[userId].name << '\n';
            #endif

            return userInfoList[userId];
        }
        return {};
    }
    XRPCStatus getUserInfoInvoke(ProtoX::XBuf& args, ProtoX::XBuf& ret) {
        DefGetArg(userId, int64_t);

        #ifndef NDEBUG
        std::cerr << "Recv RPC: getUserInfo(" << userId << ")" << '\n';
        #endif

        UserInfo res = getUserInfo(userId);
        ret.dumpObj(res);
        return ProtoX::XRPCStatus::Success;
    }

    std::vector<UserInfo> getUserList() {
        std::vector<UserInfo> res;
        for (auto&& [k, v] : userInfoList) {
            res.push_back(v);
        }
        return res;
    }
    XRPCStatus getUserListInvoke(ProtoX::XBuf& args, ProtoX::XBuf& ret) {
        #ifndef NDEBUG
        std::cerr << "Recv RPC: getUserList()" << '\n';
        #endif

        auto res = getUserList();
        ProtoX::Vector result;
        for (auto&& elem : res) {
            XBuf elemXbuf;
            elemXbuf.dumpObj(elem);
            result.push_back(elemXbuf);
        }
        SetRetArg(result);
        return XRPCStatus::Success;
    }
};

XRPCStatus bigPing(XBuf& args, XBuf& res) {
    #ifndef NDEBUG
    #endif

    auto msg = args.getArg<std::string>("ping");
    res.setArg("pong", msg);
    return XRPCStatus::Success;
}

int fileTransfer(const std::string& fileName, ProtoX::Binary&& fileContent) {
    if (!fs::exists("recvFiles")) {
        fs::create_directories("recvFiles");
    }
    
    std::println("Recv file: {}, size: {:.2f} MB, Saving...", fileName, (double)fileContent.size() / 1024 / 1024);
    std::ofstream ofs{ "recvFiles/" + fileName, std::ios::binary | std::ios::out };
    ofs.write((char*)fileContent.data(), fileContent.size());
    ofs.close();
    std::println("OK.");
    return 0;
}

XRPCStatus fileTransferInvoke(XBuf& args, XBuf& res) {
    fileTransfer(args.getArg<std::string>("fileName"), args.getArg<ProtoX::Binary>("fileContent"));
    return XRPCStatus::Success;
}

int main(int argc, char const *argv[])
{
    std::string s;
    ProtoX::XRPCServer server(8888, 32);
    server.start();

    UserMgr userMgr;
    userMgr.userInfoList = {{55240622, {55240622, "CRJ", 114.514}},
                            {55240001, {55240601, "Alice", 520.1314}}};
    server.registerFunc("getUserInfo", &UserMgr::getUserInfoInvoke, &userMgr);
    server.registerFunc("getUserList", &UserMgr::getUserListInvoke, &userMgr);
    server.registerFunc("bigPing", bigPing);
    server.registerFunc(STRINGIFY(fileTransfer), fileTransferInvoke);

    while (true) {
        std::getline(std::cin, s);
        if (s == "/stop") {
            server.stop();
            break;
        }
    }
    return 0;
}
