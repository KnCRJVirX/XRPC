#ifndef X_BUF
#define X_BUF

#include <string.h>
#include <stdint.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <variant>
#include <exception>
#include <stdexcept>
#include <memory>
#include <iostream>

#include "XDebugLog.hpp"

#define X_BUF_MAGIC             "XBUFPACK"
#define X_BUF_ITEM_NAME_MAX     50

namespace ProtoX {

class type_error : public std::invalid_argument {
    using std::invalid_argument::invalid_argument;
};

class magic_error : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct XBufEntry {
    char magic[8];
    uint64_t length;
    char payload[];

    static void deleter(XBufEntry* msg) {
        delete[] reinterpret_cast<char*>(msg);
    }
    static std::shared_ptr<XBufEntry> getInstance(uint64_t length) {
        auto res = std::shared_ptr<XBufEntry>(reinterpret_cast<XBufEntry*>(new char[sizeof(XBufEntry) + length]), deleter);
        memcpy(res->magic, X_BUF_MAGIC, 8);
        res->length = length;
        return res;
    }

    uint64_t getTotalLength() {
        return sizeof(XBufEntry) + length;
    }
};

enum class XBufDataType : uint64_t {
    Int = 0,
    Real = 1,
    String = 2,
    Binary = 3,
    Map = 4,
    Vector = 5,
    Message = 6
};

class XBuf;
using Int = int64_t;
using Real = double;
using String = std::string;
using Binary = std::vector<unsigned char>;
using XBufMsg = XBuf;

using XMapKey = std::variant<Int, Real, String>;
using XVolumeItem = std::variant<Int, Real, String, Binary, XBufMsg>;
using Map = std::map<XMapKey, XVolumeItem>;
using Vector = std::vector<XVolumeItem>;

using XBufItem = std::variant<Int, Real, String, Binary, Map, Vector, XBufMsg>;

// 键值类型模板
template<typename T>
concept XItem = std::same_as<std::remove_cvref_t<T>, Int> || 
                std::same_as<std::remove_cvref_t<T>, Real> ||
                std::same_as<std::remove_cvref_t<T>, String> ||
                std::same_as<std::remove_cvref_t<T>, Binary> ||
                std::same_as<std::remove_cvref_t<T>, XBufMsg> ||
                std::same_as<std::remove_cvref_t<T>, Vector> ||
                std::same_as<std::remove_cvref_t<T>, Map>;
template<typename T>
concept XKey = std::same_as<std::remove_cvref_t<T>, Int> || 
               std::same_as<std::remove_cvref_t<T>, Real> || 
               std::same_as<std::remove_cvref_t<T>, String>;
template<typename T>
concept XValue = std::same_as<std::remove_cvref_t<T>, Int> || 
                 std::same_as<std::remove_cvref_t<T>, Real> || 
                 std::same_as<std::remove_cvref_t<T>, String> || 
                 std::same_as<std::remove_cvref_t<T>, Binary> ||
                 std::same_as<std::remove_cvref_t<T>, XBufMsg>;

struct XBufItemEntry;

struct XBufItemNameEntry {
    uint64_t length;
    char str[];

    static XBufItemNameEntry* getEntry(XBufItemEntry* item);
    uint64_t getTotalLength() {
        return sizeof(XBufItemNameEntry) + length;
    }
};

struct XBufItemEntry {
    XBufDataType type;
    uint64_t length;
    char data[];

    static void deleter(XBufItemEntry* item) {
        delete[] reinterpret_cast<char*>(item);
    }
    static std::shared_ptr<XBufItemEntry> getInstance(XBufDataType t, const std::string& itemName, uint64_t valueSectionLength) {
        uint64_t dataLength = sizeof(XBufItemNameEntry) + itemName.length() + 1 + valueSectionLength;
        auto res = std::shared_ptr<XBufItemEntry>(reinterpret_cast<XBufItemEntry*>(new char[sizeof(XBufItemEntry) + dataLength]), deleter);
        res->type = t;
        res->length = dataLength;

        XBufItemNameEntry* name = XBufItemNameEntry::getEntry(res.get());
        name->length = itemName.length() + 1;
        memcpy(name->str, itemName.data(), itemName.length());
        name->str[itemName.length()] = 0;

        return res;
    }
    uint64_t getTotalLength() {
        return sizeof(XBufItemEntry) + length;
    }
};

inline XBufItemNameEntry* XBufItemNameEntry::getEntry(XBufItemEntry* item) {
    return reinterpret_cast<XBufItemNameEntry*>(item->data);
}

struct XBufItemValueEntry {
    XBufDataType type;
    uint64_t length;
    char data[];

