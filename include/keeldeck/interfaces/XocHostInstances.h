#pragma once

#include "XocExport.h"
#include "XocInstanceInfo.h"
#include <QList>
#include <QString>
#include <functional>

class QObject;

/**
 * @brief 当前 Workspace 中一个 Host 节点（ProjectHost）的只读端点描述
 *
 * 供本地工程插件（如 KeelTrend）自动发现当前 Host 节点及其上的远程实例，
 * 避免插件直接触碰 Workspace / MainWindow / libzce 内部类型。
 * 单独放在零 QtGui 依赖的头文件里，便于仅链 Qt6::Core 的无界面模块直接引用。
 */
struct XocHostEndpoint {
    QString name;
    QString host;
    quint16 port{0};
    bool connected{false};
    bool current{false};

    bool isValid() const noexcept { return !host.isEmpty() && port != 0; }
};

using XocListInstancesCallback =
    std::function<void(int errcode, const QString& errorMessage,
                       const QList<XocInstanceInfo>& instances)>;

/**
 * @brief 列出当前 Workspace 中已配置的 Host 节点端点
 *
 * 当前选中或最近活跃的 Host 节点排在首位且 `current == true`，其次为已连接的 Host，
 * 最后为其余 Host。主窗口尚未建立或无 Workspace 时返回空列表。
 */
XOC_API QList<XocHostEndpoint> xocWorkspaceHosts();

/**
 * @brief 异步查询指定 KeelHost（host:port）上的全部远程实例元数据（XocInstanceInfo）
 *
 * - 若 host 为空，自动使用当前 Workspace 的当前/默认 Host 节点（见 xocWorkspaceHosts()）；
 * - 若目标 host:port 命中当前 Workspace 中已连接的 ProjectHost，则复用其控制通道查询；
 *   否则临时建立一次 zmis 查询并在完成后关闭；
 * - 回调始终投递到 context 所属线程（context 销毁后自动丢弃）；errcode >= 0 表示成功。
 */
XOC_API void xocListInstances(const QString& host, quint16 port, QObject* context,
                              XocListInstancesCallback callback, int timeoutMs = 5000);
