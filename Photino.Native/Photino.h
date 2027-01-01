#pragma once
#include <string>
#include <cstdint>
#include <memory>
#include <cstdlib>

#ifdef _WIN32
#include <Windows.h>
#include <atomic>
#include <deque>
#include <wil/com.h>
#include <wil/resource.h>
#include <WebView2.h>
typedef wchar_t *AutoString;
using NativeString = std::wstring;
#else
// AutoString for macOS/Linux
typedef char *AutoString;
using NativeString = std::string;
#endif

#ifdef __APPLE__
#include <Cocoa/Cocoa.h>
#include <Foundation/Foundation.h>
#include <UserNotifications/UserNotifications.h>
#include <WebKit/WebKit.h>
#include <WebKit/WKWebView.h>
#include <WebKit/WKWebViewConfiguration.h>
#include <Security/SecTrust.h>
#endif

#ifdef __linux__
#include <gtk/gtk.h>
#include <webkit2/webkit2.h>
#endif

#include <map>
#include <vector>

struct Monitor
{
	struct MonitorRect
	{
		int x, y;
		int width, height;
	} monitor, work;
	double scale;
};

typedef void (*ACTION)();
enum class ScriptKind : int { Alert, Confirm, Prompt };
enum class ScriptAnswer : int { Unhandled, Dismiss, Accept };
using DialogChar = NativeString::value_type;
using InputDialogCallback = ScriptAnswer (*)(ScriptKind, const DialogChar*, const DialogChar*, DialogChar**);

struct ScriptReply
{
	ScriptAnswer answer = ScriptAnswer::Unhandled;
	DialogChar* text = nullptr;
	ScriptReply() = default;
	ScriptReply(const ScriptReply&) = delete;
	ScriptReply& operator=(const ScriptReply&) = delete;
	~ScriptReply()
	{
#ifdef _WIN32
		CoTaskMemFree(text);
#else
		std::free(text);
#endif
	}
};
typedef char* (*WebObjectCallback)(const char* source, const char* request);
typedef void (*WebMessageReceivedCallback)(AutoString message);

// Valid only during synchronous delivery. Nested message loops restore the previous source.
void DeliverWebMessage(WebMessageReceivedCallback callback, AutoString message, const char* source);
typedef void *(*WebResourceRequestedCallback)(AutoString url, int *outNumBytes, AutoString *outContentType);
typedef int (*GetAllMonitorsCallback)(const Monitor *monitor);
typedef void (*ResizedCallback)(int width, int height);
typedef void (*MaximizedCallback)();
typedef void (*RestoredCallback)();
typedef void (*MinimizedCallback)();
typedef void (*MovedCallback)(int x, int y);
typedef bool (*ClosingCallback)();
typedef void (*FocusInCallback)();
typedef void (*FocusOutCallback)();

class PhotinoDialog;
class Photino;

struct PhotinoInitParams
{
	AutoString StartString;
	AutoString StartUrl;
	AutoString Title;
	AutoString WindowIconFile;
	AutoString TemporaryFilesPath;
	AutoString UserAgent;
	AutoString BrowserControlInitParameters;
	AutoString NotificationRegistrationId;

	Photino *ParentInstance;

	ClosingCallback *ClosingHandler;
	FocusInCallback *FocusInHandler;
	FocusOutCallback *FocusOutHandler;
	ResizedCallback *ResizedHandler;
	MaximizedCallback *MaximizedHandler;
	RestoredCallback *RestoredHandler;
	MinimizedCallback *MinimizedHandler;
	MovedCallback *MovedHandler;
	WebMessageReceivedCallback *WebMessageReceivedHandler;
	AutoString CustomSchemeNames[16];
	WebResourceRequestedCallback *CustomSchemeHandler;

	int Left;
	int Top;
	int Width;
	int Height;
	int Zoom;
	int MinWidth;
	int MinHeight;
	int MaxWidth;
	int MaxHeight;

	bool CenterOnInitialize;
	bool Chromeless;
	bool Transparent;
	bool ContextMenuEnabled;
	bool ZoomEnabled;
	bool DevToolsEnabled;
	bool FullScreen;
	bool Maximized;
	bool Minimized;
	bool Resizable;
	bool Topmost;
	bool UseOsDefaultLocation;
	bool UseOsDefaultSize;
	bool GrantBrowserPermissions;
	bool MediaAutoplayEnabled;
	bool FileSystemAccessEnabled;
	bool WebSecurityEnabled;
	bool JavascriptClipboardAccessEnabled;
	bool MediaStreamEnabled;
	bool SmoothScrollingEnabled;
    bool IgnoreCertificateErrorsEnabled;
	bool NotificationsEnabled;

