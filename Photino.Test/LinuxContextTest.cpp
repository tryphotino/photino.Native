#include "../Photino.Native/Photino.Linux.Context.h"
#include <cassert>

int main(int argc, char** argv)
{
    gtk_init(&argc, &argv);
    auto strict = PhotinoWebContext(false);
    assert(strict == webkit_web_context_get_default());
    auto first = webkit_web_context_get_website_data_manager(strict);
    auto relaxed = PhotinoWebContext(true);
    auto second = webkit_web_context_get_website_data_manager(relaxed);
    assert(first != second);
    assert(PhotinoWebContext(false) == strict);
    assert(PhotinoWebContext(true) == relaxed);
    assert(webkit_website_data_manager_get_tls_errors_policy(first) == WEBKIT_TLS_ERRORS_POLICY_FAIL);
    assert(webkit_website_data_manager_get_tls_errors_policy(second) == WEBKIT_TLS_ERRORS_POLICY_IGNORE);
}
