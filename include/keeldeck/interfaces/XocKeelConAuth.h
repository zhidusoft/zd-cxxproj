#pragma once

#include "XocExport.h"
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <functional>

class QNetworkRequest;
class QObject;
class QWidget;

/**
 * @brief Non-sensitive KeelCon account session snapshot exposed across the plugin ABI (ABI v12).
 *
 * Plaintext Bearer tokens (`kc_tok_*`) stay confined inside keeldeck_core and are NEVER exposed
 * across the plugin boundary. Plugins authenticate outbound HTTP requests exclusively via
 * xocKeelConApplyAuthHeader().
 */
struct XocKeelConSessionInfo {
    bool loggedIn{false};
    quint64 sessionRevision{0};
    QString origin;
    QString userId;
    QString email;
    QString name;
    bool isAdmin{false};
    QString expiresAt;
    QStringList scopes;
};

/**
 * @brief Normalize a URL or origin into canonical lowercase `scheme://host:port`.
 *
 * Applies default ports (`https` -> `:443`, `http` -> `:80`), brackets IPv6 literals
 * (e.g. `http://[::1]:80`), strips paths/queries/fragments, and rejects URLs with
 * embedded credentials (`user:pass@...`), unsupported schemes, or invalid ports.
 * Returns an empty string on invalid input.
 */
XOC_API QString xocKeelConNormalizeOrigin(const QString& rawUrlOrOrigin);

/**
 * @brief Fail-closed credential security gate for a URL or origin.
 *
 * Returns true ONLY for valid `https://` origins or loopback `http://` origins
 * (`localhost`, `127.0.0.1`, `[::1]`). Non-loopback `http://` and all other schemes
 * are strictly rejected.
 */
XOC_API bool xocKeelConIsAllowedOrigin(const QString& rawUrlOrOrigin);

/**
 * @brief Return the canonical default KeelCon origin (defaults to `https://keelcon.com:443`).
 */
XOC_API QString xocKeelConDefaultOrigin();

/**
 * @brief Return the current non-sensitive session snapshot for `origin`.
 *
 * Passing an empty `origin` queries xocKeelConDefaultOrigin(). Non-canonical URLs
 * (e.g. `https://keelcon.com/api/keq/v1`) are normalized automatically.
 * Never returns plaintext credentials.
 */
XOC_API XocKeelConSessionInfo xocKeelConSession(const QString& origin = QString());

/**
 * @brief Inject `Authorization: Bearer <token>` into `req` when same-origin and allowed.
 *
 * Verifies that `req.url()` and `expectedOrigin` (defaults to xocKeelConDefaultOrigin()
 * when empty) normalize to the exact same allowed origin (`https://` or loopback `http://`),
 * and that an active non-expired session exists for that origin.
 *
 * On any failure (cross-origin mismatch, disallowed scheme/host, missing/expired token),
 * removes any existing `Authorization` header on `req`, writes 0 to `outSessionRevision`
 * (if non-null), and returns false.
 *
 * When `outSessionRevision` is non-null and injection succeeds, writes the exact session
 * revision matching the injected token so callers can pass it to
 * xocKeelConNotifyUnauthorized() on HTTP 401 without race conditions.
 * If `req` has no explicit RedirectPolicyAttribute set, sets ManualRedirectPolicy to
 * prevent accidental cross-origin Bearer token forwarding on HTTP redirects.
 */
XOC_API bool xocKeelConApplyAuthHeader(QNetworkRequest& req,
                                       const QString& expectedOrigin = QString(),
                                       quint64* outSessionRevision = nullptr);

/**
 * @brief Open the unified KeelDeck KeelCon sign-in dialog for `origin`.
 *
 * Passing an empty `origin` targets xocKeelConDefaultOrigin(). Safe to invoke from any
 * thread (marshals to the GUI thread); uses heap-allocated modal dialog with QPointer
 * guards so destroying `parent` cannot trigger use-after-free.
 *
 * `done(ok, error)` is invoked once when sign-in succeeds, fails, or is cancelled.
 */
XOC_API void xocKeelConPromptSignIn(
    QWidget* parent,
    const QString& origin,
    std::function<void(bool ok, const QString& error)> done = {});

/**
 * @brief Sign out of `origin` (defaults to xocKeelConDefaultOrigin()).
 *
 * Immediately clears in-memory secrets, removes the OS credential store entry, purges
 * legacy plaintext registry tokens, bumps sessionRevision, and broadcasts auth-changed
 * notifications. Also sends a best-effort `POST /api/auth/v1/logout` to soft-revoke the
 * cloud token before invoking `done`.
 */
XOC_API void xocKeelConSignOut(const QString& origin = QString(),
                               std::function<void()> done = {});

/**
 * @brief Report an HTTP 401 Unauthorized observed by a plugin for `origin`.
 *
 * Debounced by `sessionRevision`: stale 401 notifications from older requests (where
 * `sessionRevision` does not match the current active session revision) are ignored so
 * late failures never kick out a newly established session. For a matching active
 * revision, the host deduplicates a `GET /api/auth/v1/me` check and clears/broadcasts
 * if the token is invalid or revoked.
 */
XOC_API void xocKeelConNotifyUnauthorized(const QString& origin, quint64 sessionRevision);

/**
 * @brief Subscribe to in-process KeelCon auth state changes for any origin.
 *
 * The callback receives the canonical `origin` key whenever sign-in, sign-out, token
 * refresh, metadata update, or 401 invalidation occurs. Automatically disconnects when
 * `context` is destroyed (zero dangling callbacks). Does nothing if `context` is null.
 */
XOC_API void xocKeelConSubscribeAuthChanged(
    QObject* context,
    std::function<void(const QString& origin)> callback);
