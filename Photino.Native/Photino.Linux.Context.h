#pragma once

#include <webkit2/webkit2.h>
#include <map>
#include <stdexcept>
#include <string>

// GTK owns the UI thread. Only live views hold strong references to named contexts.
// Separate TLS policies must never share a manager or concurrently write the same store.
inline WebKitWebContext* PhotinoProfileContext(const std::string& key, bool relaxed)
{
    static std::map<std::string, WebKitWebContext*> contexts;
    const auto name = key + (relaxed ? "-relaxed" : "");
    auto found = contexts.find(name);
    if (found != contexts.end()) return WEBKIT_WEB_CONTEXT(g_object_ref(found->second));

    const auto suffix = "/Photino.Profiles/" + name;
    const auto data = g_get_user_data_dir() + suffix;
    const auto cache = g_get_user_cache_dir() + suffix;
    if (g_mkdir_with_parents(data.c_str(), 0700) || g_mkdir_with_parents(cache.c_str(), 0700))
        throw std::runtime_error("Cannot create the WebKit profile directories.");

    auto manager = webkit_website_data_manager_new("base-data-directory", data.c_str(),
        "base-cache-directory", cache.c_str(), nullptr);
    if (!manager) throw std::runtime_error("Cannot create the WebKit profile manager.");
    if (relaxed) webkit_website_data_manager_set_tls_errors_policy(manager, WEBKIT_TLS_ERRORS_POLICY_IGNORE);
    auto context = webkit_web_context_new_with_website_data_manager(manager);
    g_object_unref(manager);
    if (!context) throw std::runtime_error("Cannot open the WebKit profile.");
    webkit_cookie_manager_set_persistent_storage(webkit_web_context_get_cookie_manager(context),
        (data + "/cookies.sqlite").c_str(), WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    contexts.emplace(name, context);
    g_object_weak_ref(G_OBJECT(context), [](gpointer, GObject* object) {
        for (auto it = contexts.begin(); it != contexts.end(); ++it)
            if (G_OBJECT(it->second) == object) {
                contexts.erase(it);
                break;
            }
    }, nullptr);
    return context;
}

// TLS policy belongs to the data manager. Keep the default context strict and
// share a separate process-lifetime context only among explicit opt-outs.
inline WebKitWebContext* PhotinoWebContext(bool ignoreCertificateErrors)
{
    if (!ignoreCertificateErrors) return webkit_web_context_get_default();
    static auto relaxed = [] {
        auto context = webkit_web_context_new();
        auto manager = webkit_web_context_get_website_data_manager(context);
        webkit_website_data_manager_set_tls_errors_policy(manager, WEBKIT_TLS_ERRORS_POLICY_IGNORE);
        return context;
    }();
    return relaxed;
}
