#ifdef __APPLE__
#include "Photino.h"
#include "Photino.Dialog.h"
#include "Photino.Mac.AppDelegate.h"
#include "Photino.Mac.UiDelegate.h"
#include "Photino.Mac.WindowDelegate.h"
#include "Photino.Mac.UrlSchemeHandler.h"
#include "Photino.Mac.NSWindowBorderless.h"
#include "Photino.Mac.NavigationDelegate.h"
#include <vector>

#include "json.hpp"

using json = nlohmann::json;

using namespace std;

// AppKit has one main menu per application. Only replace items we installed.
using PhotinoMenuAction = void (*)(const char*);

@interface PhotinoCommandItem : NSMenuItem
{
@public
    PhotinoMenuAction handler;
}
- (void)invokeCommand:(id)sender;
@end

@implementation PhotinoCommandItem
- (void)invokeCommand:(id)sender
{
    if (handler && [self isEnabled])
        handler([[self representedObject] UTF8String]);
}
@end

static bool BuildPhotinoMenu(NSMenu* menu, NSArray* items, PhotinoMenuAction callback, bool root, NSUInteger depth)
{
    if (![items isKindOfClass:[NSArray class]] || depth > 32) return false;
    for (NSDictionary* definition in items)
    {
        if (![definition isKindOfClass:[NSDictionary class]]) return false;
        if ([definition[@"separator"] isEqual:@YES])
        {
            if (root) return false;
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }

        NSString* identifier = definition[@"id"];
        NSString* title = definition[@"title"];
        NSNumber* enabled = definition[@"enabled"];
        NSArray* children = definition[@"items"];
        if (![identifier isKindOfClass:[NSString class]] || ![identifier length] ||
            ![title isKindOfClass:[NSString class]] || ![title length] ||
            (enabled && ![enabled isKindOfClass:[NSNumber class]]) || (root && !children)) return false;

        PhotinoCommandItem* item = [[[PhotinoCommandItem alloc] initWithTitle:title action:NULL keyEquivalent:@""] autorelease];
        [item setRepresentedObject:identifier];
        if (children)
        {
            NSMenu* submenu = [[[NSMenu alloc] initWithTitle:title] autorelease];
            [submenu setAutoenablesItems:NO];
            if (!BuildPhotinoMenu(submenu, children, callback, false, depth + 1)) return false;
            [item setSubmenu:submenu];
        }
        else
        {
            if (!callback) return false;
            item->handler = callback;
            [item setTarget:item];
            [item setAction:@selector(invokeCommand:)];
        }
        [item setEnabled:!enabled || [enabled boolValue]];
        [menu addItem:item];
    }
    return true;
}

