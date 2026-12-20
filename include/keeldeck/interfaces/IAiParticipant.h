#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <cstdint>

/// 跨 DLL 传值结构：字段已冻结，任何字段改动必须递增 XOC_PLUGIN_ABI_VERSION；扩展一律放 extra。
struct XocAiContextSnapshot {
    QString domainId;         // "krto" | "keelsim" | "taijimpc"
    QString vmType;           // "KRto" | "KeelSim" | ...
    QString instanceName;
    QString projectUiKey;
    int64_t projectVersion = 0;
    bool isBusy = false;
    QString busyReason;
    QString activeView;       // "flowsheet" | "script" | "rts"
    QJsonObject selection;    // 作为非受信数据传入
    QJsonObject extra;
};

class IAiParticipant {
  public:
    virtual ~IAiParticipant() = default;
    virtual QString aiDomainId() const = 0;
    virtual XocAiContextSnapshot captureAiContext() const = 0;
    virtual QJsonArray queryAiMentions(const QString& prefix, int limit = 20) const = 0;
    virtual QJsonArray aiSlashCommands() const = 0;
    virtual bool handleAiUiDirective(const QJsonObject& directive) = 0;
};

#define XOC_AI_PARTICIPANT_IID "com.KeelDeck.IAiParticipant/1.0"
Q_DECLARE_INTERFACE(IAiParticipant, XOC_AI_PARTICIPANT_IID)