    static void deleter(XBufItemValueEntry* value) {
        delete[] reinterpret_cast<char*>(value);
    }
    static std::shared_ptr<XBufItemValueEntry> getInstance(XBufDataType t, uint64_t dataLength) {
        auto res = std::shared_ptr<XBufItemValueEntry>(reinterpret_cast<XBufItemValueEntry*>(new char[sizeof(XBufItemValueEntry) + dataLength]), deleter);
        res->type = t;
        res->length = dataLength;
        return res;
    }
    static XBufItemValueEntry* getEntry(XBufItemEntry* item) {
        XBufItemNameEntry* name = XBufItemNameEntry::getEntry(item);
        return reinterpret_cast<XBufItemValueEntry*>(item->data + sizeof(XBufItemNameEntry) + name->length);
    }
    uint64_t getTotalLength() {
        return sizeof(XBufItemValueEntry) + length;
    }
};

// XBuf数据基类
class DataObjectBase {
public:
    virtual int x_dump(XBuf& xbuf) const noexcept = 0;
    virtual int x_load(XBuf& xbuf) noexcept = 0;
};

// XBuf数据基类匹配模板
template <typename T>
concept DataObject = std::is_base_of_v<DataObjectBase, std::remove_reference_t<T>>;

// 可以被XBuf存储的类型匹配模板
template <typename T>
concept XVector = requires {typename T::value_type;} && XValue<typename T::value_type>;
template <typename T>
concept XMap = requires { typename T::key_type; typename T::mapped_type;} && XKey<typename T::key_type> && XValue<typename T::mapped_type>;
template <typename T>
concept XDataVec = requires {typename T::value_type; } && DataObject<typename T::value_type>;
template<typename T>
concept XBufData =  std::same_as<std::remove_cvref_t<T>, Int> ||
                    std::same_as<std::remove_cvref_t<T>, Real> ||
                    std::same_as<std::remove_cvref_t<T>, String> ||
                    std::same_as<std::remove_cvref_t<T>, Binary> ||
                    std::same_as<std::remove_cvref_t<T>, XBufMsg> ||
                    std::same_as<std::remove_cvref_t<T>, Vector> ||
                    std::same_as<std::remove_cvref_t<T>, Map> ||
                    XDataVec<T> ||
                    XVector<T> ||
                    XMap<T> ||
                    DataObject<T>;

// 简化读写属性流程
#define X_STRINGIFY(x) #x
#define SetAttr(xBufRef, dataPtr, attr) (xBufRef).setArg(X_STRINGIFY(attr), (dataPtr)->attr)
#define DefSetAttr(dataPtr, attr) SetAttr(xbuf, dataPtr, attr)
#define DefSetThisAttr(attr) DefSetAttr(this, attr)
#define DSTAttr(attr) DefSetThisAttr(attr)

#define GetAttr(xBufRef, dataPtr, attr, attrType) ((dataPtr)->attr = (xBufRef).getArg<attrType>(X_STRINGIFY(attr)))
#define DefGetAttr(dataPtr, attr, attrType) GetAttr(xbuf, dataPtr, attr, attrType)
#define DefGetThisAttr(attr, attrType) DefGetAttr(this, attr, attrType)
#define DGTAttr(attr, attrType) DefGetThisAttr(attr, attrType)

#define SetArg(xBufRef, arg) (xBufRef).setArg(X_STRINGIFY(arg), arg)
#define DefSetArg(arg) SetArg(args, arg)
#define SetRetArg(arg) SetArg(ret, arg)

#define GetArg(xBufRef, arg, argType) argType arg = (xBufRef).getArg<argType>(X_STRINGIFY(arg))
#define DefGetArg(arg, argType) GetArg(args, arg, argType)
#define GetRetArg(arg, argType) GetArg(ret, arg, argType)

class XBuf {
public:
    std::map<std::string, XBufItem> datas;
    XBuf() {}

