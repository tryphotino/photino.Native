# Changelog

## 4.1.0

- Linux now applies WebKit settings when creating the view. To request software rendering, set `BrowserControlInitParameters` to `{"hardware-acceleration-policy":"never"}` before opening the window (#141).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.
