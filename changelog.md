# Changelog

## 4.1.0

- Linux now applies WebKit settings when creating the view. To request software rendering, set `BrowserControlInitParameters` to `{"hardware-acceleration-policy":"never"}` before opening the window (#141).
- On Linux, draggable elements can now be dropped even when the app keeps drag state in memory and supplies no browser drag data (#152).
- Added a Windows `--message-stress` test to exercise concurrent dispatch and track host memory across 100,000 WebView2 message round trips (#171).
- Windows can now load pages such as `app://localhost/index.html` through custom scheme handlers registered before window creation (#173).
- On macOS, fullscreen now uses the window’s own display and tracks changes made through system controls so the app can exit fullscreen (#182).
- On Linux, maximized, minimized, and topmost queries now return false when no native window is available (#175).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.
