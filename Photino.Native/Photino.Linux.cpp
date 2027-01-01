#ifdef __linux__
#include "Photino.h"
#include "Photino.Dialog.h"
#include "Photino.Linux.Context.h"
#include "Photino.Linux.Chrome.h"
#include "Photino.Linux.Zoom.h"
#include <algorithm>
#include <mutex>
#include <stdexcept>
#include <memory>
#include <X11/Xlib.h>
#include <webkit2/webkit2.h>
#include <JavaScriptCore/JavaScript.h>
#include <sstream>
#include <iomanip>
#include <libnotify/notify.h>
#include <dlfcn.h>	//for dynamically calling functions from shared libraries
#include "Photino.Menu.h"
using json = nlohmann::json;

/* --- PRINTF_BINARY_FORMAT macro's --- */
// #define FMT_BUF_SIZE (CHAR_BIT*sizeof(uintmax_t)+1)
//
// char *binary_fmt(uintmax_t x, char buf[FMT_BUF_SIZE])
//{
//     char *s = buf + FMT_BUF_SIZE;
//     *--s = 0;
//     if (!x) *--s = '0';
//     for (; x; x /= 2) *--s = '0' + x%2;
//     return s;
// }
/* --- end macro --- */

namespace
{
	unsigned notificationUsers = 0;
	bool ownsNotifications = false;
	thread_local GtkWidget* menuLayout = nullptr;
	thread_local GtkWidget* menuBar = nullptr;
	thread_local PhotinoMenus::Callback menuCallback = nullptr;

	void ActivateMenuItem(GtkMenuItem* item, gpointer data)
	{
		if (!menuCallback || !gtk_widget_is_sensitive(GTK_WIDGET(item))) return;
		// A command can replace the entire menu, including this item's data.
		const std::string id(static_cast<const char*>(data));
		menuCallback(id.c_str());
	}

	void AppendItems(GtkWidget* menu, const std::vector<PhotinoMenus::Item>& items)
	{
		for (const auto& item : items)
		{
			if (item.separator)
			{
				gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
				continue;
			}
			auto entry = gtk_menu_item_new_with_label(item.title.c_str());
			gtk_widget_set_sensitive(entry, item.enabled);
			if (item.submenu)
			{
				auto submenu = gtk_menu_new();
				AppendItems(submenu, item.children);
				gtk_menu_item_set_submenu(GTK_MENU_ITEM(entry), submenu);
			}
			else
			{
				g_signal_connect_data(entry, "activate", G_CALLBACK(ActivateMenuItem), g_strdup(item.id.c_str()),
					[](gpointer data, GClosure*) { g_free(data); }, GConnectFlags(0));
			}
			gtk_menu_shell_append(GTK_MENU_SHELL(menu), entry);
		}
	}
}

extern "C" int Photino_SetMenu(const char* definition, PhotinoMenus::Callback callback)
{
	if (!menuLayout) return 0;
	std::vector<PhotinoMenus::Item> items;
	if (!PhotinoMenus::Parse(definition, items) || (!items.empty() && !callback)) return 0;

	GtkWidget* next = nullptr;
	if (!items.empty())
	{
		next = gtk_menu_bar_new();
		AppendItems(next, items);
		gtk_box_pack_start(GTK_BOX(menuLayout), next, FALSE, FALSE, 0);
		gtk_box_reorder_child(GTK_BOX(menuLayout), next, 0);
	}
	if (menuBar) gtk_widget_destroy(menuBar);
	menuBar = next;
	menuCallback = next ? callback : nullptr;
	if (next) gtk_widget_show_all(next);
	return 1;
}

// window size or position changed
gboolean on_configure_event(GtkWidget *widget, GdkEvent *event, gpointer self);
gboolean on_window_state_event(GtkWidget *widget, GdkEventWindowState *event, gpointer self);
gboolean on_widget_deleted(GtkWidget *widget, GdkEvent *event, gpointer self);
gboolean on_focus_in_event(GtkWidget *widget, GdkEvent *event, gpointer self);
gboolean on_focus_out_event(GtkWidget *widget, GdkEvent *event, gpointer self);
gboolean on_webview_context_menu(WebKitWebView *web_view,
								 GtkWidget *default_menu,
								 WebKitHitTestResult *hit_test_result,
								 gboolean triggered_with_keyboard,
								 gpointer user_data);
gboolean on_permission_request(WebKitWebView *web_view, WebKitPermissionRequest *request, gpointer user_data);

Photino::Photino(PhotinoInitParams* initParams) : Photino(initParams, nullptr) {}

