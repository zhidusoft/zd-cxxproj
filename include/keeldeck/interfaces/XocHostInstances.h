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
 * 必须在主窗口（GUI）线程调用；非主窗口线程、主窗口尚未建立或无 Workspace 时返回空列表。
 *
 * 排序规则：
 * 1. 最近一次用户交互激活的 Host 节点排在首位且 `current == true`（包括在工程树中点击/选中
 *    Host 或实例，以及激活某个远程工程 Tab；切换到本地工程或选中树中的本地工程项会保留最近
 *    活跃 Host，不会被粘性的旧树选中覆盖）；若尚无交互记录则依次回退到当前激活远程工程所属
 *    Host、当前树选中 Host、首个已连接可用 Host、首个地址合法的 Host；
 * 2. 其余已连接的 Host；
 * 3. 其余未连接的 Host。
 */
XOC_API QList<XocHostEndpoint> xocWorkspaceHosts();

/**
 * @brief 异步查询指定 KeelHost（host:port）上的全部远程实例元数据（XocInstanceInfo）
 *
 * 可在任意线程调用：若在非主窗口线程发起，核心会自动将 Workspace Host 解析与已连接通道匹配
 * 投递到主窗口线程执行。
 *
 * - 若 host 为空，自动使用当前 Workspace 的当前/默认 Host 节点（见 xocWorkspaceHosts()）；
 * - 若目标 host:port 命中当前 Workspace 中已连接的 ProjectHost，优先复用其控制通道发 `listVM`
 *   （若该连接节点的代理尚未初始化，则异步退回其最近一次同步的实例快照）；否则临时建立一次
 *   `zmis` 查询并在完成后关闭；
 * - 回调始终投递到 context 所属线程（context 为空时投递到主线程；context 销毁后自动取消并
 *   丢弃回调）；errcode >= 0 表示成功。
 */
XOC_API void xocListInstances(const QString& host, quint16 port, QObject* context,
                              XocListInstancesCallback callback, int timeoutMs = 5000);
