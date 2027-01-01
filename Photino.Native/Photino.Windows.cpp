#include "Photino.h"
#include "Photino.Dialog.h"
#include "Photino.Windows.DarkMode.h"
#include "Photino.Windows.Dpi.h"
#include "Photino.Windows.ToastHandler.h"
#include "Photino.Windows.Installer.h"

#include "Photino.Menu.h"
#include <comdef.h>
#include <Shlwapi.h>
#include <wrl.h>
#include <windows.h>
#include <algorithm>
#include <limits>
#include <mutex>
#include <WebView2EnvironmentOptions.h>
#include <Shellscalingapi.h>
#include <dwmapi.h>
#pragma comment(lib, "Dwmapi.lib")

#pragma comment(lib, "Shcore.lib")
#pragma comment(lib, "Urlmon.lib")
#pragma warning(disable: 4996)		//disable warning about wcscpy vs. wcscpy_s

#define WM_USER_INVOKE (WM_USER + 0x0002)
#define WM_SCRIPT_DIALOG (WM_APP + 183)

using namespace WinToastLib;
using namespace Microsoft::WRL;

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LPCWSTR CLASS_NAME = L"Photino";
HINSTANCE Photino::_hInstance;
thread_local HWND messageLoopRootWindowHandle;
static thread_local bool windowDestroyed;
static thread_local ACTION afterWindowDestroyed;
thread_local std::map<HWND, Photino*> hwndToPhotino;
static Photino* FindWindowOwner(HWND hwnd)
{
	auto found = hwndToPhotino.find(hwnd);
	return found == hwndToPhotino.end() ? nullptr : found->second;
}
namespace
{
	// Install() can run in WindowCreated, before the message loop starts.
	thread_local HMENU installedMenu = nullptr;
	thread_local HWND menuWindow = nullptr;
	thread_local PhotinoMenus::Callback menuCallback = nullptr;
	thread_local std::vector<std::string> menuCommands;

	bool AppendItems(HMENU menu, const std::vector<PhotinoMenus::Item>& items,
		std::vector<std::string>& commands)
	{
		for (const auto& item : items)
		{
			if (item.separator)
			{
				if (!AppendMenuW(menu, MF_SEPARATOR, 0, nullptr)) return false;
				continue;
			}

			// A single ampersand introduces a Win32 mnemonic. Display JSON titles literally.
			std::string label;
			for (char c : item.title)
			{
				if (c == '&') label += '&';
				label += c;
			}
			auto title = Photino::ToUTF16String(reinterpret_cast<AutoString>(&label[0]));
			const UINT flags = item.enabled ? MF_ENABLED : MF_GRAYED;
			if (item.submenu)
			{
				HMENU popup = CreatePopupMenu();
				if (!popup) return false;
				if (!AppendItems(popup, item.children, commands) ||
					!AppendMenuW(menu, flags | MF_POPUP, reinterpret_cast<UINT_PTR>(popup), title.c_str()))
				{
					DestroyMenu(popup);
					return false;
				}
			}
			else
			{
				// WM_COMMAND carries a 16-bit menu ID. Reserve zero for non-commands.
				if (commands.size() >= 0xffff) return false;
				commands.push_back(item.enabled ? item.id : std::string());
				if (!AppendMenuW(menu, flags, commands.size(), title.c_str())) return false;
			}
		}
		return true;
	}
}

extern "C" __declspec(dllexport) int Photino_SetMenu(const char* definition, PhotinoMenus::Callback callback)
{
	if (!menuWindow || GetMenu(menuWindow) != installedMenu) return 0;
	std::vector<PhotinoMenus::Item> items;
	if (!PhotinoMenus::Parse(definition, items) || (!items.empty() && !callback)) return 0;

	HMENU next = items.empty() ? nullptr : CreateMenu();
	std::vector<std::string> commands;
	HMENU previous = installedMenu;
	if ((!items.empty() && (!next || !AppendItems(next, items, commands))) || !SetMenu(menuWindow, next))
	{
		if (next) DestroyMenu(next);
		return 0;
	}
	installedMenu = next;
	menuCommands.swap(commands);
	menuCallback = next ? callback : nullptr;
	if (previous) DestroyMenu(previous);
	DrawMenuBar(menuWindow);
	return 1;
}

// A window message carries an opaque key. Only the sending thread owns the request.
struct InvokeRequest {
	HWND hwnd;
	Photino* instance;
	ACTION callback;
};
static std::mutex invokeMutex;
static std::map<const InvokeRequest*, InvokeRequest> pendingInvokes;

static int DispatchToWindow(HWND hwnd, Photino* instance, ACTION callback)
{
	if (!hwnd || !instance || !callback) return 0;
	InvokeRequest request{hwnd, instance, callback};
	{
		std::lock_guard<std::mutex> guard(invokeMutex);
		pendingInvokes.emplace(&request, request);
	}
	auto result = SendMessageW(hwnd, WM_USER_INVOKE, reinterpret_cast<WPARAM>(&request), 0);
	std::lock_guard<std::mutex> guard(invokeMutex);
	pendingInvokes.erase(&request);
	return static_cast<int>(result);
}

static std::wstring _webview2RuntimePath;



struct ShowMessageParams
{
	std::wstring title;
	std::wstring body;
	UINT type = 0;
};


const HBRUSH darkBrush = CreateSolidBrush(RGB(0, 0, 0));
const HBRUSH lightBrush = CreateSolidBrush(RGB(255, 255, 255));

