#pragma once
#include <zce/zvm.h>
#include <cstdlib>

namespace zce { namespace zvm {
inline std::string rpcSetting(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

struct RpcClientSettings {
    std::string mode, ca, serverName, discoveryName, instanceName, clientCert, clientKey;
};

inline RpcClientSettings rpcClientDefaults() {
    return {rpcSetting("ZVM_RPC_MODE"), rpcSetting("ZVM_RPC_CA"), rpcSetting("ZVM_RPC_SERVER_NAME"),
            rpcSetting("ZVM_RPC_DISCOVERY_NAME"), rpcSetting("ZVM_RPC_INSTANCE_NAME"),
            rpcSetting("ZVM_RPC_CLIENT_CERT"), rpcSetting("ZVM_RPC_CLIENT_KEY")};
}

// Only opted-in TCP clients use this path. Leave legacy boot and local IPC alone.
template<class Stub>
ObjectPtr bootRpc(Stub stub, const RpcClientSettings& settings, const std::string& service, const std::string& host,
                  unsigned short port, bool discovery, int timeout,
                  std::function<void()> opened, std::function<void()> closed,
                  bool discoveredAddress = false) {
    const auto& mode = settings.mode;
    if (discoveredAddress && !mode.empty() && mode != "plain" && host.compare(0, 7, "pipe://") == 0) {
        ZCE_ERROR((ZLOG_ERROR, "Invalid remote RPC instance address for %s", service.c_str()));
        return ObjectPtr(nullptr);
    }
    if (host.compare(0, 7, "pipe://") == 0 || mode.empty() || mode == "plain")
        return stub->boot(service, host, port, false, timeout, std::move(opened), std::move(closed));
    TlsClientOptions opts;
    opts.verify = TlsClientOptions::VERIFY_REQUIRED;
    opts.ca_file = settings.ca;
    opts.server_name = discovery ? settings.discoveryName : settings.instanceName;
    if (opts.server_name.empty()) opts.server_name = settings.serverName;
    opts.cert_file = settings.clientCert;
    opts.key_file = settings.clientKey;
    if (mode != "tls" || opts.cert_file.empty() != opts.key_file.empty()) {
        ZCE_ERROR((ZLOG_ERROR, "Invalid RPC mode or client certificate pair for %s:%u", host.c_str(), port));
        return ObjectPtr(nullptr);
    }
    auto disconnected = [service, host, port, closed, discovery]() {
        ZCE_ERROR((ZLOG_ERROR, "TLS %s %s %s:%u disconnected, check peer mode, name and certificates",
                   discovery ? "discovery" : "instance", service.c_str(), host.c_str(), port));
        if (closed) closed();
    };
    return stub->boot(service, host, port, opts, timeout, std::move(opened), disconnected);
}
template<class Stub>
ObjectPtr bootRpc(Stub stub, const std::string& service, const std::string& host,
                  unsigned short port, bool discovery, int timeout,
                  std::function<void()> opened, std::function<void()> closed,
                  bool discoveredAddress = false) {
    return bootRpc(stub, rpcClientDefaults(), service, host, port, discovery, timeout,
                   std::move(opened), std::move(closed), discoveredAddress);
}
}}