	int Size;
};

#ifndef _WIN32
struct WindowDispatch {
    uintptr_t token;
    WindowDispatch();
    ~WindowDispatch();
    WindowDispatch(const WindowDispatch&) = delete;
    WindowDispatch& operator=(const WindowDispatch&) = delete;
    void Close();
};
#endif

// Published bit positions for Photino_GetCapabilities_v1. Append new bits, never reuse them.
namespace PhotinoFeatures
{
    constexpr uint32_t RuntimeTransparency = 1u << 0;
    constexpr uint32_t UserZoom = 1u << 1;
    constexpr uint32_t AutoFill = 1u << 2;
    constexpr uint32_t WebObjects = 1u << 3;
    constexpr uint32_t Profiles = 1u << 4;
    constexpr uint32_t ApplicationIcon = 1u << 5;
    constexpr uint32_t RuntimeSchemes = 1u << 6;
    constexpr uint32_t NativeScrolling = 1u << 7;
    constexpr uint32_t CssScrolling = 1u << 8;
    constexpr uint32_t NativeHandle = 1u << 9;
    constexpr uint32_t DisplayScale = 1u << 10;
    constexpr uint32_t Menus = 1u << 11;
    constexpr uint32_t Autoplay = 1u << 12;
    constexpr uint32_t Notifications = 1u << 13;
    constexpr uint32_t WindowFocus = 1u << 14;
    constexpr uint32_t InputDialogs = 1u << 15;
    constexpr uint32_t Common = UserZoom | NativeHandle | DisplayScale | Menus | Autoplay | Notifications | WindowFocus | InputDialogs;
}

class Photino
{
private:
	Photino() = default;
	WebMessageReceivedCallback _webMessageReceivedCallback;
	WebObjectCallback _webObjectCallback = nullptr;
	InputDialogCallback _inputDialog = nullptr;
#ifdef _WIN32
	bool _scriptHookInstalled = false;
	struct PendingScriptDialog {
		wil::com_ptr<ICoreWebView2ScriptDialogOpeningEventArgs> args;
		wil::com_ptr<ICoreWebView2Deferral> deferral;
	};
	std::deque<PendingScriptDialog> _pendingDialogs;
	HRESULT ConfigureScriptDialogs(bool enabled);
#endif
	MovedCallback _movedCallback;
	ResizedCallback _resizedCallback;
	MaximizedCallback _maximizedCallback;
	RestoredCallback _restoredCallback;
	MinimizedCallback _minimizedCallback;
	ClosingCallback _closingCallback;
	FocusInCallback _focusInCallback;
	FocusOutCallback _focusOutCallback;
	std::vector<NativeString> _customSchemeNames;
	WebResourceRequestedCallback _customSchemeCallback;

	NativeString _startUrl;
	NativeString _startString;
	NativeString _temporaryFilesPath;
	NativeString _windowTitle;
	NativeString _iconFileName;
	NativeString _userAgent;
	NativeString _browserControlInitParameters;
	NativeString _notificationRegistrationId;

	bool _transparentEnabled;
	bool _devToolsEnabled;
	bool _grantBrowserPermissions;
	bool _mediaAutoplayEnabled;
	bool _fileSystemAccessEnabled;
	bool _webSecurityEnabled;
	bool _javascriptClipboardAccessEnabled;
	bool _mediaStreamEnabled;
	bool _smoothScrollingEnabled;
    bool _ignoreCertificateErrorsEnabled;
	bool _notificationsEnabled;

	int _zoom;

	Photino *_parent;
	PhotinoDialog *_dialog = nullptr;
	void Show(bool isAlreadyShown);
#ifdef _WIN32
	static HINSTANCE _hInstance;
	HWND _hWnd = nullptr;
	COREWEBVIEW2_COLOR _opaqueWebViewColor{255, 255, 255, 255};
	wil::unique_hicon _smallIcon;
	wil::unique_hicon _largeIcon;
	std::shared_ptr<std::atomic_bool> _alive = std::make_shared<std::atomic_bool>(true);
	uint64_t _documentId = 0;
	HRESULT _startupResult = S_OK;
	wil::com_ptr<ICoreWebView2Environment> _webviewEnvironment;
	wil::com_ptr<ICoreWebView2> _webviewWindow;
	wil::com_ptr<ICoreWebView2Controller> _webviewController;
	HRESULT ReceiveWebMessage(ICoreWebView2* webview, ICoreWebView2WebMessageReceivedEventArgs* args);
	HRESULT HandleWebObjectCall(ICoreWebView2* webview, ICoreWebView2WebMessageReceivedEventArgs* args, const char* source);
	HRESULT EnsureWebViewIsInstalled();
	HRESULT InstallWebView2();
	HRESULT ConfigureWebView();
	void AttachWebView();
	bool ToWide(PhotinoInitParams* params);
	
#elif __linux__
	std::string _profileKey;
	GtkWidget *_webview = nullptr;
	bool _ownsNotificationRef = false;
	GdkGeometry _hints{};
	GMainLoop* _mainLoop = nullptr;
	static void HandleCustomSchemeRequest(WebKitURISchemeRequest *request, gpointer userData);
	void AddCustomSchemeHandlers();
	bool _isFullScreen;
#elif __APPLE__
	void InitializeMac(PhotinoInitParams* initParams, const char* profileKey);
	NSWindow *_window = nil;
	NSColor *_opaqueBackground = nil;
	BOOL _originalOpaque = YES;
	WKWebView *_webview = nil;
	WKWebViewConfiguration *_webviewConfiguration = nil;
	id _windowDelegate = nil;
	id _navigationDelegate = nil;
	id _uiDelegate = nil;
	bool _running = false;
	bool _windowClosed = false;
	
