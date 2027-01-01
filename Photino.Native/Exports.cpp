#include <cstdio>
#include <exception>
#include "Photino.Dialog.h"
#include "Photino.h"
#include <cstring>

#ifdef _WIN32
#define EXPORTED __declspec(dllexport)
#else
#define EXPORTED
#endif

#ifndef _WIN32
#include <condition_variable>
#include <mutex>
#include <thread>

namespace
{
    // Only numeric tickets cross the platform event queue. Cancelled tickets are
    // harmless even if a later window reuses the same native or managed address.
    std::mutex dispatchMutex;
    uintptr_t nextTicket = 0;
    struct WindowState {
        std::thread::id owner;
        ACTION cleanup = nullptr;
        bool closed = false;
    };
    struct PendingCall {
        uintptr_t window;
        ACTION callback;
        std::condition_variable signal;
        bool finished = false;
        bool executed = false;
    };
    std::map<uintptr_t, WindowState> windows;
    std::map<uintptr_t, PendingCall*> pending;

    void RunTicket(uintptr_t ticket)
    {
        std::unique_lock<std::mutex> lock(dispatchMutex);
        auto it = pending.find(ticket);
        if (it == pending.end()) return;
        auto call = it->second;
        pending.erase(it);
        lock.unlock();
        // Once claimed, the caller must wait until its delegate has returned.
        call->callback();
        lock.lock();
        call->finished = call->executed = true;
        call->signal.notify_one();
    }

    void FinishClose(uintptr_t token)
    {
        std::unique_lock<std::mutex> lock(dispatchMutex);
        auto it = windows.find(token);
        if (it == windows.end()) return;
        auto cleanup = it->second.cleanup;
        it->second.cleanup = nullptr;
        lock.unlock();
        if (cleanup) cleanup();
    }

    template<void (*Run)(uintptr_t)>
    void Post(uintptr_t ticket)
    {
#ifdef __APPLE__
        dispatch_async_f(dispatch_get_main_queue(), reinterpret_cast<void*>(ticket),
            [](void* data) { Run(reinterpret_cast<uintptr_t>(data)); });
#else
        g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer data) -> gboolean {
            Run(reinterpret_cast<uintptr_t>(data));
            return G_SOURCE_REMOVE;
        }, reinterpret_cast<void*>(ticket), nullptr);
#endif
    }
}

WindowDispatch::WindowDispatch()
{
    std::lock_guard<std::mutex> lock(dispatchMutex);
    token = ++nextTicket;
    windows.emplace(token, WindowState{std::this_thread::get_id()});
}

void WindowDispatch::Close()
{
    std::lock_guard<std::mutex> lock(dispatchMutex);
    auto& state = windows.at(token);
    if (state.closed) return;
    state.closed = true;
    for (auto it = pending.begin(); it != pending.end();) {
        auto call = it->second;
        if (call->window != token) { ++it; continue; }
        it = pending.erase(it);
        call->finished = true;
        call->signal.notify_one();
    }
    if (state.cleanup) Post<FinishClose>(token);
}

WindowDispatch::~WindowDispatch()
{
    Close();
    std::lock_guard<std::mutex> lock(dispatchMutex);
    windows.erase(token);
}

extern "C" uintptr_t Photino_BindWindow_unix_v1(Photino* instance, ACTION cleanup)
{
    std::lock_guard<std::mutex> lock(dispatchMutex);
    auto token = instance->dispatch.token;
    auto& state = windows.at(token);
    if (state.closed) return 0;
    state.cleanup = cleanup;
    return token;
}

extern "C" int Photino_WindowOpen_unix_v1(uintptr_t token)
{
    std::lock_guard<std::mutex> lock(dispatchMutex);
    auto it = windows.find(token);
    return it != windows.end() && !it->second.closed;
}