Photino::Photino(PhotinoInitParams* initParams, const char* profileKey) : Photino()
{
	if (profileKey) _profileKey = profileKey;
	// It makes xlib thread safe.
	// Needed for get_position.
	XInitThreads();
	if (!gtk_init_check(nullptr, nullptr))
		throw std::runtime_error("GTK could not connect to a display.");

	_windowTitle = initParams->Title ? initParams->Title : "";
	_startUrl = initParams->StartUrl ? initParams->StartUrl : "";
	_startString = initParams->StartString ? initParams->StartString : "";
	_userAgent = initParams->UserAgent ? initParams->UserAgent : "";
	_browserControlInitParameters = initParams->BrowserControlInitParameters ? initParams->BrowserControlInitParameters : "";

	_transparentEnabled = initParams->Transparent;
	_contextMenuEnabled = initParams->ContextMenuEnabled;
	_zoomEnabled = initParams->ZoomEnabled;
	_notificationsEnabled = initParams->NotificationsEnabled;
	_devToolsEnabled = initParams->DevToolsEnabled;
	_grantBrowserPermissions = initParams->GrantBrowserPermissions;
	_mediaAutoplayEnabled = initParams->MediaAutoplayEnabled;
	_fileSystemAccessEnabled = initParams->FileSystemAccessEnabled;
	_webSecurityEnabled = initParams->WebSecurityEnabled;
	_javascriptClipboardAccessEnabled = initParams->JavascriptClipboardAccessEnabled;
	_mediaStreamEnabled = initParams->MediaStreamEnabled;
	_smoothScrollingEnabled = initParams->SmoothScrollingEnabled;
	_ignoreCertificateErrorsEnabled = initParams->IgnoreCertificateErrorsEnabled;
	_isFullScreen = initParams->FullScreen;

	_zoom = initParams->Zoom;
	_minWidth = initParams->MinWidth;
	_minHeight = initParams->MinHeight;
	_maxWidth = initParams->MaxWidth;
	_maxHeight = initParams->MaxHeight;

	// these handlers are ALWAYS hooked up
	_webMessageReceivedCallback = (WebMessageReceivedCallback)initParams->WebMessageReceivedHandler;
	_resizedCallback = (ResizedCallback)initParams->ResizedHandler;
	_movedCallback = (MovedCallback)initParams->MovedHandler;
	_closingCallback = (ClosingCallback)initParams->ClosingHandler;
	_focusInCallback = (FocusInCallback)initParams->FocusInHandler;
	_focusOutCallback = (FocusOutCallback)initParams->FocusOutHandler;
	_maximizedCallback = (MaximizedCallback)initParams->MaximizedHandler;
	_minimizedCallback = (MinimizedCallback)initParams->MinimizedHandler;
	_restoredCallback = (RestoredCallback)initParams->RestoredHandler;
	_customSchemeCallback = (WebResourceRequestedCallback)initParams->CustomSchemeHandler;

	// copy strings from the fixed size array passed, but only if they have a value.
	for (int i = 0; i < 16; ++i)
	{
		if (initParams->CustomSchemeNames[i] != NULL)
			AddCustomSchemeName(initParams->CustomSchemeNames[i]);
	}

	_parent = initParams->ParentInstance;

	_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	_chromeless = initParams->Chromeless;
	if (_chromeless)
		PhotinoChrome::ConfigureChromeless(GTK_WINDOW(_window),
			PhotinoChrome::PrefersServerDecorations(gtk_widget_get_display(_window)));
	if (_notificationsEnabled)
	{
		if (!notificationUsers && !notify_is_initted())
			ownsNotifications = notify_init(_windowTitle.empty() ? "Photino" : _windowTitle.c_str());
		++notificationUsers;
		_ownsNotificationRef = true;
	}
	_dialog = new PhotinoDialog();

	if (initParams->FullScreen)
		SetFullScreen(true);
	else
	{
		// Ensure that the default size does not exceed any set min/max dimension
		if (initParams->Width > initParams->MaxWidth) initParams->Width = initParams->MaxWidth;
		if (initParams->Height > initParams->MaxHeight) initParams->Height = initParams->MaxHeight;
		if (initParams->Width < initParams->MinWidth) initParams->Width = initParams->MinWidth;
		if (initParams->Height < initParams->MinHeight) initParams->Height = initParams->MinHeight;

		if (initParams->UseOsDefaultSize)
			gtk_window_set_default_size(GTK_WINDOW(_window), -1, -1);
		else
			gtk_window_set_default_size(GTK_WINDOW(_window),
				initParams->Width > 0 ? initParams->Width : -1,
				initParams->Height > 0 ? initParams->Height : -1);

		SetMinSize(initParams->MinWidth, initParams->MinHeight); // Defaults to 0,0
		SetMaxSize(initParams->MaxWidth, initParams->MaxHeight); // Defaults to max int, max int

		if (initParams->UseOsDefaultLocation)
			gtk_window_set_position(GTK_WINDOW(_window), GTK_WIN_POS_NONE);
		else if (initParams->CenterOnInitialize && !initParams->FullScreen)
			gtk_window_set_position(GTK_WINDOW(_window), GTK_WIN_POS_CENTER);
		else
			gtk_window_move(GTK_WINDOW(_window), initParams->Left, initParams->Top);
	}

	SetTitle(_windowTitle.data());

	if (initParams->WindowIconFile != NULL && strlen(initParams->WindowIconFile) > 0)
		Photino::SetIconFile(initParams->WindowIconFile);

	if (initParams->CenterOnInitialize)
		Photino::Center();

	if (initParams->Minimized)
		Photino::SetMinimized(true);

	if (initParams->Maximized)
		Photino::SetMaximized(true);

	if (!initParams->Resizable)
		Photino::SetResizable(false);

	if (initParams->Topmost)
		Photino::SetTopmost(true);

	g_object_set_data(G_OBJECT(_window), "photino-window", this);
	g_signal_connect(_window, "destroy", G_CALLBACK(+[](GtkWidget* widget, gpointer data) {
		auto self = static_cast<Photino*>(data);
		g_object_set_data(G_OBJECT(widget), "photino-window", nullptr);
		self->dispatch.Close();
		if (self->_webview) {
			auto manager = webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(self->_webview));
			g_signal_handlers_disconnect_by_data(manager, self);
			g_signal_handlers_disconnect_by_data(manager, reinterpret_cast<gpointer>(self->_webMessageReceivedCallback));
			g_signal_handlers_disconnect_by_data(self->_webview, self);
			g_object_set_data(G_OBJECT(self->_webview), "photino-window", nullptr);
			self->_webview = nullptr;
		}
		g_signal_handlers_disconnect_by_data(self->_window, self);
		self->_window = nullptr;
		if (self->_mainLoop) g_main_loop_quit(self->_mainLoop);
	}), this);

	// g_signal_connect(G_OBJECT(_window), "size-allocate",
	//	G_CALLBACK(on_size_allocate),
	//	this);

	g_signal_connect(G_OBJECT(_window), "configure-event",
					 G_CALLBACK(on_configure_event),
					 this);

	g_signal_connect(G_OBJECT(_window), "window-state-event",
					 G_CALLBACK(on_window_state_event),
					 this);

	g_signal_connect(G_OBJECT(_window), "delete-event",
					 G_CALLBACK(on_widget_deleted),
					 this);

	//if (initParams->Transparent)
	//{
	//	GdkScreen *screen = gtk_window_get_screen(GTK_WINDOW(_window));
	//	GdkVisual *rgba_visual = gdk_screen_get_rgba_visual(screen);

	//	if (rgba_visual)
	//	{
	//		gtk_widget_set_visual(GTK_WIDGET(_window), rgba_visual);
	//		gtk_widget_set_app_paintable(GTK_WIDGET(_window), true);
	//	}
	//}

	Photino::Show(false);

	g_signal_connect(G_OBJECT(_window), "focus-in-event",
					 G_CALLBACK(on_focus_in_event),
					 this);

	g_signal_connect(G_OBJECT(_window), "focus-out-event",
					 G_CALLBACK(on_focus_out_event),
					 this);

	// These must be called after the webview control is initialized.
	g_signal_connect(_webview, "script-dialog", G_CALLBACK(+[](WebKitWebView*, WebKitScriptDialog* dialog, gpointer data) -> gboolean {
		ScriptKind kind;
		const char* initial = nullptr;
		switch (webkit_script_dialog_get_dialog_type(dialog))
		{
			case WEBKIT_SCRIPT_DIALOG_ALERT: kind = ScriptKind::Alert; break;
			case WEBKIT_SCRIPT_DIALOG_CONFIRM: kind = ScriptKind::Confirm; break;
			case WEBKIT_SCRIPT_DIALOG_PROMPT:
				kind = ScriptKind::Prompt;
				initial = webkit_script_dialog_prompt_get_default_text(dialog);
				break;
			default: return FALSE;
		}
		ScriptReply reply;
		if (!static_cast<Photino*>(data)->RequestInput(kind, webkit_script_dialog_get_message(dialog), initial, reply))
			return FALSE;
		if (kind == ScriptKind::Confirm)
			webkit_script_dialog_confirm_set_confirmed(dialog, reply.answer == ScriptAnswer::Accept);
		if (kind == ScriptKind::Prompt && reply.answer == ScriptAnswer::Accept)
			webkit_script_dialog_prompt_set_text(dialog, reply.text ? reply.text : "");
		return TRUE;
	}), this);

	g_signal_connect(_webview, "event", G_CALLBACK(+[](GtkWidget*, GdkEvent* event, gpointer data) -> gboolean {
		return PhotinoBlocksZoom(event, static_cast<Photino*>(data)->_zoomEnabled);
	}), this);

	g_signal_connect(G_OBJECT(_webview), "context-menu",
					 G_CALLBACK(on_webview_context_menu),
					 this);

	g_signal_connect(G_OBJECT(_webview), "permission-request",
					 G_CALLBACK(on_permission_request),
					 this);


	if (initParams->Transparent)
		Photino::SetTransparentEnabled(true);

	if (_zoom != 100.0)
		SetZoom(_zoom);

	//gchar* webkitVer = g_strconcat(g_strdup_printf("%d", webkit_get_major_version()), ".", g_strdup_printf("%d", webkit_get_minor_version()), ".", g_strdup_printf("%d", webkit_get_micro_version()), NULL);
	//Photino::ShowNotification("Web Kit Version", webkitVer);
}