    template <XItem I>
    void setArg(const char* argName, I&& arg) {
        datas[argName] = std::forward<I>(arg);
    }
    template <XValue V>
    void setArg(const char* argName, const std::vector<V>& arg) {
        Vector v;
        for (auto&& elem : arg) {
            v.push_back(elem);
        }
        datas[argName] = v;
    }
    template <XDataVec DV>
    void setArg(const char* argName, const DV& arg) {
        Vector v;
        size_t len = arg.size();
        for (size_t i = 0; i < len; ++i) {
            XBuf e;
            e.dumpObj(arg[i]);
            v.push_back(e);
        }
        datas[argName] = v;
    }
    void setArg(const char* argName, const DataObjectBase& arg) {
        XBuf xbuf;
        xbuf.dumpObj(arg);
        datas[argName] = xbuf;
    }
    template<XKey K, XValue V>
    void setArg(const char* argName, std::map<K, V>& arg) {
        Map m;
        for (auto& [k, v] : arg) {
            m[k] = v;
        }
        datas[argName] = m;
    }
    template <DataObject T>
    int dumpObj(T& obj) {
        return obj.x_dump(*this);
    }

    template <XItem T>
    T getArg(const std::string& argName) {
        T res{};
        if (datas.find(argName) != datas.end()) {
            std::visit([&](auto&& vArg) {
                using U = std::decay_t<decltype(vArg)>;
                if constexpr (std::is_same_v<T, U>) {
                    res = vArg;
                }
            }, datas[argName]);
        }
        return res;
    }
    template <DataObject T>
    T getArg(const std::string& argName) {
        T res{};
        if (datas.find(argName) != datas.end()) {
            std::visit([&] (auto&& vArg) {
                using VT = std::decay_t<decltype(vArg)>;
                if constexpr (std::same_as<VT, XBuf>) {
                    res = vArg.template loadObj<T>();
                }
            }, datas[argName]);
        }
        return res;
    }
    template <typename T>
    requires (std::same_as<T, std::vector<Int>> || 
              std::same_as<T, std::vector<Real>> || 
              std::same_as<T, std::vector<String>> || 
              std::same_as<T, std::vector<Binary>> || 
              std::same_as<T, std::vector<XBufMsg>>)
    T getArg(const std::string& argName) {
        T res;
        using Elem = typename T::value_type;
        if (datas.find(argName) != datas.end()) {
            // visit 参数，检查是否为Vector
            std::visit([&](auto&& vArg) {
                using VT = std::decay_t<decltype(vArg)>;
                if constexpr (std::same_as<VT, Vector>) {
                    // 循环visit每一个元素，检查类型是否正确
                    for (auto&& elem : vArg) {
                        std::visit([&](auto&& vElem) {
                            using ET = std::decay_t<decltype(vElem)>;
                            if constexpr (std::same_as<Elem, ET>) {
                                res.push_back(vElem);;
                            }
                        }, elem);
                    }
                }
            }, datas[argName]);
        }
        return res;
    }
    template <XKey K, XValue V>
    std::map<K, V> getArg(const std::string& argName) {
        std::map<K, V> res;
        if (datas.find(argName) != datas.end()) {
            std::visit([&](auto&& vArg) {
                using MT = std::decay_t<decltype(vArg)>;
                if constexpr (std::same_as<MT, Map>) {
                    for (auto&& [k, v] : vArg) {
                        std::visit([&](auto&& vK, auto&& vV) {
                            using KT = std::decay_t<decltype(vK)>;
                            using VT = std::decay_t<decltype(vV)>;
                            if constexpr (std::same_as<KT, K> && std::same_as<VT, V>) {
                                res[vK] = vV;
                            }
                        }, k, v);
                    }
                }
            }, datas[argName]);
        }
        return res;
    }
    template <XDataVec T>
    T getArg(const std::string& argName) {
        T res;
        using ObjT = T::value_type;
        if (datas.find(argName) != datas.end()) {
            std::visit([&](auto&& vArg) {
                using VT = std::decay_t<decltype(vArg)>;
                if constexpr (std::same_as<VT, Vector>) {
                    for (auto&& elem : vArg) {
                        std::visit([&](auto&& vElem) {
                            using ET = std::decay_t<decltype(vElem)>;
                            if constexpr (std::same_as<ET, XBuf>) {
                                res.push_back(vElem.template loadObj<ObjT>());
                            }
                        }, elem);
                    }
                }
            }, datas[argName]);
        }
        return res;
    }
    template <DataObject T>
    requires std::constructible_from<T, XBuf>
    T loadObj() {
        return T{*this};
    }
    template <DataObject T>
    requires (std::constructible_from<T> && !std::constructible_from<T, XBuf>)
    T loadObj() {
        T res{};
        res.x_load(*this);
        return res;
    }

