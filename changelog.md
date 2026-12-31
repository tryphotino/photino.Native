# Changelog

## 4.1.0

- On Windows, explicit window sizes, resize events and size limits now use 96-DPI logical units. Remove manual DPI scaling of these values. Desktop positions remain in pixels (#153).
- Disabling user zoom on Windows also disables pinch zoom on supported WebView2 runtimes (#153).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.