void Photino::Register(HINSTANCE hInstance)
{
	InitDarkModeSupport();

	_hInstance = hInstance;

	// Register the window class
	WNDCLASSEX wcx;
	wcx.cbSize = sizeof WNDCLASSEX;
	wcx.style = CS_HREDRAW | CS_VREDRAW;
	wcx.lpfnWndProc = WindowProc;
	wcx.cbClsExtra = 0;
	wcx.cbWndExtra = 0;
	wcx.hInstance = hInstance;
	wcx.hIcon = LoadIcon(hInstance, IDI_APPLICATION);
	wcx.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wcx.hbrBackground = IsDarkModeEnabled() ? darkBrush : lightBrush;
	wcx.lpszMenuName = nullptr;
	wcx.lpszClassName = CLASS_NAME;
	wcx.hIconSm = LoadIcon(hInstance, IDI_APPLICATION);

	RegisterClassEx(&wcx);

	SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

// Window sizes use 96-DPI units. Desktop coordinates and monitor rectangles stay in pixels.
using PhotinoDpi::WindowPixels;

static int InitialPixels(int requested, int actual, int minimum, int maximum, UINT dpi)
{
	const int pixels = requested == CW_USEDEFAULT ? actual : WindowPixels(requested, dpi);
	return PhotinoDpi::LimitPixels(pixels, minimum, maximum, dpi);
}

Photino::Photino(PhotinoInitParams* initParams) : Photino()
{
	_windowTitle = ToUTF16String(initParams->Title);
	_startUrl = ToUTF16String(initParams->StartUrl);
	_startString = ToUTF16String(initParams->StartString);
	_temporaryFilesPath = ToUTF16String(initParams->TemporaryFilesPath);
	_userAgent = ToUTF16String(initParams->UserAgent);
	_browserControlInitParameters = ToUTF16String(initParams->BrowserControlInitParameters);
	_notificationRegistrationId = ToUTF16String(initParams->NotificationRegistrationId);
	if (initParams->NotificationsEnabled)
	{
		WinToast::instance()->setAppName(_windowTitle);
		WinToast::instance()->setAppUserModelId(_notificationRegistrationId.empty() ? _windowTitle : _notificationRegistrationId);
	}

	_transparentEnabled = initParams->Transparent;
	_contextMenuEnabled = initParams->ContextMenuEnabled;
	_zoomEnabled = initParams->ZoomEnabled;
	_devToolsEnabled = initParams->DevToolsEnabled;
	_grantBrowserPermissions = initParams->GrantBrowserPermissions;
	_mediaAutoplayEnabled = initParams->MediaAutoplayEnabled;
	_fileSystemAccessEnabled = initParams->FileSystemAccessEnabled;
	_webSecurityEnabled = initParams->WebSecurityEnabled;
	_javascriptClipboardAccessEnabled = initParams->JavascriptClipboardAccessEnabled;
	_mediaStreamEnabled = initParams->MediaStreamEnabled;
	_smoothScrollingEnabled = initParams->SmoothScrollingEnabled;
    _ignoreCertificateErrorsEnabled = initParams->IgnoreCertificateErrorsEnabled;
	_notificationsEnabled = initParams->NotificationsEnabled;

	_zoom = initParams->Zoom;
	_minWidth = initParams->MinWidth;
	_minHeight = initParams->MinHeight;
	_maxWidth = initParams->MaxWidth;
	_maxHeight = initParams->MaxHeight;

	//these handlers are ALWAYS hooked up
	_webMessageReceivedCallback = (WebMessageReceivedCallback)initParams->WebMessageReceivedHandler;
	_resizedCallback = (ResizedCallback)initParams->ResizedHandler;
	_maximizedCallback = (MaximizedCallback)initParams->MaximizedHandler;
	_restoredCallback = (RestoredCallback)initParams->RestoredHandler;
	_minimizedCallback = (MinimizedCallback)initParams->MinimizedHandler;
	_movedCallback = (MovedCallback)initParams->MovedHandler;
	_closingCallback = (ClosingCallback)initParams->ClosingHandler;
	_focusInCallback = (FocusInCallback)initParams->FocusInHandler;
	_focusOutCallback = (FocusOutCallback)initParams->FocusOutHandler;
	_customSchemeCallback = (WebResourceRequestedCallback)initParams->CustomSchemeHandler;

	//copy strings from the fixed size array passed, but only if they have a value.
	for (int i = 0; i < 16; ++i)
	{
		if (initParams->CustomSchemeNames[i] != NULL)
			AddCustomSchemeName(initParams->CustomSchemeNames[i]);
	}

	_parent = initParams->ParentInstance;

	//wchar_t msg[50];
	//swprintf(msg, 50, L"Height: %i  Width: %i  Left: %d  Top: %d", initParams->Height, initParams->Width, initParams->Left, initParams->Top);
	//MessageBox(nullptr, msg, L"", MB_OK);


	if (initParams->UseOsDefaultSize)
	{
		initParams->Width = CW_USEDEFAULT;
		initParams->Height = CW_USEDEFAULT;
	}
	else
	{
		if (initParams->Width <= 0) initParams->Width = CW_USEDEFAULT;
		if (initParams->Height <= 0) initParams->Height = CW_USEDEFAULT;
	}

	if (initParams->UseOsDefaultLocation)
	{
		initParams->Left = CW_USEDEFAULT;
		initParams->Top = CW_USEDEFAULT;
	}

	_fullScreen = initParams->FullScreen;
	if (_fullScreen)
	{
		initParams->Left = 0;
		initParams->Top = 0;
		initParams->Width = GetSystemMetrics(SM_CXSCREEN);
		initParams->Height = GetSystemMetrics(SM_CYSCREEN);
	}

	if (initParams->Chromeless)
	{
		//CW_USEDEFAULT CAN NOT BE USED ON POPUP WINDOWS
		if (initParams->Left == CW_USEDEFAULT && initParams->Top == CW_USEDEFAULT) initParams->CenterOnInitialize = true;
		if (initParams->Left == CW_USEDEFAULT) initParams->Left = 0;
		if (initParams->Top == CW_USEDEFAULT) initParams->Top = 0;
		if (initParams->Height == CW_USEDEFAULT) initParams->Height = 600;
		if (initParams->Width == CW_USEDEFAULT) initParams->Width = 800;
	}

	// Windows only supplies a default height when the width is also CW_USEDEFAULT.
	// Apply any requested axis to the hidden window once the monitor DPI is known.
	const bool defaultExtent = initParams->Width == CW_USEDEFAULT || initParams->Height == CW_USEDEFAULT;
	_hWnd = CreateWindowEx(
		0,
		CLASS_NAME,					//Window class
		_windowTitle.c_str(),		//Window text
		initParams->Chromeless || initParams->FullScreen ? WS_POPUP : WS_OVERLAPPEDWINDOW,	//Window style

		// Size and position
		initParams->Left, initParams->Top,
		defaultExtent ? CW_USEDEFAULT : initParams->Width,
		defaultExtent ? CW_USEDEFAULT : initParams->Height,

		nullptr,    //Parent window handle
		nullptr,    //Menu
		_hInstance, //Instance handle
		this        //Additional application data
	);
	if (!_hWnd) {
		_startupResult = HRESULT_FROM_WIN32(GetLastError());
		return;
	}
	// Windows selects the initial monitor. Size the hidden window before registering callbacks.
	if (!initParams->FullScreen)
	{
		const UINT dpi = GetDpiForWindow(_hWnd);
		RECT bounds{};
		GetWindowRect(_hWnd, &bounds);
		const int width = InitialPixels(initParams->Width, bounds.right - bounds.left, _minWidth, _maxWidth, dpi);
		const int height = InitialPixels(initParams->Height, bounds.bottom - bounds.top, _minHeight, _maxHeight, dpi);
		if (width != bounds.right - bounds.left || height != bounds.bottom - bounds.top)
			SetWindowPos(_hWnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	}
	hwndToPhotino[_hWnd] = this;
	if (!_parent && !menuWindow) menuWindow = _hWnd;

	if (initParams->WindowIconFile != NULL)
	{
		SetIconFile(initParams->WindowIconFile);
	}
		

	if (initParams->CenterOnInitialize)
		Photino::Center();

	if (initParams->Minimized)
		SetMinimized(true);

	if (initParams->Maximized)
		SetMaximized(true);

	//if (initParams->Resizable == false)
	SetResizable(initParams->Resizable);

	if (initParams->Topmost)
		SetTopmost(true);

	if (initParams->NotificationsEnabled)
	{
		WinToast::instance()->initialize();

	}

	_dialog = new PhotinoDialog(this);

	bool isAlreadyShown = initParams->Minimized || initParams->Maximized;
	Photino::Show(isAlreadyShown);
}

Photino::~Photino()
{
	if (_hWnd) DestroyWindow(_hWnd);
	*_alive = false;
	delete _dialog;
}

void Photino::WindowDestroyed()
{
	windowDestroyed = true;
	*_alive = false;
	_documentId = 0;
	_hWnd = nullptr;
	// Completion and controller shutdown can pump messages. Invalidate the
	// window first and complete outstanding requests before closing WebView2.
	auto pending = std::move(_pendingDialogs);
	for (auto& dialog : pending) dialog.deferral->Complete();
	CloseWebView();
}

void Photino::FailStartup(HRESULT error)
{
	if (FAILED(_startupResult)) return;
	_startupResult = error;
	if (_hWnd) DestroyWindow(_hWnd);
}

HWND Photino::getHwnd()
{
	return _hWnd;
}


LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	switch (uMsg)
	{
	case WM_COMMAND:
	{
		const UINT command = LOWORD(wParam);
		if (hwnd == menuWindow && menuCallback && !lParam && !HIWORD(wParam) &&
			command && command <= menuCommands.size())
		{
			// A command handler may replace the menu while it runs.
			const auto id = menuCommands[command - 1];
			if (!id.empty()) menuCallback(id.c_str());
			return 0;
		}
		break;
	}
	case WM_CREATE: 
	{
		EnableDarkMode(hwnd, true);
		if (IsDarkModeEnabled()) 
			RefreshNonClientArea(hwnd);
		break;
	}
	case WM_GETDPISCALEDSIZE:
	{
		auto owner = FindWindowOwner(hwnd);
		auto pending = reinterpret_cast<SIZE*>(lParam);
		const UINT source = GetDpiForWindow(hwnd);
		const UINT target = static_cast<UINT>(wParam);
		if (!owner || owner->_fullScreen || IsZoomed(hwnd) || IsIconic(hwnd) ||
			!source || !target || !pending || pending->cx <= 0 || pending->cy <= 0)
			return FALSE;

		// Let Windows position the proposed rectangle relative to the drag cursor.
		pending->cx = PhotinoDpi::TransitionPixels(pending->cx, source, target, owner->_minWidth, owner->_maxWidth);
		pending->cy = PhotinoDpi::TransitionPixels(pending->cy, source, target, owner->_minHeight, owner->_maxHeight);
		return TRUE;
	}
	case WM_DPICHANGED:
	{
		if (!lParam) return 0;
		RECT* newWindowRect = (RECT*)lParam;

		SetWindowPos(
			hwnd,
			NULL,
			newWindowRect->left,
			newWindowRect->top,
			newWindowRect->right - newWindowRect->left,
			newWindowRect->bottom - newWindowRect->top,
			SWP_NOZORDER | SWP_NOACTIVATE
		);

		return 0;
	}
	case WM_SETTINGCHANGE: 
	{
		if (IsColorSchemeChange(lParam))
			SendMessageW(hwnd, WM_THEMECHANGED, 0, 0);

		break;
	}
	case WM_THEMECHANGED:
	{
		EnableDarkMode(hwnd, IsDarkModeEnabled());
		RefreshNonClientArea(hwnd);
		InvalidateRect(hwnd, NULL, TRUE);
		break;
	}
	case WM_ERASEBKGND:
	case WM_PAINT:
	{
		auto window = hwndToPhotino.find(hwnd);
		bool transparent = false;
		if (window != hwndToPhotino.end() && window->second)
			window->second->GetTransparentEnabled(&transparent);
		if (uMsg == WM_ERASEBKGND) {
			if (transparent) return 1;
			break;
		}

		// Keep the host surface transparent behind the WebView2 child window.
		PAINTSTRUCT ps{};
		auto dc = BeginPaint(hwnd, &ps);
		auto brush = transparent ? static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH))
			: (IsDarkModeEnabled() ? darkBrush : lightBrush);
		FillRect(dc, &ps.rcPaint, brush);
		EndPaint(hwnd, &ps);
		return 0;
	}
	case WM_ACTIVATE:
	{
		Photino* Photino = FindWindowOwner(hwnd);
		if (!Photino) break;
		if (LOWORD(wParam) == WA_INACTIVE) 
		{
			Photino->InvokeFocusOut();
		}
		else 
		{
			Photino->FocusWebView2();
			if (FindWindowOwner(hwnd) == Photino) Photino->InvokeFocusIn();

			return 0;
		}
		break;
	}
	case WM_CLOSE:
	{
		Photino* Photino = FindWindowOwner(hwnd);
		if (Photino)
		{
			bool doNotClose = Photino->InvokeClose();

			if (!doNotClose && FindWindowOwner(hwnd) == Photino)
			{
				DestroyWindow(hwnd);
			}
		}

		return 0;
	}
	case WM_DESTROY:
	{
		auto window = FindWindowOwner(hwnd);
		hwndToPhotino.erase(hwnd);
		if (window) window->WindowDestroyed();
		if (hwnd == menuWindow)
		{
			auto callback = menuCallback;
			menuWindow = nullptr;
			installedMenu = nullptr;
			menuCallback = nullptr;
			menuCommands.clear();
			if (callback) callback(nullptr);
		}
		// Only terminate the message loop if the window being closed is the one that
		// started the message loop
		if (hwnd == messageLoopRootWindowHandle)
			PostQuitMessage(0);

		return 0;
	}
	case WM_SCRIPT_DIALOG:
	{
		auto found = hwndToPhotino.find(hwnd);
		if (found != hwndToPhotino.end() && found->second) found->second->DispatchScriptDialog();
		return 0;
	}
	case WM_USER_INVOKE:
	{
		ACTION callback;
		{
			std::lock_guard<std::mutex> guard(invokeMutex);
			auto pending = pendingInvokes.find(reinterpret_cast<const InvokeRequest*>(wParam));
			auto window = hwndToPhotino.find(hwnd);
			if (pending == pendingInvokes.end() || pending->second.hwnd != hwnd ||
				window == hwndToPhotino.end() || pending->second.instance != window->second) return 0;
			callback = pending->second.callback;
			pendingInvokes.erase(pending);
		}
		callback();
		return 1;
	}
	case WM_GETMINMAXINFO:
	{
		Photino* Photino = FindWindowOwner(hwnd);
		if (Photino == NULL)
			return 0;

		const UINT dpi = GetDpiForWindow(hwnd);
		MINMAXINFO* mmi = (MINMAXINFO*)lParam;
		if (Photino->_minWidth > 0)
			mmi->ptMinTrackSize.x = WindowPixels(Photino->_minWidth, dpi);
		if (Photino->_minHeight > 0)
			mmi->ptMinTrackSize.y = WindowPixels(Photino->_minHeight, dpi);
		if (Photino->_maxWidth < INT_MAX)
			mmi->ptMaxTrackSize.x = WindowPixels(Photino->_maxWidth, dpi);
		if (Photino->_maxHeight < INT_MAX)
			mmi->ptMaxTrackSize.y = WindowPixels(Photino->_maxHeight, dpi);
		return 0;
	}
	case WM_SIZE:
	{
		Photino* Photino = FindWindowOwner(hwnd);
		if (Photino)
		{
			Photino->RefitContent();
			if (FindWindowOwner(hwnd) != Photino) return 0;
			int width, height;
			Photino->GetSize(&width, &height);
			Photino->InvokeResize(width, height);
			if (FindWindowOwner(hwnd) != Photino) return 0;

			if (LOWORD(wParam) == SIZE_MAXIMIZED) {
				Photino->InvokeMaximized();
			}
			else if (LOWORD(wParam) == SIZE_RESTORED) {
				Photino->InvokeRestored();
			}
			else if (LOWORD(wParam) == SIZE_MINIMIZED) {
				Photino->InvokeMinimized();
			}
		}
		return 0;
	}
	case WM_MOVE:
	{
		Photino* Photino = FindWindowOwner(hwnd);
		if (Photino)
		{
			//Photino->NotifyWebView2WindowMove();
			//Photino->RefitContent();

			int x, y;
			Photino->GetPosition(&x, &y);
			Photino->InvokeMove(x, y);
		}
		return 0;
	}
	}

	return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

