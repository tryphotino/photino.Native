#pragma once

#include <webkit2/webkit2.h>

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