	bool _chromeless;

	int _preMaximizedWidth = 0;
	int _preMaximizedHeight = 0;
	int _preMaximizedXPosition = 0;
	int _preMaximizedYPosition = 0;

	void AttachWebView();
	void AddCustomScheme(AutoString scheme, WebResourceRequestedCallback requestHandler);

	void SetUserAgent(AutoString userAgent);

	void SetPreference(NSString *key, NSNumber *value);
	// void SetPreference(NSString *key, NSUInteger value);
	// void SetPreference(NSString *key, double value);
	void SetPreference(NSString *key, NSString *value);
	// void SetPreference(NSString *key, _WKEditableLinkBehavior value);
	// void SetPreference(NSString *key, _WKJavaScriptRuntimeFlags value);
	// void SetPreference(NSString *key, _WKPitchCorrectionAlgorithm value);
	// void SetPreference(NSString *key, _WKStorageBlockingPolicy value);
	// void SetPreference(NSString *key, _WKDebugOverlayRegions value);
#endif

public:
#ifndef _WIN32
    WindowDispatch dispatch;
#endif
	static uint32_t QueryCapabilities(Photino* window);
	void SetWebObjectHandler(WebObjectCallback handler) { _webObjectCallback = handler; }
	bool SetInputDialogHandler(InputDialogCallback callback)
	{
#ifdef _WIN32
		if (_webviewWindow && FAILED(ConfigureScriptDialogs(callback != nullptr))) return false;
#endif
		_inputDialog = callback;
		return true;
	}
	bool RequestInput(ScriptKind kind, const DialogChar* message, const DialogChar* initial, ScriptReply& reply)
	{
		if (!_inputDialog) return false;
		reply.answer = _inputDialog(kind, message, initial, &reply.text);
		return reply.answer != ScriptAnswer::Unhandled;
	}
	std::string CallWebObject(const char* source, const char* request);
	bool _contextMenuEnabled;
	bool _zoomEnabled;

#ifdef _WIN32
	static void Register(HINSTANCE hInstance);
	static void SetWebView2RuntimePath(AutoString pathToWebView2);
	HWND getHwnd();
	void WindowDestroyed();
	void DispatchScriptDialog();
	uint64_t DocumentId() const { return _documentId; }
	HRESULT StartupResult() const { return _startupResult; }
	void FailStartup(HRESULT error);
	using AutoFillCompletion = void (__cdecl *)(HRESULT);
	HRESULT BeginClearBrowserAutoFill(AutoFillCompletion completion);
	void RefitContent();
	void FocusWebView2();
	void NotifyWebView2WindowMove();
	void GetNotificationsEnabled(bool* enabled);
	static std::wstring ToUTF16String(AutoString source);
	bool _fullScreen = false;
	int _minWidth;
	int _minHeight;
	int _maxWidth;
	int _maxHeight;
#elif __linux__
	WebKitSettings* create_webkit_settings();
	void set_webkit_customsettings(WebKitSettings* settings);
	GtkWidget *_window = nullptr;
	bool _chromeless = false;
	int _lastHeight = 0;
	int _lastWidth = 0;
	int _lastTop = 0;
	int _lastLeft = 0;
	int _minWidth;
	int _minHeight;
	int _maxWidth;
	int _maxHeight;
#elif __APPLE__
	void WindowWillClose();
	static void Register();
#endif

	Photino(PhotinoInitParams *initParams);
#ifndef _WIN32
	Photino(PhotinoInitParams* initParams, const char* profileKey);
#endif
	~Photino();

	PhotinoDialog *GetDialog() const { return _dialog; };

	void Center();
	void ClearBrowserAutoFill();
	void Focus();
	void Close();