void Photino::CloseWebView()
{
	auto environment = std::move(_webviewEnvironment);
	auto controller = std::move(_webviewController);
	auto webview = std::move(_webviewWindow);
	if (webview) webview->Stop();
	if (controller) controller->Close();
}



void Photino::Center()
{
	int screenDpi = GetDpiForWindow(_hWnd);
	int screenHeight = GetSystemMetricsForDpi(SM_CYSCREEN, screenDpi);
	int screenWidth = GetSystemMetricsForDpi(SM_CXSCREEN, screenDpi);

	RECT windowRect = {};
	GetWindowRect(_hWnd, &windowRect);
	int windowHeight = windowRect.bottom - windowRect.top;
	int windowWidth = windowRect.right - windowRect.left;

	int left = (screenWidth / 2) - (windowWidth / 2);
	int top = (screenHeight / 2) - (windowHeight / 2);

	//wchar_t msg[500];
	//swprintf(msg, 500, L"Screen DPI: %i  Screen Height: %i  ScreenWidth: %i  Window Height: %i  Window Width: %i  Left: %d  Top: %d", screenDpi, screenHeight, screenWidth, windowHeight, windowWidth, left, top);
	//MessageBox(nullptr, msg, L"", MB_OK);

	SetPosition(left, top);
}

void Photino::Focus()
{
	const HWND window = _hWnd;
	if (!window || !IsWindow(window)) return;

	if (IsIconic(window))
		ShowWindow(window, SW_RESTORE);
	else if (!IsWindowVisible(window))
		ShowWindow(window, SW_SHOW);

	// Windows may deny foreground activation. WM_ACTIVATE focuses the webview on success.
	if (GetForegroundWindow() == window)
		FocusWebView2();
	else
		SetForegroundWindow(window);
}

extern "C" __declspec(dllexport) void Photino_ShowStartupWarning(AutoString title, AutoString message)
{
	const auto caption = Photino::ToUTF16String(title);
	const auto text = Photino::ToUTF16String(message);
	MessageBoxW(nullptr, text.c_str(), caption.c_str(), MB_OK | MB_ICONWARNING);
}

