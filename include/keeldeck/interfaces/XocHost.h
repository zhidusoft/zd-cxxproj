#pragma once

#include "XocExport.h"
#include "XocHostInstances.h"
#include "XocKeelConAuth.h"
#include <QByteArray>
#include <QIcon>
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <functional>

class QWidget;

/**
 * @brief 插件与主程序外壳之间的最小接触面
 *
 * 插件不能 include MainWindow.h（它带 zce 类型，没有 XOC_API 标注，而且主窗口不属于
 * 插件 ABI），但弹个对话框总得有父窗口、干完一件事总得往状态栏写一句、工具栏的图标
 * 总得跟着主题走。这里就是全部。
 */

/// 主窗口部件，用作插件对话框的 parent。主窗口尚未建立时返回 nullptr（照样能弹，只是无父窗口）
XOC_API QWidget* xocMainWindowWidget();

/// 往主窗口状态栏写一行；非 GUI 线程调用会自动投递
XOC_API void xocSetStatusText(const QString& text);

/**
 * @brief 按当前主题的前景色给 SVG 上色，返回可直接用的图标
 *
 * 与框架自己的菜单/工具栏图标同一条路径（MainWindow::createColorizedIcon），
 * 换主题时插件图标跟着一起变。主窗口尚未建立时返回空 QIcon。
 */
XOC_API QIcon xocColorizedIcon(const QString& svgPath, const QSize& size = QSize(24, 24));

/**
 * @brief 刷新主窗口的动作可用性（菜单/工具栏 enable 状态）
 *
 * 插件改了会影响动作状态的东西（例如某个视图的 UI 状态被持久化）之后调用。
 * 主窗口尚未建立时什么都不做。
 */
XOC_API void xocRefreshHostUi();

/**
 * @brief 把当前 Workspace 标记为已修改，并刷新动作状态与窗口标题
 *
 * 视图级 UI 设置属于 Workspace 级编辑：Host/Workspace 的信号通常已经刷过一遍动作状态，
 * 这里补最后一手，覆盖"动作在第一次 dirty 之后才重新绑定"以及"Workspace 早就是 dirty"
 * 这两种漏刷的情形。主窗口或当前 Workspace 不存在时只做能做的部分。
 */
XOC_API void xocMarkWorkspaceModified();

/// 兼容旧插件调用点，等价于 xocMarkWorkspaceModified()
XOC_API void xocMarkSolutionModified();

/**
 * @brief 取插件/工程类型在 branding.ini 的 [ProjectTypeNames] 段中配置的 OEM 显示名
 *
 * 例如 `[ProjectTypeNames] KeelTask=TaijiTask` 时，传入 `"KeelTask"` 返回 `"TaijiTask"`；
 * 未配置时返回 defaultName（若 defaultName 为空则返回去空白后的 pluginId）。
 */
XOC_API QString xocPluginDisplayName(const QString& pluginId,
                                     const QString& defaultName = QString());

// ---- ABI v11: AI Assistant, L3 Single-Use Ticket & Elevation PoP (v4.2 §6.1, R3-N3) ----

/// 唤起右侧 AI Dock。当 autoSend=true 时该回合强制 Plan 模式，extraContext 加数据围栏标注非受信。
XOC_API void xocOpenAiAssistant(const QString& initialPrompt = QString(),
                                const QJsonObject& extraContext = QJsonObject(),
                                bool autoSend = false);

/// 为人类高危单次交互申请一次性 Ed25519 L3Ticket（展示 K615/内容哈希 + xocConfirmYesNo + 口令 KDF-HMAC）。
XOC_API void xocRequestL3Ticket(
    const QString& targetInstance,
    const QString& action,
    const QString& targetName,
    const QByteArray& canonicalPayload,
    std::function<void(bool ok, const QString& sha256, const QString& ticket, const QString& err)> done);

/// 为人类连续交互（Python 控制台/脚本编辑试跑）申请 PoP 绑定作用域时效提权票据（<=900s、限指定 actions、绝不发给 Agent）。
XOC_API void xocRequestElevationTicket(
    const QString& targetInstance,
    const QStringList& actions,
    int ttlSeconds,
    int maxUses,
    std::function<void(bool ok, const QString& ticketHandle, const QString& err)> done);

/// 使用 keeldeck_core 内存中的临时 Ed25519 私钥对本次提权调用的原始 ZDS 业务参数摘要签发 PoP 证明（R2-M1/R2-N9/R3-N1）。
XOC_API bool xocSignElevationPop(const QString& ticketHandle,
                                 const QString& method,
                                 const QByteArray& argsDigestHex,
                                 int64_t* outPopSeq,
                                 QString* outPopSigB64Url,
                                 QString* outErr = nullptr);

/// 查询当前工程是否处于锁定态（锁定时禁止提权/审批，内存中短期密钥已擦除）。
XOC_API bool xocIsEngineerLocked();
