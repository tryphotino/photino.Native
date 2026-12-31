# Changelog

## 4.1.0

- Added a Windows `--message-stress` test to exercise concurrent dispatch and track host memory across 100,000 WebView2 message round trips (#171).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.