Photino::~Photino()
{
	dispatch.Close();
	if (_window) gtk_widget_destroy(_window);
	delete _dialog;
	if (_ownsNotificationRef && --notificationUsers == 0 && ownsNotifications) {
		notify_uninit();
		ownsNotifications = false;
	}
}

void Photino::Center()
{
	gint windowWidth, windowHeight;
	gtk_window_get_size(GTK_WINDOW(_window), &windowWidth, &windowHeight);

	GdkRectangle screen = {0};

	GdkDisplay *d = gdk_display_get_default();
	if (d == NULL)
	{
		GtkWidget *dialog = gtk_message_dialog_new(
			nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "gdk_display_get_default() returned NULL");
		gtk_dialog_run(GTK_DIALOG(dialog));
		gtk_widget_destroy(dialog);
		return;
	}

	GdkMonitor *m = gdk_display_get_primary_monitor(d);
	if (m == NULL)
	{
		m = gdk_display_get_monitor(d, 0); // Attempt to get the first monitor
        if (m == NULL)
        {
			GtkWidget *dialog = gtk_message_dialog_new(
				nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "gdk_display_get_primary_monitor() returned NULL");
			gtk_dialog_run(GTK_DIALOG(dialog));
			gtk_widget_destroy(dialog);
			return;
		}
	}

	gdk_monitor_get_geometry(m, &screen);

	gtk_window_move(GTK_WINDOW(_window),
					screen.x + (screen.width - windowWidth) / 2,
					screen.y + (screen.height - windowHeight) / 2);
}

void Photino::ClearBrowserAutoFill()
{
	// WebKitGTK has no selective autofill data type. Preserve the legacy no-op.
}

void Photino::Focus()
{
	if (!_window) return;
	gtk_window_present(GTK_WINDOW(_window));
	if (_window && _webview) gtk_widget_grab_focus(_webview);
}

extern "C" void Photino_ShowStartupWarning(const char* title, const char* message)
{
	if (!gtk_init_check(nullptr, nullptr)) return;
	auto dialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
		GTK_BUTTONS_OK, "%s", message);
	gtk_window_set_title(GTK_WINDOW(dialog), title);
	gtk_dialog_run(GTK_DIALOG(dialog));
	gtk_widget_destroy(dialog);
}

void Photino::Close()
{
	if (_window) gtk_window_close(GTK_WINDOW(_window));
}

void Photino::GetTransparentEnabled(bool *enabled)
{
	*enabled = _transparentEnabled;
}

void Photino::GetContextMenuEnabled(bool *enabled)
{
	*enabled = _contextMenuEnabled;
}

void Photino::GetZoomEnabled(bool *enabled)
{
    *enabled = _zoomEnabled;
}

void Photino::GetDevToolsEnabled(bool *enabled)
{
	if (!_webview) { *enabled = false; return; }
	WebKitSettings *settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(_webview));
	_devToolsEnabled = webkit_settings_get_enable_developer_extras(settings);
	*enabled = _devToolsEnabled;
}

void Photino::GetFullScreen(bool *fullScreen)
{
	*fullScreen = _isFullScreen;
}

void Photino::GetGrantBrowserPermissions(bool *grant)
{
	*grant = _grantBrowserPermissions;
}

AutoString Photino::GetUserAgent()
{
	return _userAgent.empty() ? nullptr : _userAgent.data();
}

void Photino::GetMediaAutoplayEnabled(bool* enabled)
{
	*enabled = this->_mediaAutoplayEnabled;
}

void Photino::GetFileSystemAccessEnabled(bool* enabled)
{
	*enabled = this->_fileSystemAccessEnabled;
}

void Photino::GetWebSecurityEnabled(bool* enabled)
{
	*enabled = this->_webSecurityEnabled;
}

void Photino::GetJavascriptClipboardAccessEnabled(bool* enabled)
{
	*enabled = this->_javascriptClipboardAccessEnabled;
}

void Photino::GetMediaStreamEnabled(bool* enabled)
{
	*enabled = this->_mediaStreamEnabled;
}

void Photino::GetSmoothScrollingEnabled(bool* enabled)
{
	*enabled = this->_smoothScrollingEnabled;
}

