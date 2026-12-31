# Changelog

## 4.1.0

- Added `Photino_Focus` to request window activation after returning from another application, restoring minimized windows without normalizing maximized ones (#158).
- Restored Country field autofill in the Windows test app by serving the local page through a virtual HTTPS origin.
- Fixed the Windows test app’s Child Window button so the child stays open when the parent uses a custom user agent.
