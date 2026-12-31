#ifdef __linux__
#include "Photino.h"
#include "Photino.Dialog.h"
#include <algorithm>
#include <mutex>
#include <condition_variable>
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

std::mutex invokeLockMutex;

struct InvokeWaitInfo
{
	ACTION callback;
	std::condition_variable completionNotifier;
	bool isCompleted;
};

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

Photino::Photino(PhotinoInitParams *initParams) : _webview(nullptr)
{
	// It makes xlib thread safe.
	// Needed for get_position.
	XInitThreads();
	gtk_init(0, NULL);
	notify_init(initParams->Title);

	if (initParams->Size != sizeof(PhotinoInitParams))
	{
		GtkWidget *dialog = gtk_message_dialog_new(
			nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Initial parameters passed are %i bytes, but expected %lu bytes.", initParams->Size, sizeof(PhotinoInitParams));
		gtk_dialog_run(GTK_DIALOG(dialog));
		gtk_widget_destroy(dialog);
		exit(0);
	}

	_windowTitle = initParams->Title ? initParams->Title : "";
	_startUrl = initParams->StartUrl ? initParams->StartUrl : "";
	_startString = initParams->StartString ? initParams->StartString : "";
	_userAgent = initParams->UserAgent ? initParams->UserAgent : "";
	_browserControlInitParameters = initParams->BrowserControlInitParameters ? initParams->BrowserControlInitParameters : "";

	_transparentEnabled = initParams->Transparent;
	_contextMenuEnabled = initParams->ContextMenuEnabled;
	_zoomEnabled = true; // initParams->ZoomEnabled;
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

	if (initParams->Chromeless)
		gtk_window_set_decorated(GTK_WINDOW(_window), false);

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

	g_signal_connect(_window, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer data) {
		auto self = static_cast<Photino*>(data);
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
	delete _dialog;
	notify_uninit();
	if (_window) gtk_widget_destroy(_window);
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
	// TODO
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
	gtk_window_close(GTK_WINDOW(_window));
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
	double rawValue = 0;
	rawValue = webkit_web_view_get_zoom_level(WEBKIT_WEB_VIEW(_webview));
	rawValue = (rawValue * 100.0) + 0.5;
	*zoom = (int)rawValue;
}

void Photino::NavigateToString(AutoString content)
{
	webkit_web_view_load_html(WEBKIT_WEB_VIEW(_webview), content, NULL);
}

void Photino::NavigateToUrl(AutoString url)
{
	webkit_web_view_load_uri(WEBKIT_WEB_VIEW(_webview), url);
}

void Photino::Restore()
{
	gtk_window_present(GTK_WINDOW(_window));
}

void Photino::SendWebMessage(AutoString message)
{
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
    //! Not implemented (supported?) on Linux
}

void Photino::SetDevToolsEnabled(bool enabled)
{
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
	double newZoom = zoom / 100.0;
	webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(_webview), newZoom);
}

void Photino::SetTransparentEnabled(bool enabled)
{
	_transparentEnabled = enabled;

	gtk_window_set_decorated(GTK_WINDOW(_window), !enabled);	//hide/show window chrome

	GdkScreen* screen = gtk_window_get_screen(GTK_WINDOW(_window));
	GdkVisual* rgba_visual = gdk_screen_get_rgba_visual(screen);
	if (rgba_visual)
	{
		gtk_widget_set_visual(GTK_WIDGET(_window), rgba_visual);
		gtk_widget_set_app_paintable(GTK_WIDGET(_window), true);

		GdkRGBA color;
		webkit_web_view_get_background_color(WEBKIT_WEB_VIEW(_webview), &color);
		if (enabled)
			color.alpha = 0;
		else
			color.alpha = 1;

		webkit_web_view_set_background_color(WEBKIT_WEB_VIEW(_webview), &color);
	}
}

void Photino::ShowNotification(AutoString title, AutoString message)
{
	NotifyNotification *notification = notify_notification_new(title, message, nullptr);
	notify_notification_set_icon_from_pixbuf(notification, gtk_window_get_icon(GTK_WINDOW(_window)));
	notify_notification_show(notification, NULL);
	g_object_unref(G_OBJECT(notification));
}

void Photino::WaitForExit()
{
	if (!_window) return;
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

static gboolean invokeCallback(gpointer data)
{
	InvokeWaitInfo *waitInfo = (InvokeWaitInfo *)data;
	waitInfo->callback();
	{
		std::lock_guard<std::mutex> guard(invokeLockMutex);
		waitInfo->isCompleted = true;
		waitInfo->completionNotifier.notify_one();
	}
	return false;
}

void Photino::Invoke(ACTION callback)
{
	InvokeWaitInfo waitInfo = {};
	waitInfo.callback = callback;
	gdk_threads_add_idle(invokeCallback, &waitInfo);

	// Block until the callback is actually executed and completed
	// TODO: Add return values, exception handling, etc.
	std::unique_lock<std::mutex> uLock(invokeLockMutex);
	waitInfo.completionNotifier.wait(uLock, [&]
									 { return waitInfo.isCompleted; });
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
		struct sigaction old_action;
		sigaction(SIGCHLD, NULL, &old_action);
		WebKitUserContentManager *contentManager = webkit_user_content_manager_new();
		// Give WebKit its acceleration policy before it initializes the view.
		WebKitSettings* settings = create_webkit_settings();
		_webview = GTK_WIDGET(g_object_new(WEBKIT_TYPE_WEB_VIEW,
			"user-content-manager", contentManager, "settings", settings, nullptr));
		g_object_unref(settings);

		g_object_set_data(G_OBJECT(_webview), "photino-window", this);
		AddCustomSchemeHandlers();
		auto manager = webkit_web_view_get_website_data_manager(WEBKIT_WEB_VIEW(_webview));
		webkit_website_data_manager_set_tls_errors_policy(manager,
			_ignoreCertificateErrorsEnabled ? WEBKIT_TLS_ERRORS_POLICY_IGNORE : WEBKIT_TLS_ERRORS_POLICY_FAIL);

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
				if (event.isTrusted && !event.defaultPrevented && data && data.types.length === 0 &&
					event.target instanceof Element && event.target.draggable) {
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
		else
		{
			GtkWidget *dialog = gtk_message_dialog_new(
				nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Neither StartUrl not StartString was specified");
			gtk_dialog_run(GTK_DIALOG(dialog));
			gtk_widget_destroy(dialog);
			exit(0);
		}
		sigaction(SIGCHLD, &old_action, NULL);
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

	if (!_browserControlInitParameters.empty())
		Photino::set_webkit_customsettings(settings);		//if any custom init parameters were passed, set them now.

	return settings;
}

void Photino::set_webkit_customsettings(WebKitSettings* settings)
{
	//parse the JSON out of _browserControlInitParameters
	json data = json::parse(_browserControlInitParameters);
	for (auto it = data.begin(); it != data.end(); ++it)
	{
		json key = it.key();
		json value = it.value();

		if (value.is_string() && (it.key() == "hardware-acceleration-policy" || it.key() == "hardware_acceleration_policy"))
		{
			const auto& name = value.get_ref<const std::string&>();
			auto policies = G_ENUM_CLASS(g_type_class_ref(WEBKIT_TYPE_HARDWARE_ACCELERATION_POLICY));
			auto policy = g_enum_get_value_by_nick(policies, name.c_str());
			if (!policy) policy = g_enum_get_value_by_name(policies, name.c_str());
			if (policy)
				webkit_settings_set_hardware_acceleration_policy(settings, static_cast<WebKitHardwareAccelerationPolicy>(policy->value));
			else
				g_warning("Unknown WebKit hardware acceleration policy: %s", name.c_str());
			g_type_class_unref(policies);
			continue;
		}

		// Use g_object_set_property to set the property on the settings object
		// instead of relying on the webkit2gtk API to set the properties.
		// https://docs.gtk.org/gobject/method.Object.set_property.html
        gchar* propertyName = g_strdup(key.get<std::string>().c_str());
        GValue* propertyValue = g_new0(GValue, 1);

        if (value.is_string())
		{
            g_value_init(propertyValue, G_TYPE_STRING);
            g_value_set_string(propertyValue, value.get<std::string>().c_str());
		}
		else if (value.is_boolean())
		{
            g_value_init(propertyValue, G_TYPE_BOOLEAN);
            g_value_set_boolean(propertyValue, value.get<bool>());
		}
		else if (value.is_number_integer())
		{
            g_value_init(propertyValue, G_TYPE_INT);
            g_value_set_int(propertyValue, value.get<int>());
		}
		else if (value.is_number_float())
		{
            g_value_init(propertyValue, G_TYPE_DOUBLE);
            g_value_set_double(propertyValue, value.get<double>());
		}
		else
		{
			// Throw an error
			GtkWidget* dialog = gtk_message_dialog_new(
				nullptr, GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "Invalid value type for key: %s", propertyName);
			gtk_dialog_run(GTK_DIALOG(dialog));
			gtk_widget_destroy(dialog);
			exit(0);
		}

    	g_object_set_property(G_OBJECT(settings), propertyName, propertyValue);

        g_value_unset(propertyValue);
        g_free(propertyValue);
        g_free(propertyName);
	}
}

gboolean on_configure_event(GtkWidget *widget, GdkEvent *event, gpointer self)
{
	if (event->type == GDK_CONFIGURE)
	{
		Photino *instance = ((Photino *)self);

		if (instance->_lastLeft != event->configure.x || instance->_lastTop != event->configure.y)
		{
			instance->InvokeMove(event->configure.x, event->configure.y);
			instance->_lastLeft = event->configure.x;
			instance->_lastTop = event->configure.y;
		}

		if (instance->_lastHeight != event->configure.height || instance->_lastWidth != event->configure.width)
		{
			instance->InvokeResize(event->configure.width, event->configure.height);
			instance->_lastWidth = event->configure.width;
			instance->_lastHeight = event->configure.height;
		}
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
	WebKitWebContext *context = webkit_web_context_get_default();
	for (const auto &value : _customSchemeNames)
	{
		auto key = "photino-scheme-" + value;
		if (g_object_get_data(G_OBJECT(context), key.c_str())) continue;
		webkit_web_context_register_uri_scheme(context, value.c_str(), HandleCustomSchemeRequest, nullptr, nullptr);
		g_object_set_data(G_OBJECT(context), key.c_str(), GINT_TO_POINTER(1));
	}
}

#endif