void Photino::GetIgnoreCertificateErrorsEnabled(bool* enabled)
{
	*enabled = this->_ignoreCertificateErrorsEnabled;
}

void Photino::GetMaximized(bool *isMaximized)
{
	//gboolean maximized = gtk_window_is_maximized(GTK_WINDOW(_window));  //this method doesn't work
	//*isMaximized = maximized;
	GdkWindow *window = _window ? gtk_widget_get_window(GTK_WIDGET(_window)) : nullptr;
	*isMaximized = window && (gdk_window_get_state(window) & GDK_WINDOW_STATE_MAXIMIZED);
}

void Photino::GetMinimized(bool *isMinimized)
{
	GdkWindow *window = _window ? gtk_widget_get_window(GTK_WIDGET(_window)) : nullptr;
	*isMinimized = window && (gdk_window_get_state(window) & GDK_WINDOW_STATE_ICONIFIED);
}

void Photino::GetPosition(int *x, int *y)
{
	gtk_window_get_position(GTK_WINDOW(_window), x, y);
}

void Photino::GetResizable(bool *resizable)
{
	*resizable = gtk_window_get_resizable(GTK_WINDOW(_window));
}

unsigned int Photino::GetScreenDpi()
{
	GdkScreen *screen = gtk_window_get_screen(GTK_WINDOW(_window));
	gdouble dpi = gdk_screen_get_resolution(screen);
	if (dpi < 0)
		return 96;
	else
		return (unsigned int)dpi;
}

void Photino::GetSize(int *width, int *height)
{
	gtk_window_get_size(GTK_WINDOW(_window), width, height);

	// TODO: When calling set height, then set width...
	// calling set size works fine.
	// Uncomment this and it works properly. Commented, it only changes width.
	// GtkWidget* dialog = gtk_message_dialog_new(
	// 	nullptr
	// 	, GTK_DIALOG_DESTROY_WITH_PARENT
	// 	, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE
	// 	, "width: %i bytes, height %i"
	// 	, *width
	// 	, *height);
	// gtk_dialog_run(GTK_DIALOG(dialog));
	// gtk_widget_destroy(dialog);
}

AutoString Photino::GetTitle()
{
	return (AutoString)gtk_window_get_title(GTK_WINDOW(_window));
}

void Photino::GetTopmost(bool *topmost)
{
	// TODO: This flag is not set in GDK3. WebKit does not support GTK5 yet.
	GdkWindow *window = _window ? gtk_widget_get_window(GTK_WIDGET(_window)) : nullptr;
	*topmost = window && (gdk_window_get_state(window) & GDK_WINDOW_STATE_ABOVE);

	// char tmp1[FMT_BUF_SIZE];
	// char tmp2[FMT_BUF_SIZE];
	// char tmp3[FMT_BUF_SIZE];
	// GtkWidget* dialog = gtk_message_dialog_new(
	//	nullptr
	//	, GTK_DIALOG_DESTROY_WITH_PARENT
	//	, GTK_MESSAGE_ERROR
	//	, GTK_BUTTONS_CLOSE
	//	, "flags: %s \n above: %s \n and: %s \n topmost: %s"
	//	, binary_fmt(flags, tmp1)
	//	, binary_fmt(GDK_WINDOW_STATE_ABOVE, tmp2)
	//	, binary_fmt(flags & GDK_WINDOW_STATE_ABOVE, tmp3)
	//	, *topmost ? "T" : "F");
	// gtk_dialog_run(GTK_DIALOG(dialog));
	// gtk_widget_destroy(dialog);
}

void Photino::GetZoom(int *zoom)
{
	if (!_webview) { *zoom = 100; return; }
	double rawValue = 0;
	rawValue = webkit_web_view_get_zoom_level(WEBKIT_WEB_VIEW(_webview));
	rawValue = (rawValue * 100.0) + 0.5;
	*zoom = (int)rawValue;
}

void Photino::NavigateToString(AutoString content)
{
	if (!_webview) return;
	webkit_web_view_load_html(WEBKIT_WEB_VIEW(_webview), content, NULL);
}

void Photino::NavigateToUrl(AutoString url)
{
	if (!_webview) return;
	webkit_web_view_load_uri(WEBKIT_WEB_VIEW(_webview), url);
}

void Photino::Restore()
{
	gtk_window_present(GTK_WINDOW(_window));
}

void Photino::SendWebMessage(AutoString message)
{
	if (!_webview) return;
	std::string script = "__dispatchMessageCallback(" + json(std::string(message)).dump() + ")";
	webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(_webview), script.c_str(), -1,
		nullptr, nullptr, nullptr, nullptr, nullptr);
}

void Photino::SetContextMenuEnabled(bool enabled)
{
	_contextMenuEnabled = enabled;
}

void Photino::SetZoomEnabled(bool enabled)
{
	_zoomEnabled = enabled;
}

void Photino::SetDevToolsEnabled(bool enabled)
{
	if (!_webview) return;
	_devToolsEnabled = enabled;
	WebKitSettings *settings = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(_webview));
	webkit_settings_set_enable_developer_extras(settings, _devToolsEnabled);
}

void Photino::SetFullScreen(bool fullScreen)
{
	if (fullScreen)
		gtk_window_fullscreen(GTK_WINDOW(_window));
	else
		gtk_window_unfullscreen(GTK_WINDOW(_window));

	_isFullScreen = fullScreen;
}

void Photino::SetIconFile(AutoString filename)
{
	gtk_window_set_icon_from_file(GTK_WINDOW(_window), filename, NULL);
}

void Photino::SetMinimized(bool minimized)
{
	if (minimized)
		gtk_window_iconify(GTK_WINDOW(_window));
	else
		gtk_window_deiconify(GTK_WINDOW(_window));
}

void Photino::SetMaximized(bool maximized)
{
	if (maximized)
		gtk_window_maximize(GTK_WINDOW(_window));
	else
		gtk_window_unmaximize(GTK_WINDOW(_window));
}

void Photino::SetPosition(int x, int y)
{
	gtk_window_move(GTK_WINDOW(_window), x, y);
}

void Photino::SetResizable(bool resizable)
{
	gtk_window_set_resizable(GTK_WINDOW(_window), resizable);
}