extern "C" int Photino_SetMenu_mac(const char* definition, PhotinoMenuAction callback)
{
    if (![NSThread isMainThread] || !definition) return 0;
    @autoreleasepool {
        NSMenu* main = [NSApp mainMenu];
        if (!main) return 0;
        NSData* data = [[NSString stringWithUTF8String:definition] dataUsingEncoding:NSUTF8StringEncoding];
        if (!data) return 0;
        NSArray* items = [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
        NSMenu* pending = [[[NSMenu alloc] initWithTitle:@""] autorelease];
        if (!BuildPhotinoMenu(pending, items, callback, true, 0)) return 0;

        for (NSMenuItem* item in [[[main itemArray] copy] autorelease])
            if ([item isKindOfClass:[PhotinoCommandItem class]]) [main removeItem:item];
        for (NSMenuItem* item in [[[pending itemArray] copy] autorelease])
        {
            [pending removeItem:item];
            [main addItem:item];
        }
        return 1;
    }
}

@interface PhotinoWebView : WKWebView
@property(nonatomic) BOOL photinoContextMenuEnabled;
@end

@implementation PhotinoWebView
- (void)willOpenMenu:(NSMenu *)menu withEvent:(NSEvent *)event
{
    [super willOpenMenu:menu withEvent:event];
    if (!self.photinoContextMenuEnabled)
        [menu removeAllItems];
}
@end

//Creates an instance of the 'application' under which, all windows will run
//Only called once!
void Photino::Register()
{
    // Registration also runs for child windows. Keep the application menu and its commands.
    static bool registered = false;
    if (registered) return;
    registered = true;
    [NSAutoreleasePool new];

    AppDelegate *appDelegate = [[[AppDelegate alloc] init] autorelease];

    NSApplication *application = [NSApplication sharedApplication];
    [application setDelegate: appDelegate];
    [application setActivationPolicy: NSApplicationActivationPolicyRegular];

    NSString *appName = [[NSProcessInfo processInfo] processName];
    
    NSMenu *mainMenu = [[NSMenu new] autorelease];

    NSMenuItem *mainMenuItem = [[NSMenuItem new] autorelease];
    [mainMenu addItem: mainMenuItem];

    NSMenu *mainSubMenu = [[NSMenu new] autorelease];
    [mainMenuItem setSubmenu: mainSubMenu];

    // Add SelectAll, Cut, Copy & Paste Menu items to new edit menu
    // NSMenuItem *editMenuItem = [[
    //     [NSMenuItem alloc]
    //     initWithTitle: @"Edit"
    //     action: nil
    //     keyEquivalent: @""
    // ] autorelease];
    // [mainMenu addItem: editMenuItem];

    // NSMenu *editSubMenu = [[NSMenu new] autorelease];
    // [editMenuItem setSubmenu: editSubMenu];

    NSMenuItem *selectMenuItem = [[
        [NSMenuItem alloc]
        initWithTitle: @"Select All"
        action: @selector(selectAll:)
        keyEquivalent: @"a"
    ] autorelease];

    // [editSubMenu addItem: selectMenuItem];
    [mainSubMenu addItem: selectMenuItem];

    NSMenuItem *cutMenuItem = [[
        [NSMenuItem alloc]
        initWithTitle: @"Cut"
        action: @selector(cut:)
        keyEquivalent: @"x"
    ] autorelease];

    // [editSubMenu addItem: cutMenuItem];
    [mainSubMenu addItem: cutMenuItem];

    NSMenuItem *copyMenuItem = [[
        [NSMenuItem alloc]
        initWithTitle: @"Copy"
        action: @selector(copy:)
        keyEquivalent: @"c"
    ] autorelease];

    // [editSubMenu addItem: copyMenuItem];
    [mainSubMenu addItem: copyMenuItem];

    NSMenuItem *pasteMenuItem = [[
        [NSMenuItem alloc]
        initWithTitle: @"Paste"
        action: @selector(paste:)
        keyEquivalent: @"v"
    ] autorelease];

    // [editSubMenu addItem: pasteMenuItem];
    [mainSubMenu addItem: pasteMenuItem];

    // Add Quit Menu Item
    NSMenuItem *quitMenuItem = [[
        [NSMenuItem alloc]
        initWithTitle: [@"Quit " stringByAppendingString: appName]
        action: @selector(terminate:)
        keyEquivalent: @"q"
    ] autorelease];

    [mainSubMenu addItem: quitMenuItem];

    [NSApp setMainMenu: mainMenu];
}

Photino::Photino(PhotinoInitParams* initParams)
{
	_windowTitle = initParams->Title ? initParams->Title : "";
	_startUrl = initParams->StartUrl ? initParams->StartUrl : "";
	_startString = initParams->StartString ? initParams->StartString : "";

    _ignoreCertificateErrorsEnabled = initParams->IgnoreCertificateErrorsEnabled;
	_contextMenuEnabled = initParams->ContextMenuEnabled;
	_zoomEnabled = true; // initParams->ZoomEnabled;
	// _zoom = initParams->Zoom;
	_devToolsEnabled = initParams->DevToolsEnabled;
    _fileSystemAccessEnabled = initParams->FileSystemAccessEnabled;
    _webSecurityEnabled = initParams->WebSecurityEnabled;
    _javascriptClipboardAccessEnabled = initParams->JavascriptClipboardAccessEnabled;
    _mediaStreamEnabled = initParams->MediaStreamEnabled;
    _grantBrowserPermissions = initParams->GrantBrowserPermissions;

	//these handlers are ALWAYS hooked up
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
    

	//copy strings from the fixed size array passed, but only if they have a value.
	for (int i = 0; i < 16; ++i)
	{
		if (initParams->CustomSchemeNames[i] != NULL)
			AddCustomSchemeName(initParams->CustomSchemeNames[i]);
	}

	_parent = initParams->ParentInstance;
    
    if (initParams->UseOsDefaultSize)
	{
		initParams->Width = 800; //CW_USEDEFAULT;
		initParams->Height = 600; //CW_USEDEFAULT;
	}
	else
	{
		if (initParams->Width <= 0) initParams->Width = 800; //CW_USEDEFAULT;
		if (initParams->Height <= 0) initParams->Height = 600; //CW_USEDEFAULT;
	}

	if (initParams->UseOsDefaultLocation)
	{
		initParams->Left = 0; //CW_USEDEFAULT;
		initParams->Top = 0; //CW_USEDEFAULT;
	}

    // Create Window
    NSRect frame = NSMakeRect(0, 0, 0, 0);

    _chromeless = initParams->Chromeless;
    if (initParams->Chromeless)
    {
        // For MouseMoved events, Photino.Mac.NSWindowBorderless.mm
        // https://stackoverflow.com/questions/2520127/getting-a-borderless-window-to-receive-mousemoved-events-cocoa-osx
        _window = [[NSWindowBorderless alloc]
            initWithContentRect: frame
            styleMask: NSWindowStyleMaskBorderless
                | NSWindowStyleMaskClosable
                | NSWindowStyleMaskResizable
                | NSWindowStyleMaskMiniaturizable
            backing: NSBackingStoreBuffered
            defer: true];
    }
    else
    {
        _window = [[NSWindow alloc]
            initWithContentRect: frame
            styleMask: NSWindowStyleMaskTitled
                | NSWindowStyleMaskClosable
                | NSWindowStyleMaskResizable
                | NSWindowStyleMaskMiniaturizable
            backing: NSBackingStoreBuffered
            defer: true];
    }

    // Set transparency (not yet implemented)
    _transparentEnabled = initParams->Transparent;

    // Set Window Delegate
    WindowDelegate *windowDelegate = [WindowDelegate new];
    windowDelegate->photino = this;

    _window.delegate = windowDelegate;
    _window.collectionBehavior |= NSWindowCollectionBehaviorFullScreenPrimary;
    
    // Set Window options
    [_window setTitle:[NSString stringWithUTF8String:_windowTitle.c_str()]];
    if (initParams->WindowIconFile != NULL && initParams->WindowIconFile[0] != '\0')
		Photino::SetIconFile(initParams->WindowIconFile);

	SetTopmost(initParams->Topmost);
    SetPosition(initParams->Left, initParams->Top);

    // It's important to set min/max size before setting size
    // SetSize is ensuring internally that the size is within min/max
    // but requires that min/max be set first.
    SetMinSize(initParams->MinWidth, initParams->MinHeight); // Defaults to 0,0
    SetMaxSize(initParams->MaxWidth, initParams->MaxHeight); // Defaults to 10000,10000
    SetSize(initParams->Width, initParams->Height);

	SetMinimized(initParams->Minimized);
	SetMaximized(initParams->Maximized);
    
	SetResizable(initParams->Resizable);

	if (initParams->CenterOnInitialize)
		Photino::Center();
  
    // Create WebView Configuration
    _webviewConfiguration = [[WKWebViewConfiguration alloc] init];

    // Add Custom URL Schemes to WebView Configuration
    for (auto & scheme : _customSchemeNames)
    {
        AddCustomScheme(scheme.data(), _customSchemeCallback);
    }

    // Create WebView
    AttachWebView();

    // Set initialized WebKit (Configuration) options
    SetUserAgent(initParams->UserAgent);
    SetZoom(initParams->Zoom);
    
    SetPreference(@"developerExtrasEnabled", initParams->DevToolsEnabled ? @YES : @NO);
    SetPreference(@"allowFileAccessFromFileURLs", initParams->FileSystemAccessEnabled ? @YES : @NO);
    SetPreference(@"webSecurityEnabled", initParams->WebSecurityEnabled ? @YES : @NO);
    SetPreference(@"javaScriptCanAccessClipboard", initParams->JavascriptClipboardAccessEnabled ? @YES : @NO);
    SetPreference(@"mediaStreamEnabled", initParams->MediaStreamEnabled ? @YES : @NO);

    SetPreference(@"mediaDevicesEnabled", @YES);
    SetPreference(@"mediaCaptureRequiresSecureConnection", @NO);

    if ([NSProcessInfo.processInfo isOperatingSystemAtLeastVersion: NSOperatingSystemVersion({13, 3, 0})])
    {
        SetPreference(@"notificationEventEnabled", @YES);
    }

    SetPreference(@"notificationsEnabled", @YES);
    SetPreference(@"screenCaptureEnabled", @YES);

    if (initParams->BrowserControlInitParameters != NULL)
    {
        // Set initialized WebKit (Configuration) options
        json wkPreferences = json::parse(initParams->BrowserControlInitParameters);

        // Iterate over wkPreferences json object and set preferences
        for (json::iterator it = wkPreferences.begin(); it != wkPreferences.end(); ++it)
        {
            json key = it.key();
            json value = it.value();
            
            NSString *preferenceKey = [NSString stringWithUTF8String: (char*)key.get<std::string>().c_str()];

            if (value.is_number_integer())
            {
                SetPreference(preferenceKey, [NSNumber numberWithInt: value]);
            }
            else if (value.is_number_float())
            {
                SetPreference(preferenceKey, [NSNumber numberWithDouble: value]);
            }
            else if (value.is_boolean())
            {
                SetPreference(preferenceKey, [NSNumber numberWithBool: value]);
            }
            else if (value.is_string())
            {
                NSString *preferenceValue = [NSString stringWithUTF8String: (char*)value.get<std::string>().c_str()];
                SetPreference(preferenceKey, preferenceValue);
            }
        }
    }

    _dialog = new PhotinoDialog();

    Show(false);
    SetFullScreen(initParams->FullScreen);
}

Photino::~Photino()
{
	delete _dialog;

    [_webviewConfiguration release];
    [_webview release];
    [_window performClose: _window];

}

void Photino::Center()
{
    [_window center];
    [_window makeKeyAndOrderFront: _window];

    //NSRect screen = [[_window screen] visibleFrame];
    //NSRect window = [_window frame];
    //CGFloat xPos = NSWidth(screen) / 2 + screen.origin.x - NSWidth(window) / 2;
    //CGFloat yPos = NSHeight(screen) / 2 + screen.origin.y - NSHeight(window) / 2;
    //[_window setFrame: NSMakeRect(xPos, yPos, NSWidth(window), NSHeight(window)) display:YES];
}

void Photino::ClearBrowserAutoFill()
{
    //TODO
}

void Photino::Focus()
{
    if (!_window || [[NSApp windows] indexOfObjectIdenticalTo:_window] == NSNotFound) return;
    if ([_window isMiniaturized]) [_window deminiaturize:nil];
    [_window makeKeyAndOrderFront:nil];
    [_window makeFirstResponder:_webview];
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140000
    if (@available(macOS 14.0, *))
        [NSApp activate];
    else
#endif
        [NSApp activateIgnoringOtherApps:YES];
}

extern "C" void Photino_ShowStartupWarning(const char* title, const char* message)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSAlert* alert = [[[NSAlert alloc] init] autorelease];
        [alert setAlertStyle:NSAlertStyleWarning];
        [alert setMessageText:[NSString stringWithUTF8String:title]];
        [alert setInformativeText:[NSString stringWithUTF8String:message]];
        [alert runModal];
    }
}

