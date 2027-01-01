# Changelog

## Unreleased

## 5.0.0-alpha.6

*Alpha preview*

- Reduced native package size by shipping a single macOS architecture per NuGet runtime, sharing JSON parsing code, optimizing Windows release binaries for size, and stripping Linux release symbols. The universal macOS build remains available and targets macOS 14.

## 5.0.0-alpha.5

*Alpha preview*

- The universal macOS library targets macOS 14 again on both Intel and Apple silicon.

- On Linux, toggling transparency keeps the title bar in place so the menu and content no longer shift. Chromeless windows remain chromeless.

- On Linux, switching a transparent window back to opaque restores GTK background painting behind the menu and title bar.

- On Linux, draggable elements inside open shadow roots now receive the same fallback as other elements when the app supplies no drag data (#152).

- On Windows, moving between displays with different scale factors now preserves logical window sizes more accurately. Updating size limits also corrects one-pixel violations without rounding the other dimension (#153).

- On macOS, a queued fullscreen reversal no longer interrupts a newer system transition. Fullscreen windows also report `Maximized` as false when the Dock and menu bar are hidden (#182).

- Linux now guards against recursive window event delivery and nested waits on the same window. Invalid WebKit setting strings containing embedded nulls are rejected at startup. Software rendering remains opt-in with `{"hardware-acceleration-policy":"never"}` (#141).

- Windows now releases completed toast notifications and their activation data, and prevents late callbacks during WebView2 shutdown. The message stress test checks host memory and handle growth (#171).

## 5.0.0-alpha.4

*Alpha preview*

- Photino.Test now lets you compare browser dialogs with C# responses and see the values returned to JavaScript.
- Added opt-in JavaScript alert, confirm and prompt callbacks on Windows, Linux and macOS through a versioned export (#180). Existing windows keep their default dialogs.
- Fixed unwanted title bars on chromeless Linux windows with Wayland compositors that prefer server decorations. Turning transparency off now keeps chromeless windows frameless (#183).
- Fixed a Windows crash when system settings change and one or both optional dark mode functions are unavailable (#162).
- Photino.Test disables unavailable transparency, menu, notification and autofill buttons with explanatory tooltips. Take Picture becomes available when the camera is ready.
- Added a versioned desktop capability query for startup and live windows. Photino.Test now shows supported features and checks availability before toggling transparency or clearing browser autofill.
- Added this changelog to Solution Items in Visual Studio.
- Added opt-in persistent WebKit profiles using separate Linux data and cache directories and macOS 14+ named website data stores. The original constructor and default stores remain available.
- Disabling smooth scrolling on macOS now applies a CSS scroll behavior override without changing system preferences or native trackpad momentum.

- Added native window and display scale access on all desktop platforms, runtime Windows and macOS transparency, and an optional application-wide Dock icon on macOS. Existing window icon behavior is unchanged.

- Linux and macOS honor user zoom settings at startup and at runtime. Programmatic zoom remains available.
- macOS can require a user gesture for media playback. Linux and macOS honor disabled native notifications.

- Linux windows that ignore certificate errors now use a separate WebKit context so other windows keep their certificate policy.
- Windows reports WebView2 autofill clearing results through a new optional native entry point. The existing entry point remains available.

- Windows file and folder selections now return no paths if any selected path cannot be retrieved. Linux parses file filters without changing the caller’s strings.
- Added regression coverage for partial dialog results, late scheme registration and Windows child startup errors.

- Expanded desktop smoke tests for managed startup diagnostics, scheme registration during creation, owner-thread message delivery and closed-window settings.

- Window shutdown cancels pending Linux and macOS dispatches. Invalid WebKit settings now report startup errors. Windows releases replaced icons, reports WebView2 initialization failures and limits the installer wait to two minutes.
- Added commented Photino.Test examples for window sizing, single-instance mode, zoom controls, WebView2 runtime selection, web integration and event handlers.
- A window with only one startup dimension specified keeps the platform default for the other dimension. Photino.Test now has independent width and height controls.
- The Photino.Test Icon button switches between the Photino logo and a green checkmark and previews the current window icon.
- Photino.Test displays the context menu and DevTools states after toggling them. Windows Any CPU builds copy the matching native libraries.

<a id="410"></a>

- Photino.Test now opens with a Sample menu. Use Menu Tests to change commands at runtime and Restore Default Menu on the page to reset it.
- Added main-window menu support for `PhotinoMenu` with nested JSON commands, separators, disabled items and runtime updates (#42, #44).
- macOS apps can add custom menus and nested commands while keeping standard editing and Quit actions. Opening a child window preserves the menu (#43).
- Added a native startup warning for apps that opt into single-instance mode in Photino.NET (#111).
- Added `Photino_Focus` to request window activation after returning from another application, restoring minimized windows without normalizing maximized ones (#158).
- On Windows, explicit window sizes, resize events and size limits now use 96-DPI logical units. Remove manual DPI scaling of these values. Desktop positions remain in pixels (#153).
- Disabling user zoom on Windows also disables pinch zoom on supported WebView2 runtimes (#153).
- Linux now applies WebKit settings when creating the view. To request software rendering, set `BrowserControlInitParameters` to `{"hardware-acceleration-policy":"never"}` before opening the window (#141).
- On Linux, draggable elements can now be dropped even when the app keeps drag state in memory and supplies no browser drag data (#152).
- Added a Windows `--message-stress` test to exercise concurrent dispatch and track host memory across 100,000 WebView2 message round trips (#171).
- Windows can now load pages such as `app://localhost/index.html` through custom scheme handlers registered before window creation (#173).
- On macOS, fullscreen now uses the window’s own display and tracks changes made through system controls so the app can exit fullscreen (#182).
- On Linux, maximized, minimized, and topmost queries now return false when no native window is available (#175).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.

## 5.0.0-alpha.3

- Windows now applies context menu and DevTools settings before navigation and reloads on runtime changes. macOS honors the context menu setting.