void Photino::SetMinSize(int width, int height)
{
    _hints.min_width = width;
    _hints.min_height = height;

    gtk_window_set_geometry_hints(
		GTK_WINDOW(_window),
		NULL,
		&_hints,
		(GdkWindowHints)(GDK_HINT_MIN_SIZE | GDK_HINT_MAX_SIZE));
}

void Photino::SetMaxSize(int width, int height)
{	
    _hints.max_width = width;
    _hints.max_height = height;

    gtk_window_set_geometry_hints(
		GTK_WINDOW(_window),
		NULL,
		&_hints,
		(GdkWindowHints)(GDK_HINT_MIN_SIZE | GDK_HINT_MAX_SIZE));
}

void Photino::SetSize(int width, int height)
{
	gtk_window_resize(GTK_WINDOW(_window), width, height);
}

void Photino::SetTitle(AutoString title)
{
	gtk_window_set_title(GTK_WINDOW(_window), title);
}

void Photino::SetTopmost(bool topmost)
{
	gtk_window_set_keep_above(GTK_WINDOW(_window), topmost);
}

void Photino::SetZoom(int zoom)
{
	if (!_webview) return;
	double newZoom = zoom / 100.0;
	webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(_webview), newZoom);
}

uint32_t Photino::QueryCapabilities(Photino* window)
{
    using namespace PhotinoFeatures;
    auto flags = Common | Profiles | NativeScrolling | RuntimeSchemes;
#if WEBKIT_CHECK_VERSION(2, 40, 0)
    flags |= WebObjects;
#endif
    if (!window) return flags | RuntimeTransparency;
    auto screen = gtk_widget_get_screen(window->_window);
    if (screen && gdk_screen_is_composited(screen) && gdk_screen_get_rgba_visual(screen))
        flags |= RuntimeTransparency;
    return flags;
}

void Photino::SetTransparentEnabled(bool enabled)
{
	if (!_webview) return;
	_transparentEnabled = enabled;

	PhotinoChrome::UpdateTransparency(GTK_WINDOW(_window), _chromeless, enabled);

	GdkScreen* screen = gtk_window_get_screen(GTK_WINDOW(_window));
	GdkVisual* rgba_visual = gdk_screen_get_rgba_visual(screen);
	if (rgba_visual)
	{
		gtk_widget_set_visual(GTK_WIDGET(_window), rgba_visual);
		// Restore GTK's theme background behind the menu and decorations when opaque.
		gtk_widget_set_app_paintable(GTK_WIDGET(_window), enabled);

		GdkRGBA color;
		webkit_web_view_get_background_color(WEBKIT_WEB_VIEW(_webview), &color);
		if (enabled)
			color.alpha = 0;
		else
			color.alpha = 1;

		webkit_web_view_set_background_color(WEBKIT_WEB_VIEW(_webview), &color);
		gtk_widget_queue_draw(_window);
	}
}

void Photino::ShowNotification(AutoString title, AutoString message)
{
	if (!_notificationsEnabled || !notify_is_initted()) return;
	NotifyNotification *notification = notify_notification_new(title, message, nullptr);
	if (!notification) return;
	notify_notification_set_icon_from_pixbuf(notification, gtk_window_get_icon(GTK_WINDOW(_window)));
	notify_notification_show(notification, NULL);
	g_object_unref(G_OBJECT(notification));
}

void Photino::WaitForExit()
{
	// A callback can reenter this function. Only the original loop owns
	// the window's quit target and its reference.
	if (!_window || _mainLoop) return;
	_mainLoop = g_main_loop_new(nullptr, FALSE);
	g_main_loop_run(_mainLoop);
	g_main_loop_unref(_mainLoop);
	_mainLoop = nullptr;
}

// Callbacks
void Photino::GetAllMonitors(GetAllMonitorsCallback callback)
{
	if (callback)
	{
		GdkScreen *screen = gtk_window_get_screen(GTK_WINDOW(_window));
		GdkDisplay *display = gdk_screen_get_display(screen);
		int n = gdk_display_get_n_monitors(display);
		for (int i = 0; i < n; i++)
		{
			GdkMonitor *monitor = gdk_display_get_monitor(display, i);
			Monitor props = {};
			gdk_monitor_get_geometry(monitor, (GdkRectangle *)&props.monitor);
			gdk_monitor_get_workarea(monitor, (GdkRectangle *)&props.work);
			props.scale = gdk_monitor_get_scale_factor(monitor); // TODO: fractional scaling
			if (!callback(&props))
				break;
		}
	}
}

// Private methods
void HandleWebMessage(WebKitUserContentManager *contentManager, WebKitJavascriptResult *jsResult, gpointer arg)
{
	JSCValue *jsValue = webkit_javascript_result_get_js_value(jsResult);
	if (jsc_value_is_string(jsValue))
	{
		AutoString str_value = jsc_value_to_string(jsValue);

		WebMessageReceivedCallback callback = (WebMessageReceivedCallback)arg;
		DeliverWebMessage(callback, str_value, nullptr);
		g_free(str_value);
	}

}

// Only our isolated-world script can post to this channel. The browser supplies
// the isolated document origin independently of the page-supplied payload.
#if WEBKIT_CHECK_VERSION(2, 40, 0)
static gboolean HandleObjectCall(WebKitUserContentManager*, JSCValue* value, WebKitScriptMessageReply* reply, gpointer data)
{
	if (!jsc_value_is_array(value)) return FALSE;
	auto source = jsc_value_object_get_property_at_index(value, 0);
	auto body = jsc_value_object_get_property_at_index(value, 1);
	if (jsc_value_is_string(source) && jsc_value_is_string(body)) {
		auto origin = jsc_value_to_string(source);
		auto request = jsc_value_to_string(body);
		auto result = static_cast<Photino*>(data)->CallWebObject(origin, request);
		auto response = jsc_value_new_string(jsc_value_get_context(value), result.c_str());
		webkit_script_message_reply_return_value(reply, response);
		g_object_unref(response);
		g_free(origin);
		g_free(request);
	} else {
		webkit_script_message_reply_return_error_message(reply, "Invalid call");
	}
	g_object_unref(source);
	g_object_unref(body);
	return TRUE;
}
#endif