	void GetTransparentEnabled(bool *enabled);
	void GetContextMenuEnabled(bool *enabled);
	void GetZoomEnabled(bool *enabled);
	void GetDevToolsEnabled(bool *enabled);
	void GetFullScreen(bool *fullScreen);
	void GetGrantBrowserPermissions(bool *grant);
	AutoString GetUserAgent();
	void GetMediaAutoplayEnabled(bool* enabled);
	void GetFileSystemAccessEnabled(bool* enabled);
	void GetWebSecurityEnabled(bool* enabled);
	void GetJavascriptClipboardAccessEnabled(bool* enabled);
	void GetMediaStreamEnabled(bool* enabled);
	void GetSmoothScrollingEnabled(bool* enabled);
	AutoString GetIconFileName();
	void GetMaximized(bool *isMaximized);
	void GetMinimized(bool *isMinimized);
	void GetPosition(int *x, int *y);
	void GetResizable(bool *resizable);
	unsigned int GetScreenDpi();
	void* NativeWindowHandle() const
	{
#ifdef _WIN32
		return _hWnd;
#else
		return _window;
#endif
	}
	double DisplayScaleFactor() const
	{
#ifdef _WIN32
		return GetDpiForWindow(_hWnd) / 96.0;
#elif __linux__
		return gtk_widget_get_scale_factor(_window);
#else
		return [_window backingScaleFactor];
#endif
	}
	void GetSize(int *width, int *height);
	AutoString GetTitle();
	void GetTopmost(bool *topmost);
	void GetZoom(int *zoom);
	void GetIgnoreCertificateErrorsEnabled(bool* enabled);

	void NavigateToString(AutoString content);
	void NavigateToUrl(AutoString url);
	void Restore(); // required anymore?backward compat?
	void SendWebMessage(AutoString message);

	void SetTransparentEnabled(bool enabled);
	void SetContextMenuEnabled(bool enabled);
	void SetZoomEnabled(bool enabled);
	void SetDevToolsEnabled(bool enabled);
	void SetIconFile(AutoString filename);
	void SetFullScreen(bool fullScreen);
	void SetMaximized(bool maximized);
	void SetMaxSize(int width, int height);
	void SetMinimized(bool minimized);
	void SetMinSize(int width, int height);
	void SetPosition(int x, int y);
	void SetResizable(bool resizable);
	void SetSize(int width, int height);
	void SetTitle(AutoString title);
	void SetTopmost(bool topmost);
	void SetZoom(int zoom);

	void ShowNotification(AutoString title, AutoString message);
	void WaitForExit();
	void CloseWebView();

	// Callbacks
	void AddCustomSchemeName(AutoString scheme)
	{
#ifdef _WIN32
		_customSchemeNames.push_back(ToUTF16String(scheme));
#else
		_customSchemeNames.emplace_back(scheme);
#ifdef __linux__
		if (_webview) AddCustomSchemeHandlers();
#endif
#endif
	}
	void GetAllMonitors(GetAllMonitorsCallback callback);
	void SetClosingCallback(ClosingCallback callback) { _closingCallback = callback; }
	void SetFocusInCallback(FocusInCallback callback) { _focusInCallback = callback; }
	void SetFocusOutCallback(FocusOutCallback callback) { _focusOutCallback = callback; }
	void SetMovedCallback(MovedCallback callback) { _movedCallback = callback; }
	void SetResizedCallback(ResizedCallback callback) { _resizedCallback = callback; }
	void SetMaximizedCallback(MaximizedCallback callback) { _maximizedCallback = callback; }
	void SetRestoredCallback(RestoredCallback callback) { _restoredCallback = callback; }
	void SetMinimizedCallback(MinimizedCallback callback) { _minimizedCallback = callback; }

	void Invoke(ACTION callback);
	bool InvokeClose()
	{
		if (_closingCallback)
			return _closingCallback();
		else
			return false;
	}
	void InvokeFocusIn()
	{
		if (_focusInCallback)
			return _focusInCallback();
	}
	void InvokeFocusOut()
	{
		if (_focusOutCallback)
			return _focusOutCallback();
	}
	void InvokeMove(int x, int y)
	{
		if (_movedCallback)
			_movedCallback(x, y);
	}
	void InvokeResize(int width, int height)
	{
		if (_resizedCallback)
			_resizedCallback(width, height);
	}
	void InvokeMaximized()
	{
		if (_maximizedCallback)
			return _maximizedCallback();
	}
	void InvokeRestored()
	{
		if (_restoredCallback)
			return _restoredCallback();
	}
	void InvokeMinimized()
	{
		if (_minimizedCallback)
			return _minimizedCallback();
	}
};
