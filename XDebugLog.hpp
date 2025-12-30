#ifndef X_DEBUG_LOG
#define X_DEBUG_LOG

#include <iostream>

#ifdef QT_VERSION
#include <QDebug>
#endif

namespace ProtoX {
#ifdef QT_VERSION
inline auto debugLog() {
    return qDebug();
}
#else
inline auto& debugLog() {
    return std::cerr;
}
#endif
};

#endif