static void HandleMainFrameMessage(WebKitUserContentManager*, WebKitJavascriptResult* result, gpointer data)
{
	auto value = webkit_javascript_result_get_js_value(result);
	if (!jsc_value_is_array(value)) return;
	auto source = jsc_value_object_get_property_at_index(value, 0);
	auto message = jsc_value_object_get_property_at_index(value, 1);
	if (jsc_value_is_string(source) && jsc_value_is_string(message)) {
		auto origin = jsc_value_to_string(source);
		auto text = jsc_value_to_string(message);
		DeliverWebMessage(reinterpret_cast<WebMessageReceivedCallback>(data), text, origin);
		g_free(text);
		g_free(origin);
	}
	g_object_unref(source);
	g_object_unref(message);
}

void Photino::Show(bool isAlreadyShown)
{
	if (!_webview)
	{
		std::unique_ptr<WebKitWebContext, decltype(&g_object_unref)> profile(
			_profileKey.empty() ? nullptr : PhotinoProfileContext(_profileKey, _ignoreCertificateErrorsEnabled), g_object_unref);
		auto context = profile ? profile.get() : PhotinoWebContext(_ignoreCertificateErrorsEnabled);
		WebKitSettings* settings = create_webkit_settings();
		WebKitUserContentManager *contentManager = webkit_user_content_manager_new();
		struct sigaction old_action{};
		const bool restoreSignal = sigaction(SIGCHLD, nullptr, &old_action) == 0;
		_webview = GTK_WIDGET(g_object_new(WEBKIT_TYPE_WEB_VIEW,
			"web-context", context, "user-content-manager", contentManager, "settings", settings, nullptr));
		g_object_unref(settings);

		g_object_set_data(G_OBJECT(_webview), "photino-window", this);
		AddCustomSchemeHandlers();

		if (!_parent && !menuLayout)
		{
			menuLayout = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
			gtk_container_add(GTK_CONTAINER(_window), menuLayout);
			gtk_box_pack_start(GTK_BOX(menuLayout), _webview, TRUE, TRUE, 0);
			g_signal_connect(menuLayout, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer) {
				auto callback = menuCallback;
				menuLayout = nullptr;
				menuBar = nullptr;
				menuCallback = nullptr;
				if (callback) callback(nullptr);
			}), nullptr);
		}
		else
			gtk_container_add(GTK_CONTAINER(_window), _webview);
		
		WebKitUserScript *script = webkit_user_script_new(
			"window.__receiveMessageCallbacks = [];"
			"window.__dispatchMessageCallback = function(message) {"
			"	window.__receiveMessageCallbacks.forEach(function(callback) { callback(message); });"
			"};"
			"window.external = {"
#if WEBKIT_CHECK_VERSION(2, 40, 0)
			"photinoObjectRelay: true,"
#endif
			"	sendMessage: function(message) {"
			"		if (window === window.top) window.dispatchEvent(new CustomEvent('photino-host-message', {detail:message})); else window.webkit.messageHandlers.Photinointerop.postMessage(message);"
			"	},"
			"	receiveMessage: function(callback) {"
			"		window.__receiveMessageCallbacks.push(callback);"
			"	}"
			"};",
			WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
		webkit_user_content_manager_add_script(contentManager, script);
		webkit_user_script_unref(script);

		// WebKitGTK can discard drags with no formats (WebKit bug 265857).
		// Let page handlers supply data first. A private format avoids inserting text on drop.
		const auto dragFallback = webkit_user_script_new(R"JS(
			window.addEventListener("dragstart", event => {
				const data = event.dataTransfer;
				if (!event.isTrusted || event.defaultPrevented || !data || data.types.length) return;
				// At window scope, event.target can be the host of a draggable shadow child.
				const source = event.composedPath?.()[0] ?? event.target;
				if (source instanceof Element && source.draggable) {
					data.setData("application/x-photino-drag", "1");
				}
			});
		)JS", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_END, nullptr, nullptr);
		webkit_user_content_manager_add_script(contentManager, dragFallback);
		webkit_user_script_unref(dragFallback);

		g_signal_connect(contentManager, "script-message-received::Photinointerop",
						 G_CALLBACK(HandleWebMessage), (void *)_webMessageReceivedCallback);
		webkit_user_content_manager_register_script_message_handler(contentManager, "Photinointerop");
		const char* world = "PhotinoHost";
		g_signal_connect(contentManager, "script-message-received::PhotinoMainFrame",
			G_CALLBACK(HandleMainFrameMessage), (void*)_webMessageReceivedCallback);
		webkit_user_content_manager_register_script_message_handler_in_world(contentManager, "PhotinoMainFrame", world);
#if WEBKIT_CHECK_VERSION(2, 40, 0)
		webkit_user_content_manager_register_script_message_handler_with_reply(contentManager, "photinoObjectCall", world);
		g_signal_connect(contentManager, "script-message-with-reply-received::photinoObjectCall",
			G_CALLBACK(HandleObjectCall), this);
		auto objectRelay = webkit_user_script_new_for_world(
			R"JS(window.addEventListener("photino-object-call", async e => {
				if (e.target !== window || typeof e.detail !== "string") return;
				const {id, body} = JSON.parse(e.detail);
				if (typeof id !== "string" || typeof body !== "string") return;
				let result;
				try { result = await window.webkit.messageHandlers.photinoObjectCall.postMessage([window.origin, body]); }
				catch { result = JSON.stringify({error:"Call unavailable"}); }
				window.dispatchEvent(new CustomEvent("photino-object-reply", {detail:JSON.stringify({id, body:result})}));
			}))JS", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, world, nullptr, nullptr);
		webkit_user_content_manager_add_script(contentManager, objectRelay);
		webkit_user_script_unref(objectRelay);
#endif
		auto relay = webkit_user_script_new_for_world(
			"window.addEventListener('photino-host-message', e => {"
			"if (e.target === window && typeof e.detail === 'string') "
			"window.webkit.messageHandlers.PhotinoMainFrame.postMessage([window.origin, e.detail]);"
			"});",
			WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, world, nullptr, nullptr);
		webkit_user_content_manager_add_script(contentManager, relay);
		webkit_user_script_unref(relay);
		g_object_unref(contentManager);

		if (!_startUrl.empty())
			Photino::NavigateToUrl(_startUrl.data());
		else if (!_startString.empty())
			Photino::NavigateToString(_startString.data());
		if (restoreSignal) sigaction(SIGCHLD, &old_action, nullptr);
	}

	gtk_widget_show_all(_window);
}