void Photino::Close()
{
	PostMessage(_hWnd, WM_CLOSE, NULL, NULL);
}


void Photino::GetTransparentEnabled(bool* enabled)
{
	*enabled = _transparentEnabled;
}

void Photino::GetContextMenuEnabled(bool* enabled)
{
	*enabled = _contextMenuEnabled;
}

void Photino::GetZoomEnabled(bool* enabled)
{
	*enabled = _zoomEnabled;
}

void Photino::GetDevToolsEnabled(bool* enabled)
{
	*enabled = _devToolsEnabled;
}

void Photino::GetFullScreen(bool* fullScreen)
{
	LONG lStyles = GetWindowLong(_hWnd, GWL_STYLE);
	if (lStyles & WS_POPUP) *fullScreen = true;
	else *fullScreen = false;
}

void Photino::GetGrantBrowserPermissions(bool* grant)
{
	*grant = _grantBrowserPermissions;
}

AutoString Photino::GetUserAgent()
{
	return _userAgent.empty() ? nullptr : const_cast<wchar_t*>(_userAgent.c_str());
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

void Photino::GetNotificationsEnabled(bool* enabled)
{
	*enabled = this->_notificationsEnabled;
}

AutoString Photino::GetIconFileName()
{
	return _iconFileName.empty() ? nullptr : const_cast<wchar_t*>(_iconFileName.c_str());
}

void Photino::GetMaximized(bool* isMaximized)
{
	LONG lStyles = GetWindowLong(_hWnd, GWL_STYLE);
	*isMaximized = (lStyles & WS_MAXIMIZE) != 0;
}

void Photino::GetMinimized(bool* isMinimized)
{
	LONG lStyles = GetWindowLong(_hWnd, GWL_STYLE);
	*isMinimized = (lStyles & WS_MINIMIZE) != 0;
}

void Photino::GetPosition(int* x, int* y)
{
	RECT rect = {};
	GetWindowRect(_hWnd, &rect);
	if (x) *x = rect.left;
	if (y) *y = rect.top;
}

void Photino::GetResizable(bool* resizable)
{
	LONG lStyles = GetWindowLong(_hWnd, GWL_STYLE);
	*resizable = (lStyles & WS_THICKFRAME) != 0;
}

unsigned int Photino::GetScreenDpi()
{
	return GetDpiForWindow(_hWnd);
}

void Photino::GetSize(int* width, int* height)
{
	RECT rect = {};
	GetWindowRect(_hWnd, &rect);
	const UINT dpi = GetDpiForWindow(_hWnd);
	if (width) *width = MulDiv(rect.right - rect.left, USER_DEFAULT_SCREEN_DPI, dpi);
	if (height) *height = MulDiv(rect.bottom - rect.top, USER_DEFAULT_SCREEN_DPI, dpi);
}

AutoString Photino::GetTitle()
{
	//int titleLength = GetWindowTextLength(_hWnd) + 1;
	//wchar_t* title = new wchar_t[titleLength];
	//GetWindowText(_hWnd, title, titleLength);
	//MessageBox(nullptr, title, L"", MB_OK);
	return const_cast<wchar_t*>(_windowTitle.c_str());
}

void Photino::GetTopmost(bool* topmost)
{
	LONG lStyles = GetWindowLong(_hWnd, GWL_EXSTYLE);
	if (lStyles & WS_EX_TOPMOST) *topmost = true;
	else *topmost = false;
}

void Photino::GetZoom(int* zoom)
{
	if (!_webviewController) { *zoom = _zoom; return; }
	double rawValue = _zoom / 100.0;
	_webviewController->get_ZoomFactor(&rawValue);
	rawValue = (rawValue * 100.0) + 0.5;		//account for rounding issues
	*zoom = (int)rawValue;
}



void Photino::NavigateToString(AutoString content)
{
	_startString = ToUTF16String(content);
	_startUrl.clear();
	if (_webviewWindow) _webviewWindow->NavigateToString(_startString.c_str());
}

void Photino::NavigateToUrl(AutoString url)
{
	_startUrl = ToUTF16String(url);
	_startString.clear();
	if (_webviewWindow) _webviewWindow->Navigate(_startUrl.c_str());
}

void Photino::Restore()
{
	ShowWindow(_hWnd, SW_RESTORE);
}

void Photino::SendWebMessage(AutoString message)
{
	if (_webviewWindow) _webviewWindow->PostWebMessageAsString(ToUTF16String(message).c_str());
}


uint32_t Photino::QueryCapabilities(Photino* window)
{
    using namespace PhotinoFeatures;
    auto flags = Common | Profiles | NativeScrolling | WebObjects;
    BOOL composed = FALSE;
    if (SUCCEEDED(DwmIsCompositionEnabled(&composed)) && composed &&
        (!window || (window->_webviewController && window->_webviewController.try_query<ICoreWebView2Controller2>())))
        flags |= RuntimeTransparency;

    if (!window) return flags | AutoFill;
    if (!window->_webviewWindow) return flags;
    auto view = window->_webviewWindow.try_query<ICoreWebView2_15>();
    wil::com_ptr<ICoreWebView2Profile> profile;
    if (view && SUCCEEDED(view->get_Profile(&profile)) && profile && profile.try_query<ICoreWebView2Profile2>())
        flags |= AutoFill;
    return flags;
}

void Photino::SetTransparentEnabled(bool enabled)
{
	if (!_webviewController) {
		// WindowCreated can run before the asynchronous WebView2 setup completes.
		_transparentEnabled = enabled;
		return;
	}
	auto controller = _webviewController.try_query<ICoreWebView2Controller2>();
	if (!controller || !_hWnd) return;
	COREWEBVIEW2_COLOR original{};
	if (FAILED(controller->get_DefaultBackgroundColor(&original))) return;
	if (enabled && original.A == 255) _opaqueWebViewColor = original;
	auto color = enabled ? COREWEBVIEW2_COLOR{} : _opaqueWebViewColor;
	if (FAILED(controller->put_DefaultBackgroundColor(color))) return;

	DWM_BLURBEHIND blur{};
	blur.dwFlags = DWM_BB_ENABLE;
	blur.fEnable = enabled;
	if (enabled) {
		blur.dwFlags |= DWM_BB_BLURREGION;
		blur.hRgnBlur = CreateRectRgn(0, 0, -1, -1);
		if (!blur.hRgnBlur) {
			controller->put_DefaultBackgroundColor(original);
			return;
		}
	}
	auto hr = DwmEnableBlurBehindWindow(_hWnd, &blur);
	if (blur.hRgnBlur) DeleteObject(blur.hRgnBlur);
	if (FAILED(hr)) {
		controller->put_DefaultBackgroundColor(original);
		return;
	}
	_transparentEnabled = enabled;
	RedrawWindow(_hWnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void Photino::SetContextMenuEnabled(bool enabled)
{
	_contextMenuEnabled = enabled;
	wil::com_ptr<ICoreWebView2Settings> settings;
	// WebView2 applies changes to these settings on the next top-level navigation.
	if (_webviewWindow && SUCCEEDED(_webviewWindow->get_Settings(&settings)) &&
		SUCCEEDED(settings->put_AreDefaultContextMenusEnabled(enabled)))
		_webviewWindow->Reload();
}

static HRESULT ApplyZoomControls(const wil::com_ptr<ICoreWebView2Settings>& settings, bool enabled)
{
	RETURN_IF_FAILED(settings->put_IsZoomControlEnabled(enabled));
	auto gestures = settings.try_query<ICoreWebView2Settings5>();
	return gestures ? gestures->put_IsPinchZoomEnabled(enabled) : S_OK;
}

void Photino::SetZoomEnabled(bool enabled)
{
	_zoomEnabled = enabled;
	wil::com_ptr<ICoreWebView2Settings> settings;
	if (!_webviewWindow || FAILED(_webviewWindow->get_Settings(&settings))) return;
	ApplyZoomControls(settings, enabled);
	// WebView2 applies these controls on the next navigation.
	_webviewWindow->Reload();
}

void Photino::SetDevToolsEnabled(bool enabled)
{
	_devToolsEnabled = enabled;
	wil::com_ptr<ICoreWebView2Settings> settings;
	if (_webviewWindow && SUCCEEDED(_webviewWindow->get_Settings(&settings)) &&
		SUCCEEDED(settings->put_AreDevToolsEnabled(enabled)))
		_webviewWindow->Reload();
}

void Photino::SetFullScreen(bool fullScreen)
{
	_fullScreen = fullScreen;
	LONG_PTR style = GetWindowLongPtr(_hWnd, GWL_STYLE);
	if (fullScreen)
	{
		style |= WS_POPUP;
		style &= (~WS_OVERLAPPEDWINDOW);
	}
	else
	{
		style |= WS_OVERLAPPEDWINDOW;
		style &= (~WS_POPUP);
	}
	SetWindowLongPtr(_hWnd, GWL_STYLE, style);
	if (fullScreen)
	{
		MONITORINFO info = { sizeof(info) };
		if (GetMonitorInfoW(MonitorFromWindow(_hWnd, MONITOR_DEFAULTTONEAREST), &info))
		{
			const RECT& rc = info.rcMonitor;
			SetWindowPos(_hWnd, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
				SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		}
	}
}

void Photino::SetIconFile(AutoString filename)
{
	auto path = ToUTF16String(filename);
	// WM_SETICON does not transfer ownership. Never free the window class icons.
	auto load = [&](int size) {
		return wil::unique_hicon(static_cast<HICON>(LoadImageW(nullptr, path.c_str(),
			IMAGE_ICON, size, size, LR_LOADFROMFILE | LR_LOADTRANSPARENT)));
	};
	auto smallIcon = load(16);
	auto large = load(32);
	if (!smallIcon || !large || !_hWnd) return;

	SendMessageW(_hWnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon.get()));
	SendMessageW(_hWnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large.get()));
	_smallIcon = std::move(smallIcon);
	_largeIcon = std::move(large);
	_iconFileName = std::move(path);
}

void Photino::SetMinimized(bool minimized)
{
	if (minimized)
		ShowWindow(_hWnd, SW_MINIMIZE);
	else
		ShowWindow(_hWnd, SW_NORMAL);
}

static void ApplySizeLimits(HWND hwnd, int minWidth, int minHeight, int maxWidth, int maxHeight)
{
	RECT bounds;
	const UINT dpi = GetDpiForWindow(hwnd);
	if (!dpi || !GetWindowRect(hwnd, &bounds)) return;
	const int width = bounds.right - bounds.left;
	const int height = bounds.bottom - bounds.top;
	const int w = PhotinoDpi::LimitPixels(width, minWidth, maxWidth, dpi);
	const int h = PhotinoDpi::LimitPixels(height, minHeight, maxHeight, dpi);
	if (w != width || h != height)
		SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
}

void Photino::SetMinSize(int width, int height)
{
	_minWidth = width;
	_minHeight = height;

	ApplySizeLimits(_hWnd, width, height, INT_MAX, INT_MAX);
}

void Photino::SetMaximized(bool maximized)
{
	if (maximized)
		ShowWindow(_hWnd, SW_MAXIMIZE);
	else
		ShowWindow(_hWnd, SW_NORMAL);
}

void Photino::SetMaxSize(int width, int height)
{
	_maxWidth = width;
	_maxHeight = height;

	ApplySizeLimits(_hWnd, 0, 0, width, height);
}

void Photino::SetPosition(int x, int y)
{
	SetWindowPos(_hWnd, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

void Photino::SetResizable(bool resizable)
{
	LONG_PTR style = GetWindowLongPtr(_hWnd, GWL_STYLE);
	if (resizable) style |= WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
	else style &= (~WS_THICKFRAME) & (~WS_MINIMIZEBOX) & (~WS_MAXIMIZEBOX);
	SetWindowLongPtr(_hWnd, GWL_STYLE, style);
}

void Photino::SetSize(int width, int height)
{
	const UINT dpi = GetDpiForWindow(_hWnd);
	SetWindowPos(_hWnd, HWND_TOP, 0, 0, WindowPixels(width, dpi), WindowPixels(height, dpi), SWP_NOMOVE | SWP_NOZORDER);
}

void Photino::SetTitle(AutoString title)
{
	_windowTitle = ToUTF16String(title);
	SetWindowText(_hWnd, _windowTitle.c_str());
	if (_notificationsEnabled)
	{
		WinToast::instance()->setAppName(_windowTitle);
		if (_notificationRegistrationId.empty())
			WinToast::instance()->setAppUserModelId(_windowTitle);
	}
}

void Photino::SetTopmost(bool topmost)
{
	SetWindowPos(_hWnd, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

void Photino::SetZoom(int zoom)
{
	_zoom = zoom;
	if (!_webviewController) return;
	double newZoom = zoom / 100.0;
	HRESULT r = _webviewController->put_ZoomFactor(newZoom);
	//wchar_t msg[50];
	//swprintf(msg, 50, L"newZoom: %f", newZoom);
	//MessageBox(nullptr, msg, L"Setter", MB_OK);
}



void Photino::ShowNotification(AutoString title, AutoString body)
{
	if (_notificationsEnabled && WinToast::isCompatible())
	{
		WinToastTemplate toast = WinToastTemplate(WinToastTemplate::ImageAndText02);
		toast.setTextField(ToUTF16String(title), WinToastTemplate::FirstLine);
		toast.setTextField(ToUTF16String(body), WinToastTemplate::SecondLine);
		if (!_iconFileName.empty())
			toast.setImagePath(this->_iconFileName);
		WinToast::instance()->showToast(toast, new WinToastHandler(_hWnd, _alive));
	}
}

void Photino::WaitForExit()
{
	if (!_hWnd) return;
	messageLoopRootWindowHandle = _hWnd;

	// Run the message loop
	MSG msg = { };
	while (GetMessage(&msg, NULL, 0, 0) > 0)
	{
		TranslateMessage(&msg);
		DispatchMessage(&msg);
		if (windowDestroyed && afterWindowDestroyed) {
			windowDestroyed = false;
			afterWindowDestroyed();
		}
	}
	messageLoopRootWindowHandle = nullptr;
}






//Callbacks
BOOL MonitorEnum(HMONITOR monitor, HDC, LPRECT, LPARAM arg)
{
	auto callback = (GetAllMonitorsCallback)arg;
	UINT dpiX = 96, dpiY = 96;
	MONITORINFO info = {};
	info.cbSize = sizeof(MONITORINFO);
	GetMonitorInfo(monitor, &info);
	GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
	Monitor props = {};
	props.monitor.x = info.rcMonitor.left;
	props.monitor.y = info.rcMonitor.top;
	props.monitor.width = info.rcMonitor.right - info.rcMonitor.left;
	props.monitor.height = info.rcMonitor.bottom - info.rcMonitor.top;
	props.work.x = info.rcWork.left;
	props.work.y = info.rcWork.top;
	props.work.width = info.rcWork.right - info.rcWork.left;
	props.work.height = info.rcWork.bottom - info.rcWork.top;
	props.scale = dpiY / 96.0;
	return callback(&props) ? TRUE : FALSE;
}

void Photino::GetAllMonitors(GetAllMonitorsCallback callback)
{
	if (callback)
	{
		EnumDisplayMonitors(NULL, NULL, (MONITORENUMPROC) MonitorEnum, (LPARAM)callback);
	}
}

void Photino::Invoke(ACTION callback)
{
	DispatchToWindow(_hWnd, this, callback);
}





//private methods

std::wstring Photino::ToUTF16String(AutoString source)
{
	const char* utf8 = reinterpret_cast<const char*>(source);
	if (!utf8 || !*utf8)
		return {};
	int length = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
	if (!length)
		return {};
	std::wstring result(length, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &result[0], length);
	result.pop_back(); // Exclude the converted terminator.
	return result;
}

HRESULT Photino::ReceiveWebMessage(ICoreWebView2* webview, ICoreWebView2WebMessageReceivedEventArgs* args)
{
	auto alive = _alive;
	wil::unique_cotaskmem_string message;
	const bool isText = SUCCEEDED(args->TryGetWebMessageAsString(&message));
	wil::unique_cotaskmem_string source;
	std::string utf8;
	wil::unique_cotaskmem_string current;
	if (SUCCEEDED(args->get_Source(&source)) && source &&
		SUCCEEDED(webview->get_Source(&current)) && current && wcscmp(current.get(), source.get()) == 0) {
		int length = WideCharToMultiByte(CP_UTF8, 0, source.get(), -1, nullptr, 0, nullptr, nullptr);
		if (length > 0) {
			utf8.resize(length);
			WideCharToMultiByte(CP_UTF8, 0, source.get(), -1, &utf8[0], length, nullptr, nullptr);
		}
	}
	if (!*alive) return S_OK;
	if (!isText) return HandleWebObjectCall(webview, args, utf8.c_str());
	DeliverWebMessage(_webMessageReceivedCallback, message.get(), utf8.empty() ? nullptr : utf8.c_str());
	return S_OK;
}

HRESULT Photino::HandleWebObjectCall(ICoreWebView2* webview, ICoreWebView2WebMessageReceivedEventArgs* args, const char* source)
{
	auto alive = _alive;
	wil::unique_cotaskmem_string raw;
	RETURN_IF_FAILED(args->get_WebMessageAsJson(&raw));
	if (!*alive || !raw) return S_OK;
	// Reuse the UTF-8 JSON parser used by menus instead of instantiating a UTF-16 parser.
	const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw.get(), -1, nullptr, 0, nullptr, nullptr);
	if (!bytes) return S_OK;
	std::string utf8(bytes, '\0');
	if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, raw.get(), -1, &utf8[0], bytes, nullptr, nullptr)) return S_OK;
	auto call = nlohmann::json::parse(utf8.c_str(), nullptr, false);
	if (!call.is_object() || !call.contains("photinoRequest") ||
		!call["photinoRequest"].is_string() || !call.contains("body") ||
		!call["body"].is_string()) return S_OK;
	auto document = _documentId;
	auto result = CallWebObject(document && *source ? source : nullptr, call["body"].get_ref<const std::string&>().c_str());
	if (*alive && document && document == _documentId) {
		auto reply = nlohmann::json{{"photinoReply", call["photinoRequest"]}, {"body", result}}.dump();
		return webview->PostWebMessageAsJson(ToUTF16String(reinterpret_cast<AutoString>(&reply[0])).c_str());
	}
	return S_OK;
}

static HRESULT RegisterCustomSchemes(CoreWebView2EnvironmentOptions* options, const std::vector<std::wstring>& names)
{
	std::vector<ComPtr<ICoreWebView2CustomSchemeRegistration>> registrations;
	std::vector<ICoreWebView2CustomSchemeRegistration*> pointers;
	for (const auto& name : names)
	{
		// Built-in schemes can be intercepted but must not be registered as custom schemes.
		if (name == L"http" || name == L"https" || name == L"file" || name == L"data" ||
			name == L"about" || name == L"blob" || name == L"ws" || name == L"wss" || name == L"ftp")
			continue;

		auto registration = Make<CoreWebView2CustomSchemeRegistration>(name.c_str());
		RETURN_HR_IF_NULL(E_OUTOFMEMORY, registration.Get());
		RETURN_IF_FAILED(registration->put_HasAuthorityComponent(TRUE));
		pointers.push_back(registration.Get());
		registrations.push_back(registration);
	}

	if (pointers.empty()) return S_OK;
	return options->SetCustomSchemeRegistrations(static_cast<UINT32>(pointers.size()), pointers.data());
}

void Photino::AttachWebView()
{
	PCWSTR runtimePath = _webview2RuntimePath.empty() ? nullptr : _webview2RuntimePath.c_str();

	//TODO: Implement special startup strings.
	//https://peter.sh/experiments/chromium-command-line-switches/
	//https://learn.microsoft.com/en-us/dotnet/api/microsoft.web.webview2.core.corewebview2environmentoptions.additionalbrowserarguments?view=webview2-dotnet-1.0.1938.49&viewFallbackFrom=webview2-dotnet-1.0.1901.177view%3Dwebview2-1.0.1901.177
	//https://www.chromium.org/developers/how-tos/run-chromium-with-flags/
	//Add together all 7 special startup strings, plus the generic one passed by the user to make one big string. Try not to duplicate anything. Separate with spaces.
	
	std::wstring startupString = L"";
	if (!_userAgent.empty())
		startupString += L"--user-agent=\"" + std::wstring(_userAgent) + L"\" ";
	if (_mediaAutoplayEnabled) 
		startupString += L"--autoplay-policy=no-user-gesture-required ";
	if (_fileSystemAccessEnabled) 
		startupString += L"--allow-file-access-from-files ";
	if (!_webSecurityEnabled)
		startupString += L"--disable-web-security ";
	if (_javascriptClipboardAccessEnabled)
		startupString += L"--enable-javascript-clipboard-access ";
	if (_mediaStreamEnabled)
		startupString += L"--enable-usermedia-screen-capturing ";
	if (!_smoothScrollingEnabled)
		startupString += L"--disable-smooth-scrolling ";
	if (_ignoreCertificateErrorsEnabled)
		startupString += L"--ignore-certificate-errors ";
	if (!_browserControlInitParameters.empty())
		startupString += _browserControlInitParameters;	//e.g.--hide-scrollbars

	auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
	if (!options) { FailStartup(E_OUTOFMEMORY); return; }
	if (!startupString.empty()) {
		auto result = options->put_AdditionalBrowserArguments(startupString.c_str());
		if (FAILED(result)) { FailStartup(result); return; }
	}

	HRESULT schemeResult = RegisterCustomSchemes(options.Get(), _customSchemeNames);
	if (FAILED(schemeResult))
	{
		FailStartup(schemeResult);
		return;
	}

	HRESULT envResult = CreateCoreWebView2EnvironmentWithOptions(runtimePath, _temporaryFilesPath.empty() ? nullptr : _temporaryFilesPath.c_str(), options.Get(),
		Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
			[this, alive = _alive](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
				if (!*alive) return S_OK;
				if (FAILED(result)) { FailStartup(result); return result; }
				if (!env) { FailStartup(E_POINTER); return E_POINTER; }
				HRESULT envResult = env->QueryInterface(&_webviewEnvironment);
				if (FAILED(envResult)) { FailStartup(envResult); return envResult; }

				HRESULT createResult = env->CreateCoreWebView2Controller(_hWnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
					[this, alive](HRESULT result, ICoreWebView2Controller* controller) -> HRESULT {

						if (!*alive) return S_OK;
						if (FAILED(result)) { FailStartup(result); return result; }

						if (!controller) { FailStartup(E_POINTER); return E_POINTER; }
						HRESULT envResult = controller->QueryInterface(&_webviewController);
						if (FAILED(envResult)) { FailStartup(envResult); return envResult; }
						envResult = _webviewController->get_CoreWebView2(&_webviewWindow);
						if (FAILED(envResult)) { FailStartup(envResult); return envResult; }

						HRESULT configured;
						try { configured = ConfigureWebView(); }
						catch (const std::bad_alloc&) { configured = E_OUTOFMEMORY; }
						catch (...) { configured = E_FAIL; }
						if (FAILED(configured) && *alive) FailStartup(configured);
						return configured;
					}).Get());
				if (FAILED(createResult) && *alive) FailStartup(createResult);
				return createResult;
			}).Get());

	if (FAILED(envResult)) FailStartup(envResult);
}


extern "C" IMAGE_DOS_HEADER __ImageBase;

struct PromptState {
	PCWSTR message;
	PCWSTR initial;
	std::wstring result;
};

static INT_PTR CALLBACK PromptProc(HWND dlg, UINT msg, WPARAM command, LPARAM data)
{
	if (msg == WM_INITDIALOG) {
		auto state = reinterpret_cast<PromptState*>(data);
		SetWindowLongPtrW(dlg, DWLP_USER, data);
		SetDlgItemTextW(dlg, 1001, state->message);
		SetDlgItemTextW(dlg, 1002, state->initial);
		return TRUE;
	}
	if (msg != WM_COMMAND) return FALSE;
	if (LOWORD(command) == IDCANCEL) return EndDialog(dlg, IDCANCEL);
	if (LOWORD(command) != IDOK) return FALSE;
	auto state = reinterpret_cast<PromptState*>(GetWindowLongPtrW(dlg, DWLP_USER));
	if (!state) return FALSE;
	int size = GetWindowTextLengthW(GetDlgItem(dlg, 1002)) + 1;
	try {
		state->result.resize(size);
		state->result.resize(GetDlgItemTextW(dlg, 1002, &state->result[0], size));
	} catch (...) { return EndDialog(dlg, IDCANCEL); }
	return EndDialog(dlg, IDOK);
}

void Photino::DispatchScriptDialog()
{
	if (_pendingDialogs.empty()) return;
	auto pending = std::move(_pendingDialogs.front());
	_pendingDialogs.pop_front();
	auto complete = wil::scope_exit([&] { pending.deferral->Complete(); });
	auto& args = pending.args;
	COREWEBVIEW2_SCRIPT_DIALOG_KIND type;
	wil::unique_cotaskmem_string message, initial;
	if (FAILED(args->get_Kind(&type)) || FAILED(args->get_Message(&message))) return;
	auto alive = _alive;
	auto owner = _hWnd;
	PCWSTR text = message ? message.get() : L"";
	ScriptKind kind;
	switch (type) {
	case COREWEBVIEW2_SCRIPT_DIALOG_KIND_ALERT: kind = ScriptKind::Alert; break;
	case COREWEBVIEW2_SCRIPT_DIALOG_KIND_CONFIRM: kind = ScriptKind::Confirm; break;
	case COREWEBVIEW2_SCRIPT_DIALOG_KIND_PROMPT:
		kind = ScriptKind::Prompt;
		if (FAILED(args->get_DefaultText(&initial))) return;
		break;
	case COREWEBVIEW2_SCRIPT_DIALOG_KIND_BEFOREUNLOAD:
		if (MessageBoxW(owner, L"Leave this page? Changes may not be saved.", L"Confirm", MB_OKCANCEL) == IDOK && *alive)
			args->Accept();
		return;
	default: return;
	}
	ScriptReply reply;
	PCWSTR value = initial ? initial.get() : L"";
	bool handled = RequestInput(kind, text, value, reply);
	if (!*alive) return;
	if (handled) {
		if (kind != ScriptKind::Alert && reply.answer != ScriptAnswer::Accept) return;
		if (kind == ScriptKind::Prompt && FAILED(args->put_ResultText(reply.text ? reply.text : L""))) return;
	} else if (kind == ScriptKind::Prompt) {
		PromptState state{text, value, {}};
		if (DialogBoxParamW(reinterpret_cast<HINSTANCE>(&__ImageBase), MAKEINTRESOURCEW(183),
			owner, PromptProc, reinterpret_cast<LPARAM>(&state)) != IDOK || !*alive) return;
		if (FAILED(args->put_ResultText(state.result.c_str()))) return;
	} else {
		bool confirm = kind == ScriptKind::Confirm;
		if (MessageBoxW(owner, text, confirm ? L"Confirm" : L"Alert", confirm ? MB_OKCANCEL : MB_OK) != IDOK) return;
	}
	if (*alive) args->Accept();
}

HRESULT Photino::ConfigureScriptDialogs(bool enabled)
{
	wil::com_ptr<ICoreWebView2Settings> settings;
	RETURN_IF_FAILED(_webviewWindow->get_Settings(&settings));
	if (enabled && !_scriptHookInstalled) {
		EventRegistrationToken token{};
		// WebView2 forbids nested modal loops inside its event handlers.
		RETURN_IF_FAILED(_webviewWindow->add_ScriptDialogOpening(Callback<ICoreWebView2ScriptDialogOpeningEventHandler>(
			[this, alive = _alive](ICoreWebView2*, ICoreWebView2ScriptDialogOpeningEventArgs* args) -> HRESULT {
				if (!*alive) return S_OK;
				PendingScriptDialog pending;
				pending.args = args;
				RETURN_IF_FAILED(args->GetDeferral(&pending.deferral));
				try { _pendingDialogs.push_back(pending); }
				catch (...) { pending.deferral->Complete(); return E_OUTOFMEMORY; }
				if (!PostMessageW(_hWnd, WM_SCRIPT_DIALOG, 0, 0)) {
					_pendingDialogs.pop_back();
					pending.deferral->Complete();
					return E_FAIL;
				}
				return S_OK;
			}).Get(), &token));
		_scriptHookInstalled = true;
	}
	return settings->put_AreDefaultScriptDialogsEnabled(!enabled);
}

HRESULT Photino::ConfigureWebView()
{
	auto alive = _alive;
	RETURN_HR_IF_NULL(E_POINTER, _webviewWindow.get());
	wil::com_ptr<ICoreWebView2Settings> Settings;
	RETURN_IF_FAILED(_webviewWindow->get_Settings(&Settings));
	RETURN_HR_IF_NULL(E_POINTER, Settings.get());
	RETURN_IF_FAILED(Settings->put_AreHostObjectsAllowed(FALSE));
	RETURN_IF_FAILED(Settings->put_IsScriptEnabled(TRUE));
	if (_inputDialog) {
		RETURN_IF_FAILED(ConfigureScriptDialogs(true));
	} else {
		RETURN_IF_FAILED(Settings->put_AreDefaultScriptDialogsEnabled(TRUE));
	}
	RETURN_IF_FAILED(Settings->put_IsWebMessageEnabled(TRUE));
	RETURN_IF_FAILED(ApplyZoomControls(Settings, _zoomEnabled));
	RETURN_IF_FAILED(Settings->put_AreDefaultContextMenusEnabled(_contextMenuEnabled));
	RETURN_IF_FAILED(Settings->put_AreDevToolsEnabled(_devToolsEnabled));

	EventRegistrationToken navigationToken, contentToken;
	RETURN_IF_FAILED(_webviewWindow->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
		[this, alive](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
			if (*alive) _documentId = 0;
			return S_OK;
		}).Get(), &navigationToken));
	RETURN_IF_FAILED(_webviewWindow->add_ContentLoading(Callback<ICoreWebView2ContentLoadingEventHandler>(
		[this, alive](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs* args) -> HRESULT {
			return *alive ? args->get_NavigationId(&_documentId) : S_OK;
		}).Get(), &contentToken));

	EventRegistrationToken webMessageToken;
	RETURN_IF_FAILED(_webviewWindow->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
		[this, alive](ICoreWebView2* webview, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
			try {
				if (!*alive) return S_OK;
				return ReceiveWebMessage(webview, args);
			} catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
			catch (...) { return E_FAIL; }
		}).Get(), &webMessageToken));

	EventRegistrationToken webResourceRequestedToken;
	RETURN_IF_FAILED(_webviewWindow->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL));
	RETURN_IF_FAILED(_webviewWindow->add_WebResourceRequested(Callback<ICoreWebView2WebResourceRequestedEventHandler>(
		[this, alive](ICoreWebView2* sender, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT
		{
			if (!*alive) return S_OK;
			wil::com_ptr<ICoreWebView2WebResourceRequest> req;
			RETURN_IF_FAILED(args->get_Request(&req));

			wil::unique_cotaskmem_string uri;
			RETURN_IF_FAILED(req->get_Uri(&uri));
			std::wstring uriString = uri.get();
			size_t colonPos = uriString.find(L':', 0);
			if (colonPos != std::wstring::npos && colonPos > 0)
			{
				std::wstring scheme = uriString.substr(0, colonPos);
				auto it = std::find(_customSchemeNames.begin(), _customSchemeNames.end(), scheme);

				if (it != _customSchemeNames.end() && _customSchemeCallback != NULL)
				{
					int numBytes;
					wil::unique_cotaskmem_string contentType;
					wil::unique_cotaskmem dotNetResponse(_customSchemeCallback((AutoString)uriString.c_str(), &numBytes, &contentType));

					if (*alive && dotNetResponse != nullptr && contentType != nullptr)
					{
						std::wstring contentTypeWS = contentType.get();

						wil::com_ptr<IStream> dataStream;
						dataStream.attach(SHCreateMemStream((BYTE*)dotNetResponse.get(), numBytes));
						RETURN_HR_IF_NULL(E_OUTOFMEMORY, dataStream.get());
						wil::com_ptr<ICoreWebView2WebResourceResponse> response;
						RETURN_IF_FAILED(_webviewEnvironment->CreateWebResourceResponse(
							dataStream.get(), 200, L"OK", (L"Content-Type: " + contentTypeWS).c_str(),
							&response));
						return args->put_Response(response.get());
					}
				}
			}

			return S_OK;
		}
	).Get(), &webResourceRequestedToken));

	EventRegistrationToken permissionRequestedToken;
	RETURN_IF_FAILED(_webviewWindow->add_PermissionRequested(
		Callback<ICoreWebView2PermissionRequestedEventHandler>(
			[this, alive](ICoreWebView2* sender, ICoreWebView2PermissionRequestedEventArgs* args)	-> HRESULT {
				if (*alive && _grantBrowserPermissions)
					args->put_State(COREWEBVIEW2_PERMISSION_STATE_ALLOW);
				return S_OK;
			})
		.Get(),
				&permissionRequestedToken));

	if (_transparentEnabled) {
		_transparentEnabled = false;
		SetTransparentEnabled(true);
	}
	if (_zoom != 100) SetZoom(_zoom);
	RefitContent();
	FocusWebView2();

	// Defer navigation until WebView2 confirms the bridge is installed.
	return _webviewWindow->AddScriptToExecuteOnDocumentCreated(L"window.external = { sendMessage: function(message) { window.chrome.webview.postMessage(message); }, receiveMessage: function(callback) { window.chrome.webview.addEventListener(\'message\', function(e) { if (typeof e.data === 'string') callback(e.data); }); } };",
		Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
			[this, alive](HRESULT result, LPCWSTR) -> HRESULT {
				if (!*alive) return S_OK;
				if (SUCCEEDED(result))
					result = !_startUrl.empty() ? _webviewWindow->Navigate(_startUrl.c_str())
						: _webviewWindow->NavigateToString(_startString.c_str());
				if (FAILED(result) && *alive) FailStartup(result);
				return result;
			}).Get());
}