void Photino::Close()
{
    if (_chromeless)
    {
        // Can't use performClose because frame has no title area and close button
        if (!InvokeClose()) [_window close];
    }
    else
    {
        // Simulates user clicking the close button
    	[_window performClose: _window];
    }
}

void Photino::GetTransparentEnabled(bool* enabled)
{
    //! Not implemented (supported?) on macOS
    // *enabled = _transparentEnabled;
    *enabled = false;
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

void Photino::GetGrantBrowserPermissions(bool* enabled)
{
    *enabled = _grantBrowserPermissions;
}

AutoString Photino::GetUserAgent()
{
    return _userAgent.empty() ? nullptr : _userAgent.data();
}

//! Always enabled on macOS. This is always true.
void Photino::GetMediaAutoplayEnabled(bool* enabled)
{
    *enabled = true;
}

//! Not supported on macOS. This is always false.
void Photino::GetFileSystemAccessEnabled(bool* enabled)
{
    *enabled = _fileSystemAccessEnabled;
}

//! Not supported on macOS. This is always false.
void Photino::GetSmoothScrollingEnabled(bool* enabled)
{
    *enabled = false;
}

void Photino::GetWebSecurityEnabled(bool* enabled)
{
    *enabled = _webSecurityEnabled;
}

void Photino::GetJavascriptClipboardAccessEnabled(bool* enabled)
{
    *enabled = _javascriptClipboardAccessEnabled;
}

void Photino::GetMediaStreamEnabled(bool* enabled)
{
    *enabled = _mediaStreamEnabled;
}

void Photino::GetFullScreen(bool* fullScreen)
{
    *fullScreen = [(WindowDelegate *)_window.delegate fullScreenForWindow:_window];
}

void Photino::GetMaximized(bool* isMaximized)
{
    *isMaximized = NSEqualRects([_window frame], [[_window screen] visibleFrame]);
}

void Photino::GetMinimized(bool* isMinimized)
{
	*isMinimized = [_window isMiniaturized];
}

void Photino::GetPosition(int* x, int* y)
{
    NSRect frame = [_window frame];
    CGFloat primaryTop = NSMaxY([[[NSScreen screens] firstObject] frame]);
    *x = (int)round(NSMinX(frame));
    *y = (int)round(primaryTop - NSMaxY(frame));
}

void Photino::GetResizable(bool* resizable)
{
   *resizable = (([_window styleMask] & NSWindowStyleMaskResizable) == NSWindowStyleMaskResizable);
}

void Photino::GetIgnoreCertificateErrorsEnabled(bool* enabled)
{
	*enabled = this->_ignoreCertificateErrorsEnabled;
}

unsigned int Photino::GetScreenDpi()
{
    //not supported on macOS - _window's devices collection does have dpi
	return 72;  //https://stackoverflow.com/questions/2621439/hot-to-get-screen-dpi-linux-mac-programaticaly
}

void Photino::GetSize(int* width, int* height)
{
    NSSize size = [_window frame].size;
    if (width) *width = (int)roundf(size.width);
    if (height) *height = (int)roundf(size.height);
}

AutoString Photino::GetTitle()
{
    return _windowTitle.data();
}

void Photino::GetTopmost(bool* topmost)
{
    *topmost = ([_window level] & NSFloatingWindowLevel) == NSFloatingWindowLevel;
}

void Photino::GetZoom(int* zoom)
{
	CGFloat rawValue = [_webview magnification];
	rawValue = (rawValue * 100.0) + 0.5;
	*zoom = (int)rawValue;
}

void Photino::NavigateToString(AutoString content)
{
    [_webview loadHTMLString: [NSString stringWithUTF8String: content] baseURL: nil];
}

void Photino::NavigateToUrl(AutoString url)
{
    NSString* nsurlstring = [NSString stringWithUTF8String: url];
    NSURL *nsurl= [NSURL URLWithString: nsurlstring];
    NSURLRequest *nsrequest= [NSURLRequest requestWithURL: nsurl];
    [_webview loadRequest: nsrequest];
}

void Photino::Restore()
{
    bool minimized;
    bool maximized;
    GetMinimized(&minimized);
    GetMaximized(&maximized);
    if (minimized) SetMinimized(false);
    if (maximized) SetMaximized(false);
}

void Photino::SendWebMessage(AutoString message)
{
    // JSON-encode the message
    NSString* nsmessage = [NSString stringWithUTF8String: message];

    NSData* data = [
        NSJSONSerialization
        dataWithJSONObject: @[nsmessage]
        options: 0
        error: nil];

    NSString *nsmessageJson = [[
        [NSString alloc]
        initWithData: data
        encoding: NSUTF8StringEncoding] autorelease];

    // Remove curly braces?
    nsmessageJson = [
        [nsmessageJson substringToIndex: ([nsmessageJson length] - 1)]
        substringFromIndex: 1
    ];

    NSString *javaScriptToEval = [NSString stringWithFormat: @"__dispatchMessageCallback(%@)", nsmessageJson];

    [_webview evaluateJavaScript: javaScriptToEval completionHandler: nil];
}

void Photino::SetUserAgent(AutoString userAgent)
{
    _userAgent = userAgent ? userAgent : "";
    [_webview setCustomUserAgent: userAgent ? [NSString stringWithUTF8String:userAgent] : nil];
}

// Set preferences with a string key and a value of any type
void Photino::SetPreference(NSString *key, NSNumber *value)
{
    [_webviewConfiguration.preferences setValue: value forKey: key];
}
void Photino::SetPreference(NSString *key, NSString *value)
{
    [_webviewConfiguration.preferences setValue: value forKey: key];
}

// Fail to compile because NSUInteger and double are not "id _Nullable"?

// void Photino::SetPreference(NSString *key, NSUInteger value)
// {
//     [_webviewConfiguration.preferences setValue: value forKey: key];
// }
// void Photino::SetPreference(NSString *key, double value)
// {
//     [_webviewConfiguration.preferences setValue: value forKey: key];
// }

// Fail to compile because value types are not available with currently linked SDKs?

// void Photino::SetPreference(NSString *key, _WKEditableLinkBehavior value)
// {
//     [_webviewConfiguration.preferences setValue value forKey: key];
// }
// void Photino::SetPreference(NSString *key, _WKJavaScriptRuntimeFlags value)
// {
//     [_webviewConfiguration.preferences setValue value forKey: key];
// }
// void Photino::SetPreference(NSString *key, _WKPitchCorrectionAlgorithm value)
// {
//     [_webviewConfiguration.preferences setValue value forKey: key];
// }
// void Photino::SetPreference(NSString *key, _WKStorageBlockingPolicy value)
// {
//     [_webviewConfiguration.preferences setValue value forKey: key];
// }
// void Photino::SetPreference(NSString *key, _WKDebugOverlayRegions value)
// {
//     [_webviewConfiguration.preferences setValue value forKey: key];
// }

// // Get preference based on a string key
// id Photino::GetPreference(NSString *key)
// {
//     return [_webviewConfiguration.preferences valueForKey: key];
// }

void Photino::SetDevToolsEnabled(bool enabled)
{
    _devToolsEnabled = enabled;
    SetPreference(@"developerExtrasEnabled", enabled ? @YES : @NO);
}

void Photino::SetTransparentEnabled(bool enabled)
{
    //! Not implemented (supported?) on macOS
}

void Photino::SetContextMenuEnabled(bool enabled)
{
    _contextMenuEnabled = enabled;
    [(PhotinoWebView *)_webview setPhotinoContextMenuEnabled:enabled];
}

void Photino::SetZoomEnabled(bool enabled)
{
    //! Not implemented (supported?) on macOS
}

void Photino::SetIconFile(AutoString filename)
{
	NSString* path = [NSString stringWithUTF8String: filename];
    NSImage* icon = [[[NSImage alloc] initWithContentsOfFile: path] autorelease];
    if (icon != nil)
        [[_window standardWindowButton: NSWindowDocumentIconButton] setImage:icon];
}

void Photino::SetFullScreen(bool fullScreen)
{
    [(WindowDelegate *)_window.delegate setFullScreen:fullScreen forWindow:_window];
}

void Photino::SetMinimized(bool minimized)
{
    if (_window.isMiniaturized == minimized) return;

    if (minimized)
        [_window miniaturize: NULL];
    else
	    [_window deminiaturize: NULL];
}

void Photino::SetMaximized(bool maximized)
{
    // Maximize window by filling the screen with the window instead of setting it to fullscreen
    if (maximized)
    {
        NSRect window = [_window frame];
        if (NSEqualRects(window, [[_window screen] visibleFrame])) return;
        _preMaximizedWidth = window.size.width;
        _preMaximizedHeight = window.size.height;
        _preMaximizedXPosition = window.origin.x;
        _preMaximizedYPosition = window.origin.y;
        
        NSRect screen = [[_window screen] visibleFrame];
        CGFloat xPos = screen.origin.x;
        CGFloat yPos = screen.origin.y;
        CGFloat width = screen.size.width;
        CGFloat height = screen.size.height;
        [_window setFrame: NSMakeRect(xPos, yPos, width, height) display:YES];
    }
    else if (!maximized && _preMaximizedWidth > 0 && _preMaximizedHeight > 0)
    {
        // Restore window to its previous size
        [_window setFrame: NSMakeRect(_preMaximizedXPosition, _preMaximizedYPosition, _preMaximizedWidth, _preMaximizedHeight) display:YES];
    }
}

void Photino::SetPosition(int x, int y)
{
    CGFloat primaryTop = NSMaxY([[[NSScreen screens] firstObject] frame]);
    [_window setFrameTopLeftPoint:NSMakePoint(x, primaryTop - y)];
}

void Photino::SetResizable(bool resizable)
{
    if (resizable)
        _window.styleMask |= NSWindowStyleMaskResizable;
    else
        _window.styleMask &= ~NSWindowStyleMaskResizable;
}

void Photino::SetSize(int width, int height)
{
    // The macOS window server has a limit of 10,000 pixels for either dimension
    // See: https://developer.apple.com/documentation/appkit/nswindow/1419595-maxsize
    width = width > 10000 ? 10000 : width;
    height = height > 10000 ? 10000 : height;

    // Ensure that the size does not exceed any set min/max dimension:
    // This is done here because the window server will not enforce this
    // when the size is set programmatically compared to when the user
    // resizes the window manually.
    // This behavior is different from Windows and Linux where the OS
    // will enforce the min/max size regardless of how the size is set.
    if (width > _window.maxSize.width) width = _window.maxSize.width;
    if (height > _window.maxSize.height) height = _window.maxSize.height;
    if (width < _window.minSize.width) width = _window.minSize.width;
    if (height < _window.minSize.height) height = _window.minSize.height;

    NSRect frame = [_window frame];
    
    CGFloat fw = (CGFloat)width;
    CGFloat fh = (CGFloat)height;
    
    CGFloat oldHeight = frame.size.height;

    frame.size = CGSizeMake(fw, fh);
    
    // Reposition the window so that the bottom left corner stays in the same place
    frame.origin.y -= fh - oldHeight;
    
    [_window setFrame: frame display: true];
}

void Photino::SetMinSize(int width, int height)
{
    // The macOS window server has a limit of 10,000 pixels for either dimension
    // See: https://developer.apple.com/documentation/appkit/nswindow/1419595-maxsize
    width = width > 10000 ? 10000 : width;
    height = height > 10000 ? 10000 : height;

    NSSize minSize = NSMakeSize(width, height);
    [_window setMinSize: minSize];
}

void Photino::SetMaxSize(int width, int height)
{
    // The macOS window server has a limit of 10,000 pixels for either dimension
    // See: https://developer.apple.com/documentation/appkit/nswindow/1419595-maxsize
    width = width > 10000 ? 10000 : width;
    height = height > 10000 ? 10000 : height;

    NSSize maxSize = NSMakeSize(width, height);
    [_window setMaxSize: maxSize];
}

void Photino::SetTitle(AutoString title)
{
    _windowTitle = title ? title : "";
    [_window setTitle: [NSString stringWithUTF8String:_windowTitle.c_str()]];
}

void Photino::SetTopmost(bool topmost)
{
    if (topmost) [_window setLevel: NSFloatingWindowLevel];
    else [_window setLevel: NSNormalWindowLevel];
}

void Photino::SetZoom(int zoom)
{
    CGFloat newZoom = zoom / 100.0;
	[_webview setMagnification: newZoom];
}

void EnsureInvoke(dispatch_block_t block)
{
    if ([NSThread isMainThread])
        block();
    else
        dispatch_async(dispatch_get_main_queue(), block);
}

void Photino::ShowNotification(AutoString title, AutoString body)
{
    UNMutableNotificationContent *objNotificationContent = [[[UNMutableNotificationContent alloc] init] autorelease];
    objNotificationContent.title = [NSString stringWithUTF8String:title];
    objNotificationContent.body = [NSString stringWithUTF8String:body];
    objNotificationContent.sound = [UNNotificationSound defaultSound];
    UNTimeIntervalNotificationTrigger *trigger = [UNTimeIntervalNotificationTrigger triggerWithTimeInterval:0.3 repeats:NO];
    UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:@"three" content:objNotificationContent trigger:trigger];
    UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
    [center addNotificationRequest:request withCompletionHandler:^(NSError * _Nullable error) {}];
}