    bool hasAttr(const std::string& attrName) {
        return datas.find(attrName) != datas.end();
    }
    bool hasAttr(const std::string& attrName, XBufDataType type) {
        if (datas.find(attrName) != datas.end()) {
            return datas[attrName].index() == static_cast<size_t>(type);
        }
        return false;
    }
};

class XBufDecoder {
protected:
    XBufEntry* msg;

public:
    // 解析项名（变量名）
    static std::string getItemName(XBufItemEntry* item) {
        auto name = XBufItemNameEntry::getEntry(item);
        if (name->length) {
            name->str[name->length - 1] = 0;
            return std::string(name->str);
        }
        return "";
    }

    // 解析长度
    static uint64_t getItemTotalLength(XBufItemEntry* item) {
        return sizeof(XBufItemEntry) + item->length;
    }

    // 解析单元数据
    static XBufItem parseInt(XBufItemValueEntry* value) {
        Int res = *reinterpret_cast<Int*>(value->data);
        return res;
    }
    static XBufItem parseReal(XBufItemValueEntry* value) {
        Real res = *reinterpret_cast<Real*>(value->data);
        return res;
    }
    static XBufItem parseString(XBufItemValueEntry* value) {
        String res;
        value->data[value->length - 1] = 0;
        res = String(value->data);
        return res;
    }
    static XBufItem parseBinary(XBufItemValueEntry* value) {
        Binary res;
        res.insert(res.end(), value->data, value->data + value->length);
        return res;
    }
    static XBufItem parseMap(XBufItemEntry* item) {
        Map res;
        char* cur = reinterpret_cast<char*>(XBufItemValueEntry::getEntry(item));
        while (cur < item->data + item->length) {
            auto keyPtr = reinterpret_cast<XBufItemValueEntry*>(cur);
            XMapKey key = parseMapKey(keyPtr);
            cur += keyPtr->getTotalLength();

            auto valPtr = reinterpret_cast<XBufItemValueEntry*>(cur);
            XVolumeItem val = parseVolItem(valPtr);
            cur += valPtr->getTotalLength();

            res.insert(std::pair(key, val));
        }
        return res;
    }
    static XBufItem parseVector(XBufItemEntry* item) {
        Vector res;
        char* cur = reinterpret_cast<char*>(XBufItemValueEntry::getEntry(item));
        while (cur < item->data + item->length) {
            auto itemPtr = reinterpret_cast<XBufItemValueEntry*>(cur);
            XVolumeItem elem = parseVolItem(itemPtr);
            res.push_back(elem);

            cur += itemPtr->getTotalLength();
        }
        return res;
    }
    static XBufItem parseMessage(XBufItemValueEntry* value) {
        auto msg = reinterpret_cast<XBufEntry*>(value->data);
        return XBufDecoder(msg).decode();
    }

    // 分发解析
    static XBufItem parseItem(XBufItemEntry* item) {
        auto valEntry = XBufItemValueEntry::getEntry(item);
        switch (item->type) {
            case XBufDataType::Int:         return parseInt(valEntry);
            case XBufDataType::Real:        return parseReal(valEntry);
            case XBufDataType::String:      return parseString(valEntry);
            case XBufDataType::Binary:      return parseBinary(valEntry);
            case XBufDataType::Map:         return parseMap(item);
            case XBufDataType::Vector:      return parseVector(item);
            case XBufDataType::Message:     return parseMessage(valEntry);
            default:                        
                throw type_error("Unknown type: " + std::to_string(static_cast<uint64_t>(item->type)));
        }
        return 0;
    }
    static XBufItem parseItemVal(XBufItemValueEntry* value) {
        switch (value->type) {
            case XBufDataType::Int:         return parseInt(value);
            case XBufDataType::Real:        return parseReal(value);
            case XBufDataType::String:      return parseString(value);
            case XBufDataType::Binary:      return parseBinary(value);
            case XBufDataType::Message:     return parseMessage(value);
            default:                        
                throw type_error("Unknown type: " + std::to_string(static_cast<uint64_t>(value->type)));
        }
        return 0;
    }
    static XVolumeItem parseVolItem(XBufItemValueEntry* item) {
        auto data = parseItemVal(item);
        XVolumeItem res;

        std::visit([&](auto&& val) {
            using T = std::decay_t<decltype(val)>;
            if constexpr (
                std::is_same_v<T, Int> ||
                std::is_same_v<T, Real> ||
                std::is_same_v<T, String> ||
                std::is_same_v<T, Binary> ||
                std::is_same_v<T, XBufMsg>
            ) {
                res = val;
            } else {
                throw type_error("Type: " + std::to_string(static_cast<uint64_t>(item->type)) + " cannot cast to XVolumeItem");
            }
        }, data);

        return res;
    }
    static XMapKey parseMapKey(XBufItemValueEntry* item) {
        auto data = parseItemVal(item);
        XMapKey res;

        std::visit([&](auto&& val) {
            using T = std::decay_t<decltype(val)>;
            if constexpr (
                std::is_same_v<T, Int> ||
                std::is_same_v<T, Real> ||
                std::is_same_v<T, String>
            ) {
                res = val;
            } else {
                throw type_error("Type: " + std::to_string(static_cast<uint64_t>(item->type)) + " cannot cast to XMapKey");
            }
        }, data);

        return res;
    }