HRESULT Photino::EnsureWebViewIsInstalled()
{
	wil::unique_cotaskmem_string versionInfo;
	HRESULT ensureInstalledResult = GetAvailableCoreWebView2BrowserVersionString(nullptr, &versionInfo);

	if (ensureInstalledResult != S_OK)
		return InstallWebView2();

	return S_OK;
}

HRESULT Photino::InstallWebView2()
{
	const wchar_t* srcURL = L"https://go.microsoft.com/fwlink/p/?LinkId=2124703";
	const wchar_t* destFile = L"MicrosoftEdgeWebview2Setup.exe";

	if (S_OK == URLDownloadToFile(NULL, srcURL, destFile, 0, NULL))
	{
		wchar_t command[] = L"MicrosoftEdgeWebview2Setup.exe";	//add these switches? /silent /install

		STARTUPINFO si;
		PROCESS_INFORMATION pi;

		ZeroMemory(&si, sizeof(si));
		si.cb = sizeof(si);
		ZeroMemory(&pi, sizeof(pi));

		bool success = CreateProcess(
			NULL,		// No module name (use command line)
			command,	// Command line
			NULL,       // Process handle not inheritable
			NULL,       // Thread handle not inheritable
			FALSE,      // Set handle inheritance to FALSE
			0,          // No creation flags
			NULL,       // Use parent's environment block
			NULL,       // Use parent's starting directory
			&si,        // Pointer to STARTUPINFO structure
			&pi);		// Pointer to PROCESS_INFORMATION structure

		if (!success) return HRESULT_FROM_WIN32(GetLastError());

		wil::unique_handle process(pi.hProcess);
		wil::unique_handle thread(pi.hThread);
		return PhotinoInstaller::Wait(process.get());
	}

	return HRESULT_FROM_WIN32(ERROR_INSTALL_FAILURE);
}