void Photino::WaitForExit()
{
    [NSApp run];
}

//Callbacks
void Photino::GetAllMonitors(GetAllMonitorsCallback callback)
{
    if (callback)
    {
        CGFloat primaryTop = NSMaxY([[[NSScreen screens] firstObject] frame]);
        for (NSScreen* screen in [NSScreen screens])
        {
            Monitor props = {};

            NSRect frame = [screen frame];
            props.monitor.x = (int)roundf(frame.origin.x);
            props.monitor.y = (int)round(primaryTop - NSMaxY(frame));
            props.monitor.width = (int)roundf(frame.size.width);
            props.monitor.height = (int)roundf(frame.size.height);

            NSRect vframe = [screen visibleFrame];
            props.work.x = (int)roundf(vframe.origin.x);
            props.work.y = (int)round(primaryTop - NSMaxY(vframe));
            props.work.width = (int)roundf(vframe.size.width);
            props.work.height = (int)roundf(vframe.size.height);

            // CGFloat scaleFactor = [screen backingScaleFactor];
            props.scale = [screen backingScaleFactor];

            if (!callback(&props)) break;
        }
    }
}

void Photino::Invoke(ACTION callback)
{
    if ([NSThread isMainThread]) { callback(); return; }
    dispatch_sync(dispatch_get_main_queue(), ^(void){
        callback();
    });
}