    XBufDecoder (XBufEntry* xBufMsg) {
        msg = xBufMsg;
    }
    XBuf decode() {
        XBuf res;
        if (memcmp(msg->magic, X_BUF_MAGIC, 8)) {
            throw magic_error("XBuf magic error");
        }
        uint64_t len = msg->length;
        char* cur = msg->payload;
        while (cur < msg->payload + len) {
            auto itemPtr = reinterpret_cast<XBufItemEntry*>(cur);
            std::string itemName = getItemName(itemPtr);
            XBufItem item = parseItem(itemPtr);
            res.datas[itemName] = item;

            cur += itemPtr->getTotalLength();
        }
        return res;
    }
};

class XBufEncoder {
protected:
    XBuf& xbuf;
public:

    // 建立（序列化）单元数据
    static std::shared_ptr<XBufItemValueEntry> buildInt(const Int& value) {
        auto res = XBufItemValueEntry::getInstance(XBufDataType::Int, sizeof(Int));
        *reinterpret_cast<Int*>(res->data) = value;
        return res;
    }
    static std::shared_ptr<XBufItemValueEntry> buildReal(const Real& value) {
        auto res = XBufItemValueEntry::getInstance(XBufDataType::Real, sizeof(Real));
        *reinterpret_cast<Real*>(res->data) = value;
        return res;
    }
    static std::shared_ptr<XBufItemValueEntry> buildString(const String& value) {
        auto res = XBufItemValueEntry::getInstance(XBufDataType::String, value.length() + 1);
        memcpy(res->data, value.c_str(), value.length());
        res->data[res->length - 1] = 0;
        return res;
    }
    static std::shared_ptr<XBufItemValueEntry> buildBinary(const Binary& value) {
        auto res = XBufItemValueEntry::getInstance(XBufDataType::Binary, value.size());
        memcpy(res->data, value.data(), value.size());
        return res;
    }
    static std::shared_ptr<XBufItemValueEntry> buildMessage(const XBufMsg& msg) {
        auto value = XBufEncoder(const_cast<XBufMsg&>(msg)).encode();
        auto res = XBufItemValueEntry::getInstance(XBufDataType::Message, value->getTotalLength());
        memcpy(res->data, value.get(), value->getTotalLength());
        return res;
    }

    // 建立（序列化）容器数据
    static std::shared_ptr<XBufItemEntry> buildMap(const std::string& itemName, const Map& m) {
        // 建立单元数据
        uint64_t totalLen = 0;
        std::vector<std::shared_ptr<XBufItemValueEntry>> keys;
        std::vector<std::shared_ptr<XBufItemValueEntry>> vals;
        for (auto& [mapKey, mapVal] : m) {
            std::shared_ptr<XBufItemValueEntry> key = buildMapKey(mapKey);
            std::shared_ptr<XBufItemValueEntry> val = buildItemValue(mapVal);
            keys.push_back(key);
            vals.push_back(val);
            totalLen += key->getTotalLength() + val->getTotalLength();
        }
    
        // 分配空间，组合
        auto res = XBufItemEntry::getInstance(XBufDataType::Map, itemName, totalLen);
        char* cur = reinterpret_cast<char*>(XBufItemValueEntry::getEntry(res.get()));
        size_t l = keys.size();
        for (size_t i = 0; i < l; ++i) {
            uint64_t lKey = keys[i]->getTotalLength();
            memcpy(cur, keys[i].get(), lKey);
            cur += lKey;

            uint64_t lVal = vals[i]->getTotalLength();
            memcpy(cur, vals[i].get(), lVal);
            cur += lVal;
        }
        
        return res;
    }
    static std::shared_ptr<XBufItemEntry> buildVector(const std::string& itemName, const Vector& vec) {
        // 建立单元数据
        uint64_t totelLen = 0;
        std::vector<std::shared_ptr<XBufItemValueEntry>> elems;
        for (auto& vecElem : vec) {
            std::shared_ptr<XBufItemValueEntry> elem = buildItemValue(vecElem);
            elems.push_back(elem);
            totelLen += elem->getTotalLength();
        }
        
        // 分配空间，组合
        auto res = XBufItemEntry::getInstance(XBufDataType::Vector, itemName, totelLen);
        char* cur = reinterpret_cast<char*>(XBufItemValueEntry::getEntry(res.get()));
        size_t l = elems.size();
        for (size_t i = 0; i < l; ++i) {
            uint64_t lElem = elems[i]->getTotalLength();
            memcpy(cur, elems[i].get(), lElem);
            cur += lElem;
        }
        
        return res;
    }