void Photino::RefitContent()
{
	if (_webviewController)
	{
		RECT bounds;
		GetClientRect(_hWnd, &bounds);
		_webviewController->put_Bounds(bounds);
	}
}

void Photino::FocusWebView2()
{
	if (_webviewController)
	{
		_webviewController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
	}
}

void Photino::NotifyWebView2WindowMove()
{
	if (_webviewController)
	{
		//MessageBox(nullptr, L"NotifyWebView2WindowMove() was called!", L"", MB_OK);
		_webviewController->NotifyParentWindowPositionChanged();
	}
}

void Photino::ClearBrowserAutoFill()
{
    BeginClearBrowserAutoFill(nullptr);
}

HRESULT Photino::BeginClearBrowserAutoFill(AutoFillCompletion completion)
{
    if (!_webviewWindow) return E_PENDING;
    auto webview = _webviewWindow.try_query<ICoreWebView2_15>();
    if (!webview) return E_NOINTERFACE;

    wil::com_ptr<ICoreWebView2Profile> profile;
    RETURN_IF_FAILED(webview->get_Profile(&profile));
    RETURN_HR_IF_NULL(E_POINTER, profile.get());
    auto profile2 = profile.try_query<ICoreWebView2Profile2>();
    if (!profile2) return E_NOINTERFACE;

    auto kinds = static_cast<COREWEBVIEW2_BROWSING_DATA_KINDS>(
        COREWEBVIEW2_BROWSING_DATA_KINDS_GENERAL_AUTOFILL |
        COREWEBVIEW2_BROWSING_DATA_KINDS_PASSWORD_AUTOSAVE);
    auto handler = Callback<ICoreWebView2ClearBrowsingDataCompletedHandler>(
        [alive = _alive, completion](HRESULT result) -> HRESULT {
            if (*alive && completion) completion(result);
            return S_OK;
        });
    RETURN_HR_IF_NULL(E_OUTOFMEMORY, handler.Get());
    return profile2->ClearBrowsingData(kinds, handler.Get());
}