WebKitSettings* Photino::create_webkit_settings()
{
	// Rely on webkit_settings_new_with_settings to set the default settings
	// instead of using the webkit2gtk API to set the properties.
	// https://webkitgtk.org/reference/webkit2gtk/2.40.1/ctor.Settings.new_with_settings.html
	WebKitSettings* settings = webkit_settings_new_with_settings(
		// Set Photino-specific default settings
		"allow_modal_dialogs", TRUE,											// default: FALSE
		"allow_top_navigation_to_data_urls", TRUE,								// default: FALSE
		"allow_universal_access_from_file_urls", TRUE,							// default: FALSE
		"enable_back_forward_navigation_gestures", TRUE,						// default: FALSE
		"enable_media_capabilities", TRUE,										// default: FALSE
		"enable_mock_capture_devices", TRUE,									// default: FALSE
		"enable_page_cache", TRUE,												// default: FALSE
		"enable_webrtc", TRUE,													// default: FALSE
		"javascript_can_open_windows_automatically", TRUE,						// default: FALSE
		
		// Set user-defined settings
		"allow_file_access_from_file_urls", _fileSystemAccessEnabled,			// default: FALSE
		"disable_web_security", !_webSecurityEnabled,							// default: FALSE
		"enable_developer_extras", _devToolsEnabled,							// default: FALSE
		"enable_media_stream", _mediaStreamEnabled,								// default: FALSE
		"enable_smooth_scrolling", _smoothScrollingEnabled, 					// default: TRUE
		"javascript_can_access_clipboard", _javascriptClipboardAccessEnabled,	// default: FALSE
		"media_playback_requires_user_gesture", !_mediaAutoplayEnabled,			// default: FALSE
		"user_agent", _userAgent.empty() ? nullptr : _userAgent.c_str(),												// default: None
		
		// Other available settings for reference
		// "default_charset", "iso-8859-1",										// default: iso-8859-1
		// "cursive_font_family", "serif",										// default: serif
		// "default_font_family", "sans-serif",									// default: sans-serif	
		// "fantasy_font_family", "serif",										// default: serif
		// "monospace_font_family", "monospace",								// default: monospace
		// "pictograph_font_family", "serif",									// default: serif
		// "sans_serif_font_family", "sans-serif",								// default: sans-serif
		// "minimum_font_size", 0,												// default: 0
		// "default_font_size", 16,												// default: 16
		// "default_monospace_font_size", 13,									// default: 13
		// "auto_load_images", TRUE,											// default: TRUE
		// "enable_fullscreen", TRUE,											// default: TRUE
		// "enable_html5_database", TRUE,										// default: TRUE
		// "enable_html5_local_storage", TRUE,									// default: TRUE
		// "enable_hyperlink_auditing", TRUE,									// default: TRUE
		// "enable_javascript", TRUE,											// default: TRUE
		// "enable_javascript_markup", TRUE,									// default: TRUE
		// "enable_media", TRUE,												// default: TRUE
		// "enable_mediasource", TRUE,											// default: TRUE
		// "enable_offline_web_application_cache", TRUE,						// default: TRUE
		// "enable_resizable_text_areas", TRUE,									// default: TRUE
		// "enable_site_specific_quirks", TRUE,									// default: TRUE
		// "enable_tabs_to_links", TRUE,										// default: TRUE
		// "enable_webaudio", TRUE,												// default: TRUE
		// "enable_webgl", TRUE,												// default: TRUE
		// "enable_xss_auditor", TRUE,											// default: TRUE
		// "media_playback_allows_inline", TRUE,								// default: TRUE
		// "print_backgrounds", TRUE,											// default: TRUE
		// "draw_compositing_indicators", FALSE,								// default: FALSE
		// "enable_accelerated_2d_canvas", FALSE,								// default: FALSE
		// "enable_caret_browsing", FALSE,										// default: FALSE
		// "enable_dns_prefetching", FALSE,										// default: FALSE
		// "enable_encrypted_media", FALSE,										// default: FALSE
		// "enable_frame_flattening", FALSE,									// default: FALSE
		// "enable_java", FALSE,												// default: FALSE
		// "enable_plugins", FALSE,												// default: FALSE
		// "enable_private_browsing", FALSE,									// default: FALSE
		// "enable_spatial_navigation", FALSE,									// default: FALSE
		// "enable_write_console_messages_to_stdout", FALSE,					// default: FALSE
		// "load_icons_ignoring_image_load_setting", FALSE,						// default: FALSE
		// "zoom_text_only", FALSE, 											// default: FALSE
		// "media_content_types_requiring_hardware_support", None,				// default: None
		// "hardware_acceleration_policy", WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS,	// default: WEBKIT_HARDWARE_ACCELERATION_POLICY_ALWAYS
		NULL); // NULL terminates the list

	std::unique_ptr<WebKitSettings, decltype(&g_object_unref)> owned(settings, g_object_unref);
	if (!_browserControlInitParameters.empty()) set_webkit_customsettings(settings);
	return owned.release();
}

void Photino::set_webkit_customsettings(WebKitSettings* settings)
{
	auto data = json::parse(_browserControlInitParameters, nullptr, false);
	if (!data.is_object()) throw std::invalid_argument("WebKit settings must be a JSON object.");
	for (const auto& entry : data.items()) {
		auto name = entry.key();
		if (name.rfind("set_", 0) == 0) name.erase(0, 4);
		std::replace(name.begin(), name.end(), '_', '-');
		if (name.empty() || name.find('\0') != std::string::npos)
			throw std::invalid_argument("Invalid WebKit setting name.");
		auto spec = g_object_class_find_property(G_OBJECT_GET_CLASS(settings), name.c_str());
		if (!spec || !(spec->flags & G_PARAM_WRITABLE) || (spec->flags & G_PARAM_CONSTRUCT_ONLY))
			throw std::invalid_argument("Unknown or read-only WebKit setting: " + name);

		const auto& value = entry.value();
		const auto type = G_PARAM_SPEC_VALUE_TYPE(spec);
		struct Property {
			GValue data = G_VALUE_INIT;
			~Property() { g_value_unset(&data); }
		} property;
		auto dest = g_value_init(&property.data, type);
		auto invalid = [&] { return std::invalid_argument("Invalid WebKit setting value: " + name); };
		// GObject consumes null-terminated strings, including enum names.
		if (value.is_string() && value.get_ref<const std::string&>().find('\0') != std::string::npos)
			throw invalid();
		if (type == G_TYPE_BOOLEAN && value.is_boolean())
			g_value_set_boolean(dest, value.get<bool>());
		else if (type == G_TYPE_STRING && value.is_string())
			g_value_set_string(dest, value.get_ref<const std::string&>().c_str());
		else if (type == G_TYPE_UINT && value.is_number_unsigned() && value <= G_MAXUINT)
			g_value_set_uint(dest, value.get<unsigned>());
		else if (type == G_TYPE_INT && value.is_number_integer() && value >= G_MININT && value <= G_MAXINT)
			g_value_set_int(dest, value.get<int>());
		else if (type == G_TYPE_DOUBLE && value.is_number())
			g_value_set_double(dest, value.get<double>());
		else if (G_TYPE_IS_ENUM(type)) {
			auto values = G_PARAM_SPEC_ENUM(spec)->enum_class;
			GEnumValue* item = nullptr;
			if (value.is_string()) {
				auto text = value.get_ref<const std::string&>().c_str();
				item = g_enum_get_value_by_nick(values, text);
				if (!item) item = g_enum_get_value_by_name(values, text);
			} else if (value.is_number_integer() && value >= G_MININT && value <= G_MAXINT)
				item = g_enum_get_value(values, value.get<int>());
			if (!item) throw invalid();
			g_value_set_enum(dest, item->value);
		} else throw invalid();

		if (g_param_value_validate(spec, dest)) throw invalid();
		g_object_set_property(G_OBJECT(settings), name.c_str(), dest);
	}
}