//private methods
void Photino::AddCustomScheme(AutoString scheme, WebResourceRequestedCallback requestHandler)
{
    // Note that this can only be done *before* the WKWebView is instantiated, so we only let this
    // get called from the options callback in the constructor
    UrlSchemeHandler* schemeHandler = [[[UrlSchemeHandler alloc] init] autorelease];
    schemeHandler->requestHandler = requestHandler;

    [_webviewConfiguration
        setURLSchemeHandler: schemeHandler
        forURLScheme: [NSString stringWithUTF8String: scheme]];
}

void Photino::AttachWebView()
{
    NSString *initScriptSource = @"window.__receiveMessageCallbacks = [];"
			"window.__dispatchMessageCallback = function(message) {"
			"	window.__receiveMessageCallbacks.forEach(function(callback) { callback(message); });"
			"};"
			"window.external = {"
			"	sendMessage: function(message) {"
			"		window.webkit.messageHandlers.photinointerop.postMessage(message);"
			"	},"
			"	receiveMessage: function(callback) {"
			"		window.__receiveMessageCallbacks.push(callback);"
			"	}"
			"};";

    WKUserScript *initScript = [
        [WKUserScript alloc]
        initWithSource: initScriptSource
        injectionTime: WKUserScriptInjectionTimeAtDocumentStart
        forMainFrameOnly: true];

    WKUserContentController *userContentController = [WKUserContentController new];
    [userContentController addUserScript:initScript];
    _webviewConfiguration.userContentController = userContentController;

    _webview = [
        [PhotinoWebView alloc]
        initWithFrame: _window.contentView.frame
        configuration: _webviewConfiguration];
    SetContextMenuEnabled(_contextMenuEnabled);

    [_webview setAutoresizingMask: NSViewWidthSizable | NSViewHeightSizable];
    [_window.contentView addSubview: _webview];
    [_window.contentView setAutoresizesSubviews: true];

    UiDelegate *uiDelegate = [[[UiDelegate alloc] init] autorelease];
    uiDelegate->photino = this;
    uiDelegate->window = _window;
    uiDelegate->webMessageReceivedCallback = _webMessageReceivedCallback;

    NavigationDelegate *navDelegate = [[[NavigationDelegate alloc] init] autorelease];
    navDelegate->photino = this;
    navDelegate->window = _window;

    [userContentController
        addScriptMessageHandler: uiDelegate
        name:@"photinointerop"];

    if (@available(macOS 11.0, *)) {
        [userContentController addScriptMessageHandlerWithReply:uiDelegate
            contentWorld:WKContentWorld.pageWorld name:@"photinoObjectCall"];
    }
    _webview.UIDelegate = uiDelegate;
    _webview.navigationDelegate = navDelegate;

    if (!_startUrl.empty())
        NavigateToUrl(_startUrl.data());
    else if (!_startString.empty())
        NavigateToString(_startString.data());
    else
    {    
        NSAlert *alert = [[[NSAlert alloc] init] autorelease];
        [alert setMessageText:@"Neither StartUrl nor StartString was specified"];
        [alert runModal];
    }
}

void Photino::Show(bool isAlreadyShown)
{
    if (_webview == nil)
        AttachWebView();

    [_window makeKeyAndOrderFront: _window];
    [_window orderFrontRegardless];
}
#endif