extern "C" int Photino_InvokeWindow_unix_v1(uintptr_t token, ACTION callback)
{
    std::unique_lock<std::mutex> lock(dispatchMutex);
    auto it = windows.find(token);
    if (!callback || it == windows.end() || it->second.closed) return 0;
    if (it->second.owner == std::this_thread::get_id()) {
        lock.unlock();
        callback();
        return 1;
    }

    PendingCall call{token, callback};
    auto ticket = ++nextTicket;
    pending.emplace(ticket, &call);
    Post<RunTicket>(ticket);
    call.signal.wait(lock, [&] { return call.finished; });
    return call.executed;
}

void Photino::Invoke(ACTION callback)
{
    Photino_InvokeWindow_unix_v1(dispatch.token, callback);
}
#endif

static thread_local const char* messageSource;

void DeliverWebMessage(WebMessageReceivedCallback callback, AutoString message, const char* source)
{
	struct RestoreSource {
		const char* previous;
		~RestoreSource() { messageSource = previous; }
	} restore{messageSource};
	messageSource = source;
	if (callback) callback(message);
}

std::string Photino::CallWebObject(const char* source, const char* request)
{
	if (!_webObjectCallback || !source || !request) return R"({"error":"Call unavailable"})";
	auto response = _webObjectCallback(source, request);
	if (!response) return R"({"error":"Call failed"})";
#ifdef _WIN32
	wil::unique_cotaskmem owner(response);
#else
	std::unique_ptr<char, decltype(&std::free)> owner(response, &std::free);
#endif
	return std::string(response);
}

static thread_local char startupError[512];