extern "C" __declspec(dllexport) HRESULT Photino_ClearBrowserAutoFill_win32_v1(Photino* instance, Photino::AutoFillCompletion completion)
{
    if (!instance || !completion) return E_INVALIDARG;
    return instance->BeginClearBrowserAutoFill(completion);
}

void Photino::SetWebView2RuntimePath(AutoString pathToWebView2)
{
	if (pathToWebView2 != NULL)
	{
		_webview2RuntimePath = ToUTF16String(pathToWebView2);
	}
}

void Photino::Show(bool isAlreadyShown)
{
	if (!isAlreadyShown)
		ShowWindow(_hWnd, SW_SHOWDEFAULT);	//causes maximized and minimized to not work

	UpdateWindow(_hWnd);

	// Strangely, it only works to create the webview2 *after* the window has been shown,
	// so defer it until here. This unfortunately means you can't call the Navigate methods
	// until the window is shown.
	if (!_webviewController)
	{
		auto result = _webview2RuntimePath.empty() ? EnsureWebViewIsInstalled() : S_OK;
		if (FAILED(result)) FailStartup(result);
		else AttachWebView();
	}
}

// Called on the WebView UI thread. WebView2 discards a pending post when its document navigates.
extern "C" __declspec(dllexport) uint64_t Photino_GetDocumentId_win32_v1(HWND hwnd)
{
	auto found = hwndToPhotino.find(hwnd);
	return found != hwndToPhotino.end() && found->second ? found->second->DocumentId() : 0;
}

extern "C" __declspec(dllexport) void Photino_SendDocumentMessage_win32_v1(HWND hwnd, uint64_t document, AutoString message)
{
	if (document && Photino_GetDocumentId_win32_v1(hwnd) == document)
		hwndToPhotino.at(hwnd)->SendWebMessage(message);
}

extern "C" __declspec(dllexport) int Photino_InvokeWindow_win32_v1(HWND hwnd, Photino* instance, ACTION callback)
{
	return DispatchToWindow(hwnd, instance, callback);
}

extern "C" __declspec(dllexport) void Photino_WaitForExit_win32_v1(Photino* root, ACTION cleanup)
{
	afterWindowDestroyed = cleanup;
	root->WaitForExit();
	afterWindowDestroyed = nullptr;
}