    static std::shared_ptr<XBufItemEntry> buildItem(const std::string& itemName, const XBufItem& item) {
        return std::visit([&](auto&& vItem) {
            using T = std::decay_t<decltype(vItem)>;
            if constexpr (std::is_same_v<T, Int> ||
                          std::is_same_v<T, Real> ||
                          std::is_same_v<T, String> ||
                          std::is_same_v<T, Binary> ||
                          std::is_same_v<T, XBufMsg>
            ) {
                std::shared_ptr<XBufItemValueEntry> value = buildItemValue(vItem);
                auto res = XBufItemEntry::getInstance(value->type, itemName, value->getTotalLength());
                memcpy(XBufItemValueEntry::getEntry(res.get()), value.get(), value->getTotalLength());
                return res;
            } else if constexpr (std::is_same_v<T, Map>) {
                return buildMap(itemName, vItem);
            } else if constexpr (std::is_same_v<T, Vector>) {
                return buildVector(itemName, vItem);
            } else {
                #ifndef NDEBUG
                debugLog() << "Connot build type: " << typeid(T).name() << '\n';
                #endif
            }
        }, item);
    }
    static std::shared_ptr<XBufItemValueEntry> buildItemValue(const XVolumeItem& volItem) {
        return std::visit([&](auto&& vVolItem) {
            using T = std::decay_t<decltype(vVolItem)>;
            if constexpr (std::is_same_v<T, Int>) {
                return buildInt(vVolItem);
            } else if constexpr (std::is_same_v<T, Real>) {
                return buildReal(vVolItem);
            } else if constexpr (std::is_same_v<T, String>) {
                return buildString(vVolItem);
            } else if constexpr (std::is_same_v<T, Binary>) {
                return buildBinary(vVolItem);
            } else if constexpr (std::is_same_v<T, XBufMsg>) {
                return buildMessage(vVolItem);
            } else {
                throw type_error("Type: " + std::to_string(static_cast<uint64_t>(volItem.index())) + " cannot cast to XItemValue");
            }
        }, volItem);
    }
    static std::shared_ptr<XBufItemValueEntry> buildMapKey(const XMapKey& key) {
        return std::visit([&](auto&& vKey) {
            using T = std::decay_t<decltype(vKey)>;
            if constexpr (std::is_same_v<T, Int>) {
                return buildInt(vKey);
            } else if constexpr (std::is_same_v<T, Real>) {
                return buildReal(vKey);
            } else if constexpr (std::is_same_v<T, String>) {
                return buildString(vKey);
            } else {
                throw type_error("Type: " + std::to_string(static_cast<uint64_t>(key.index())) + " cannot cast to XMapKey");
            }
        }, key);
    }

    XBufEncoder(XBuf& _xbuf): xbuf(_xbuf) {}
    std::shared_ptr<XBufEntry> encode() {
        std::vector<std::shared_ptr<XBufItemEntry>> items;
        uint64_t totalLen = 0;
        for (auto& [itemName, itemValue] : xbuf.datas) {
            std::shared_ptr<XBufItemEntry> item = buildItem(itemName, itemValue);
            items.push_back(item);
            totalLen += item->getTotalLength();
        }

        auto res = XBufEntry::getInstance(totalLen);
        char* cur = reinterpret_cast<char*>(res->payload);
        for (auto& it : items) {
            uint64_t lItem = it->getTotalLength();
            memcpy(cur, it.get(), lItem);
            cur += lItem;
        }
        
        return res;
    }
};
    
}


#endif