extern "C"
{
	EXPORTED const char* Photino_GetStartupError_v1()
	{
		return startupError[0] ? startupError : nullptr;
	}

	EXPORTED int Photino_SetInputDialogHandler_v1(Photino* instance, InputDialogCallback callback)
	{
		return instance && instance->SetInputDialogHandler(callback);
	}

	EXPORTED void Photino_SetWebObjectHandler_v1(Photino* instance, WebObjectCallback callback)
	{
		if (instance) instance->SetWebObjectHandler(callback);
	}

	EXPORTED const char* Photino_GetCurrentWebMessageSource_v1()
	{
		return messageSource;
	}

#ifdef _WIN32
	EXPORTED void Photino_register_win32(HINSTANCE hInstance)
	{
		Photino::Register(hInstance);
	}

	EXPORTED HRESULT Photino_GetStartupResult_win32_v1(Photino* instance)
	{
		return instance->StartupResult();
	}

	EXPORTED HWND Photino_getHwnd_win32(Photino* instance)
	{
		return instance->getHwnd();
	}

	EXPORTED void Photino_setWebView2RuntimePath_win32(Photino* instance, AutoString webView2RuntimePath)
	{
		Photino::SetWebView2RuntimePath(webView2RuntimePath);
	}

	EXPORTED void Photino_GetNotificationsEnabled(Photino* instance, bool* disabled)
	{
		instance->GetNotificationsEnabled(disabled);
	}
#elif __APPLE__
	EXPORTED void Photino_register_mac()
	{
		Photino::Register();
	}
#endif

	static Photino* CreatePhotinoWindow(PhotinoInitParams* initParams, const char* profileKey)
	{
		startupError[0] = '\0';
		if (!initParams || initParams->Size != sizeof(PhotinoInitParams))
			std::snprintf(startupError, sizeof startupError, "Photino initialization parameters have an incompatible size.");
		else if ((!initParams->StartUrl || !*initParams->StartUrl) && (!initParams->StartString || !*initParams->StartString))
			std::snprintf(startupError, sizeof startupError, "Specify a non-empty start URL or HTML document.");
		else try {
#ifndef _WIN32
			auto instance = new Photino(initParams, profileKey);
#else
			auto instance = new Photino(initParams);
			if (FAILED(instance->StartupResult())) {
				auto error = instance->StartupResult();
				delete instance;
				std::snprintf(startupError, sizeof startupError, "Window creation failed (HRESULT 0x%08lx).", static_cast<unsigned long>(error));
				SetLastError(static_cast<DWORD>(error));
				return nullptr;
			}
#endif
			return instance;
		} catch (const std::exception& ex) {
			std::snprintf(startupError, sizeof startupError, "%s", ex.what());
		} catch (...) {
			std::snprintf(startupError, sizeof startupError, "Unknown error while creating the native window.");
		}
#ifdef _WIN32
		SetLastError(static_cast<DWORD>(E_INVALIDARG));
#endif
		return nullptr;
	}

	EXPORTED Photino* Photino_ctor(PhotinoInitParams* initParams)
	{
		return CreatePhotinoWindow(initParams, nullptr);
	}

#ifndef _WIN32
	EXPORTED Photino* Photino_ctor_profile_v1(PhotinoInitParams* initParams, const char* profileKey)
	{
		if (!profileKey || std::strlen(profileKey) != 64 || std::strspn(profileKey, "0123456789ABCDEF") != 64) {
			std::snprintf(startupError, sizeof startupError, "Invalid browser profile key.");
			return nullptr;
		}
		return CreatePhotinoWindow(initParams, profileKey);
	}
#endif

	EXPORTED void Photino_dtor(Photino* instance)
	{
		delete instance;
	}

	EXPORTED void Photino_Center(Photino* instance)
	{
		instance->Center();
	}

	EXPORTED void Photino_ClearBrowserAutoFill(Photino* instance)
	{
		instance->ClearBrowserAutoFill();
	}

	EXPORTED void Photino_Focus(Photino* instance)
	{
		if (instance) instance->Focus();
	}

	EXPORTED void Photino_Close(Photino* instance)
	{
		instance->Close();
	}

	EXPORTED void Photino_GetTransparentEnabled(Photino* instance, bool* enabled)
	{
		instance->GetTransparentEnabled(enabled);
	}

	EXPORTED void Photino_GetContextMenuEnabled(Photino* instance, bool* enabled)
	{
		instance->GetContextMenuEnabled(enabled);
	}

    EXPORTED void Photino_GetZoomEnabled(Photino* instance, bool* enabled)
	{
	    instance->GetZoomEnabled(enabled);
	}

	EXPORTED void Photino_GetDevToolsEnabled(Photino* instance, bool* enabled)
	{
		instance->GetDevToolsEnabled(enabled);
	}

	EXPORTED void Photino_GetFullScreen(Photino* instance, bool* fullScreen)
	{
		instance->GetFullScreen(fullScreen);
	}

	EXPORTED void Photino_GetGrantBrowserPermissions(Photino* instance, bool* grant)
	{
		instance->GetGrantBrowserPermissions(grant);
	}

	EXPORTED AutoString Photino_GetUserAgent(Photino* instance)
	{
		return instance->GetUserAgent();
	}

	EXPORTED void Photino_GetMediaAutoplayEnabled(Photino* instance, bool* enabled)
	{
		instance->GetMediaAutoplayEnabled(enabled);
	}

	EXPORTED void Photino_GetFileSystemAccessEnabled(Photino* instance, bool* enabled)
	{
		instance->GetFileSystemAccessEnabled(enabled);
	}

	EXPORTED void Photino_GetWebSecurityEnabled(Photino* instance, bool* enabled)
	{
		instance->GetWebSecurityEnabled(enabled);
	}

	EXPORTED void Photino_GetJavascriptClipboardAccessEnabled(Photino* instance, bool* enabled)
	{
		instance->GetJavascriptClipboardAccessEnabled(enabled);
	}

	EXPORTED void Photino_GetMediaStreamEnabled(Photino* instance, bool* enabled)
	{
		instance->GetMediaStreamEnabled(enabled);
	}

	EXPORTED void Photino_GetSmoothScrollingEnabled(Photino* instance, bool* enabled)
	{
		instance->GetSmoothScrollingEnabled(enabled);
	}

	EXPORTED void Photino_GetMaximized(Photino* instance, bool* isMaximized)
	{
		instance->GetMaximized(isMaximized);
	}

	EXPORTED void Photino_GetMinimized(Photino* instance, bool* isMinimized)
	{
		instance->GetMinimized(isMinimized);
	}

    EXPORTED void Photino_GetIgnoreCertificateErrorsEnabled(Photino* instance, bool *disabled)
	{
		instance->GetIgnoreCertificateErrorsEnabled(disabled);
	}

	EXPORTED void Photino_GetPosition(Photino* instance, int* x, int* y)
	{
		instance->GetPosition(x, y);
	}

	EXPORTED void Photino_GetResizable(Photino* instance, bool* resizable)
	{
		instance->GetResizable(resizable);
	}

	// Null requests backend support before creation. A live window refines runtime-dependent features.
	EXPORTED uint32_t Photino_GetCapabilities_v1(Photino* instance)
	{
		return Photino::QueryCapabilities(instance);
	}

	EXPORTED void* Photino_NativeWindowHandle_v1(Photino* instance)
	{
		return instance ? instance->NativeWindowHandle() : nullptr;
	}

	EXPORTED double Photino_DisplayScaleFactor_v1(Photino* instance)
	{
		return instance ? instance->DisplayScaleFactor() : 0;
	}

	EXPORTED int Photino_SetTransparent_v1(Photino* instance, int enabled)
	{
		if (!instance) return 0;
		instance->SetTransparentEnabled(enabled != 0);
		bool actual = false;
		instance->GetTransparentEnabled(&actual);
		return actual == (enabled != 0);
	}

	EXPORTED unsigned int Photino_GetScreenDpi(Photino* instance)
	{
		return instance->GetScreenDpi();
	}

	EXPORTED void Photino_GetSize(Photino* instance, int* width, int* height)
	{
		instance->GetSize(width, height);
	}

	EXPORTED AutoString Photino_GetTitle(Photino* instance)
	{
		return instance->GetTitle();
	}

	EXPORTED void Photino_GetTopmost(Photino* instance, bool* topmost)
	{
		instance->GetTopmost(topmost);
	}

	EXPORTED void Photino_GetZoom(Photino* instance, int* zoom)
	{
		instance->GetZoom(zoom);
	}

	EXPORTED void Photino_NavigateToString(Photino* instance, AutoString content)
	{
		instance->NavigateToString(content);
	}

	EXPORTED void Photino_NavigateToUrl(Photino* instance, AutoString url)
	{
		instance->NavigateToUrl(url);
	}

	EXPORTED void Photino_Restore(Photino* instance)
	{
		instance->Restore();
	}

	EXPORTED void Photino_SendWebMessage(Photino* instance, AutoString message)
	{
		instance->SendWebMessage(message);
	}

	EXPORTED void Photino_SetTransparentEnabled(Photino* instance, bool enabled)
	{
		instance->SetTransparentEnabled(enabled);
	}

	EXPORTED void Photino_SetContextMenuEnabled(Photino* instance, bool enabled)
	{
		instance->SetContextMenuEnabled(enabled);
	}

    EXPORTED void Photino_SetZoomEnabled(Photino* instance, bool enabled)
	{
	    instance->SetZoomEnabled(enabled);
	}

	EXPORTED void Photino_SetDevToolsEnabled(Photino* instance, bool enabled)
	{
		instance->SetDevToolsEnabled(enabled);
	}

	EXPORTED void Photino_SetFullScreen(Photino* instance, bool fullScreen)
	{
		instance->SetFullScreen(fullScreen);
	}

	EXPORTED void Photino_SetIconFile(Photino* instance, AutoString filename)
	{
		instance->SetIconFile(filename);
	}

	EXPORTED void Photino_SetMaximized(Photino* instance, bool maximized)
	{
		instance->SetMaximized(maximized);
	}

	EXPORTED void Photino_SetMaxSize(Photino* instance, int width, int height)
	{
		instance->SetMaxSize(width, height);
	}

	EXPORTED void Photino_SetMinimized(Photino* instance, bool minimized)
	{
		instance->SetMinimized(minimized);
	}

	EXPORTED void Photino_SetMinSize(Photino* instance, int width, int height)
	{
		instance->SetMinSize(width, height);
	}

	EXPORTED void Photino_SetPosition(Photino* instance, int x, int y)
	{
		instance->SetPosition(x, y);
	}

	EXPORTED void Photino_SetResizable(Photino* instance, bool resizable)
	{
		instance->SetResizable(resizable);
	}

	EXPORTED void Photino_SetSize(Photino* instance, int width, int height)
	{
		instance->SetSize(width, height);
	}

	EXPORTED void Photino_SetTitle(Photino* instance, AutoString title)
	{
		instance->SetTitle(title);
	}

	EXPORTED void Photino_SetTopmost(Photino* instance, bool topmost)
	{
		instance->SetTopmost(topmost);
	}

	EXPORTED void Photino_SetZoom(Photino* instance, int zoom)
	{
		instance->SetZoom(zoom);
	}
	
	EXPORTED void Photino_ShowNotification(Photino* instance, AutoString title, AutoString body)
	{
		instance->ShowNotification(title, body);
	}

	EXPORTED void Photino_WaitForExit(Photino* instance)
	{
		instance->WaitForExit();
	}



	//Dialog
	// Release strings and arrays using the same allocator as the platform dialog.
	EXPORTED void Photino_FreeDialogString(AutoString value)
	{
#ifdef _WIN32
		delete[] value;
#elif __linux__
		g_free(value);
#else
		free(value);
#endif
	}

	EXPORTED void Photino_FreeDialogResults(AutoString* values, int count)
	{
		if (!values) return;
		for (int i = 0; i < count; ++i)
			Photino_FreeDialogString(values[i]);
#ifdef __APPLE__
		free(values);
#else
		delete[] values;
#endif
	}

	EXPORTED AutoString* Photino_ShowOpenFile(Photino* inst, AutoString title, AutoString defaultPath, bool multiSelect, AutoString* filters, int filterCount, int* resultCount) {
		*resultCount = 0;
		return inst->GetDialog()->ShowOpenFile(title, defaultPath, multiSelect, filters, filterCount, resultCount);
	}
	EXPORTED AutoString* Photino_ShowOpenFolder(Photino* inst, AutoString title, AutoString defaultPath, bool multiSelect, int* resultCount) {
		*resultCount = 0;
		return inst->GetDialog()->ShowOpenFolder(title, defaultPath, multiSelect, resultCount);
	}
	EXPORTED AutoString Photino_ShowSaveFile(Photino* inst, AutoString title, AutoString defaultPath, AutoString* filters, int filterCount, AutoString defaultFileName = NULL) {
		return inst->GetDialog()->ShowSaveFile(title, defaultPath, filters, filterCount, defaultFileName);
	}
	EXPORTED DialogResult Photino_ShowMessage(Photino* inst, AutoString title, AutoString text, DialogButtons buttons, DialogIcon icon) {
		return inst->GetDialog()->ShowMessage(title, text, buttons, icon);
	}



	//Callbacks
	EXPORTED void Photino_AddCustomSchemeName(Photino* instance, AutoString scheme)
	{
		instance->AddCustomSchemeName(scheme);
	}

	EXPORTED void Photino_GetAllMonitors(Photino* instance, GetAllMonitorsCallback callback)
	{
		instance->GetAllMonitors(callback);
	}

	EXPORTED void Photino_SetClosingCallback(Photino* instance, ClosingCallback callback)
	{
		instance->SetClosingCallback(callback);
	}

	EXPORTED void Photino_SetFocusInCallback(Photino* instance, FocusInCallback callback)
	{
		instance->SetFocusInCallback(callback);
	}

	EXPORTED void Photino_SetFocusOutCallback(Photino* instance, FocusOutCallback callback)
	{
		instance->SetFocusOutCallback(callback);
	}

	EXPORTED void Photino_SetMovedCallback(Photino* instance, MovedCallback callback)
	{
		instance->SetMovedCallback(callback);
	}

	EXPORTED void Photino_SetResizedCallback(Photino* instance, ResizedCallback callback)
	{
		instance->SetResizedCallback(callback);
	}

	EXPORTED void Photino_Invoke(Photino* instance, ACTION callback)
	{
		instance->Invoke(callback);
	}
}