gboolean on_configure_event(GtkWidget *widget, GdkEvent *event, gpointer self)
{
	if (event->type == GDK_CONFIGURE)
	{
		auto instance = static_cast<Photino*>(self);
		const auto& bounds = event->configure;
		const bool moved = instance->_lastLeft != bounds.x || instance->_lastTop != bounds.y;
		const bool resized = instance->_lastWidth != bounds.width || instance->_lastHeight != bounds.height;

		// Either callback may run a nested GTK loop. Record the entire event
		// before dispatch so replaying it cannot recurse or overwrite newer bounds.
		instance->_lastLeft = bounds.x;
		instance->_lastTop = bounds.y;
		instance->_lastWidth = bounds.width;
		instance->_lastHeight = bounds.height;
		if (moved) instance->InvokeMove(bounds.x, bounds.y);
		if (resized && g_object_get_data(G_OBJECT(widget), "photino-window") == self &&
			instance->_lastWidth == bounds.width && instance->_lastHeight == bounds.height)
			instance->InvokeResize(bounds.width, bounds.height);
	}
	return FALSE;
}

gboolean on_window_state_event(GtkWidget *widget, GdkEventWindowState *event, gpointer self)
{
	Photino *instance = ((Photino *)self);
	if (event->new_window_state & GDK_WINDOW_STATE_MAXIMIZED)
	{
		instance->InvokeMaximized();
	}
	else if ((event->new_window_state & GDK_WINDOW_STATE_ICONIFIED) || !gtk_widget_get_mapped(instance->_window))
	{
		instance->InvokeMinimized();
	}
	else if (!(event->new_window_state & GDK_WINDOW_STATE_MAXIMIZED) && !(event->new_window_state & GDK_WINDOW_STATE_ICONIFIED))
	{
		instance->InvokeRestored();
	}
	return TRUE;
}

gboolean on_widget_deleted(GtkWidget *widget, GdkEvent *event, gpointer self)
{
	Photino *instance = ((Photino *)self);
	return instance->InvokeClose();
}

gboolean on_focus_in_event(GtkWidget *widget, GdkEvent *event, gpointer self)
{
	Photino *instance = ((Photino *)self);
	instance->InvokeFocusIn();
	return FALSE;
}

gboolean on_focus_out_event(GtkWidget *widget, GdkEvent *event, gpointer self)
{
	Photino *instance = ((Photino *)self);
	instance->InvokeFocusOut();
	return FALSE;
}

gboolean on_webview_context_menu(WebKitWebView *web_view, GtkWidget *default_menu,
								 WebKitHitTestResult *hit_test_result, gboolean triggered_with_keyboard, gpointer self)
{
	Photino *instance = ((Photino *)self);
	return !instance->_contextMenuEnabled;
}

gboolean on_permission_request(WebKitWebView *web_view, WebKitPermissionRequest *request, gpointer user_data)
{
	bool grant;
	static_cast<Photino*>(user_data)->GetGrantBrowserPermissions(&grant);
	if (!grant) return FALSE;
	webkit_permission_request_allow(request);
	return TRUE;
}

void Photino::HandleCustomSchemeRequest(WebKitURISchemeRequest *request, gpointer)
{
	auto view = webkit_uri_scheme_request_get_web_view(request);
	auto window = static_cast<Photino*>(g_object_get_data(G_OBJECT(view), "photino-window"));
	const char* scheme = webkit_uri_scheme_request_get_scheme(request);
	int numBytes = 0;
	AutoString contentType = nullptr;
	void* dotNetResponse = nullptr;
	if (window && window->_customSchemeCallback &&
		std::find(window->_customSchemeNames.begin(), window->_customSchemeNames.end(), scheme) != window->_customSchemeNames.end())
	{
		auto uri = webkit_uri_scheme_request_get_uri(request);
		dotNetResponse = window->_customSchemeCallback(const_cast<char*>(uri), &numBytes, &contentType);
	}
	if (!dotNetResponse)
	{
		GError *error = g_error_new_literal(G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Resource not found");
		webkit_uri_scheme_request_finish_error(request, error);
		g_error_free(error);
		free(contentType);
		return;
	}
	GInputStream *stream = g_memory_input_stream_new_from_data(dotNetResponse, numBytes, free);
	webkit_uri_scheme_request_finish(request, stream, numBytes, contentType);
	g_object_unref(stream);
	free(contentType);
}

void Photino::AddCustomSchemeHandlers()
{
	WebKitWebContext *context = webkit_web_view_get_context(WEBKIT_WEB_VIEW(_webview));
	for (const auto &value : _customSchemeNames)
	{
		auto key = "photino-scheme-" + value;
		if (g_object_get_data(G_OBJECT(context), key.c_str())) continue;
		webkit_web_context_register_uri_scheme(context, value.c_str(), HandleCustomSchemeRequest, nullptr, nullptr);
		g_object_set_data(G_OBJECT(context), key.c_str(), GINT_TO_POINTER(1));
	}
}

#endif
