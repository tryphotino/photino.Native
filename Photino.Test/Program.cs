using System;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Photino.NET
{
    class Program
    {
        private static readonly bool _logEvents = true;
        private static int _windowNumber = 1;

        private static PhotinoWindow mainWindow;

        //Browser auto-fill does not work on pages loaded from file://, so load from https:// instead.
        private static string TestPage => PhotinoWindow.IsWindowsPlatform ? "https://photino.test/main.html" : "wwwroot/main.html";

        [STAThread]
        static void Main(string[] args)
        {
            if (args.Contains("--dialog-demo-test"))
            {
                SmokeTest.VerifyDialogDemo();
                return;
            }

            if (args.Contains("--input-dialog-test"))
            {
                SmokeTest.RunInputDialogs();
                return;
            }

            if (args.Contains("--message-stress"))
            {
                SmokeTest.RunMessageStress();
                return;
            }

            if (args.Contains("--transparency-test"))
            {
                SmokeTest.VerifyTransparencyPixels();
                return;
            }

            if (args.Contains("--smoke-test"))
            {
                SmokeTest.Run();
                return;
            }

            try
            {
                FluentStyle();
                //PropertyInitStyle();
            }
            catch (Exception ex)
            {
                Log(null, ex.Message);
                Console.ReadKey();
            }
        }

        private static void FluentStyle()
        {
            var iconFile = PhotinoWindow.IsWindowsPlatform
                ? "wwwroot/photino-logo.ico"
                : "wwwroot/photino-logo.png";

            //string browserInit = string.Empty;

            //if (PhotinoWindow.IsWindowsPlatform)
            //{
            //    //Windows example for WebView2
            //    browserInit = "--disable-web-security --hide-scrollbars ";
            //}
            //else if (PhotinoWindow.IsMacOsPlatform)
            //{
            //    //Mac example for Webkit on Cocoa
            //    browserInit = System.Text.Json.JsonSerializer.Serialize(new
            //    {
            //        setLegacyEncryptedMediaAPIEnabled = true
            //    });
            //}
            //else if (PhotinoWindow.IsLinuxPlatform)
            //{
            //    //Linux example for Webkit2Gtk
            //    browserInit = System.Text.Json.JsonSerializer.Serialize(new
            //    {
            //        set_enable_encrypted_media = true,
            //        //hardware_acceleration_policy = "never", // Request software rendering if the graphics driver causes crashes.
            //        //set_default_font_size = 48,
            //        //set_enable_developer_extras = true,
            //        set_default_font_family = "monospace"
            //    });
            //}

            mainWindow = new PhotinoWindow()
                //.Load(new Uri("https://google.com"))
                //.Load("https://duckduckgo.com/?t=ffab&q=user+agent+&ia=answer")
                //.Load("https://localhost:8080/")
                .Load(TestPage)
                //.Load("wwwroot/index.html")
                //.LoadRawString("<h1>Hello Photino!</h1>")

                //Window settings
                //.SetSingleInstanceMode(true, "Photino.Test is already running.", "Photino.Test")
                .SetIconFile(iconFile)
                //.SetMacApplicationIcon("wwwroot/test-check.png")  // Pass null to restore the bundle icon.
                //.SetIconFile("photino-logo.ico", "Photino.Test.wwwroot")  // Requires the icon to be an embedded resource.
                //.SetTitle($"My Photino Window {_windowNumber++}")
                //.SetChromeless(true)
                //.SetTransparent(true)
                //.SetFullScreen(true)
                //.SetMaximized(true)
                //.SetMaxSize(640, 480)
                //.SetMaxHeight(900)
                //.SetMaxWidth(1200)
                //.SetMinimized(true)
                .SetMinHeight(480)
                .SetMinWidth(640)
                //.SetMinSize(320, 240)
                //.SetResizable(true)
                //.SetTopMost(true)
                //.SetUseOsDefaultLocation(false)
                //.SetUseOsDefaultSize(true)
                //.SetSize(800, 600)
                //.SetSize(new Size(800, 600))
                .SetHeight(900)
                .SetWidth(800)
                .Center()
                //.SetLocation(new Point(50, 50))
                //.SetTop(50)
                //.SetLeft(50)
                //.MoveTo(new Point(10, 10))
                //.MoveTo(20, 20)
                //.Offset(new Point(150, 150))
                //.Offset(250, 250)
                .SetNotificationRegistrationId("8FDF1B15-3408-47A6-8EF5-2B0676B76277")  //Replaces the window title when registering toast notifications
                .SetNotificationsEnabled(true)

                //Browser settings
                //.SetContextMenuEnabled(false)
                .SetDevToolsEnabled(true)
                //.SetGrantBrowserPermissions(false)
                //.SetZoomEnabled(false)
                //.SetZoom(150)

                //Browser startup flags
                //.Win32SetWebView2Path(@"C:\WebView2Runtime")  // Folder containing the fixed WebView2 runtime.
                //.SetBrowserControlInitParameters(browserInit)  // Use with the platform examples above.
                //.SetBrowserControlInitParameters("--ignore-certificate-errors ")
                .SetUserAgent("Custom Photino User Agent")
                //.SetMediaAutoplayEnabled(true)
                //.SetFileSystemAccessEnabled(true)
                //.SetWebSecurityEnabled(true)
                //.SetJavascriptClipboardAccessEnabled(true)
                //.SetMediaStreamEnabled(true)
                //.SetBrowserProfile("MyApplication")  // Opt into a persistent, separate profile.
                //.SetSmoothScrollingEnabled(true)
                //.SetTemporaryFilesPath(@"C:\Temp")
                //.SetIgnoreCertificateErrorsEnabled(false)

                //Web integration
                //.RegisterCustomSchemeHandler("sample", AppCustomSchemeUsed)
                //.RegisterWebObject(new Uri("https://photino.test"), "sample", api => api.Method("getTitle", () => mainWindow.Title))

                //Window and message handlers
                .RegisterWindowCreatingHandler(WindowCreating)
                .RegisterWindowCreatedHandler(WindowCreated)
                .RegisterLocationChangedHandler(WindowLocationChanged)
                .RegisterSizeChangedHandler(WindowSizeChanged)
                //.RegisterMaximizedHandler(WindowMaximized)
                //.RegisterMinimizedHandler(WindowMinimized)
                //.RegisterRestoredHandler(WindowRestored)
                .RegisterWebMessageReceivedHandler(MessageReceivedFromWindow)
                //.RegisterWebMessageReceivedWithOriginHandler((s, e) => Log(s, $"Message from {e.Origin}"))
                .RegisterWindowClosingHandler(WindowIsClosing)
                .RegisterFocusInHandler(WindowFocusIn)
                .RegisterFocusOutHandler(WindowFocusOut)

                .SetLogVerbosity(_logEvents ? 2 : 0);

            RegisterTestSchemes(mainWindow);
            mainWindow.WaitForClose();

            Console.WriteLine("Done Blocking!");
        }

        private static void PropertyInitStyle()
        {
            var iconFile = RuntimeInformation.IsOSPlatform(OSPlatform.Windows)
                ? "wwwroot/photino-logo.ico"
                : "wwwroot/photino-logo.png";

            var browserInit = RuntimeInformation.IsOSPlatform(OSPlatform.Windows)
                ? "--disable-web-security --hide-scrollbars "           //Windows example for WebView2
                : RuntimeInformation.IsOSPlatform(OSPlatform.Windows)
                    ? "{ 'set_enable_encrypted_media': true }"          //Linux example for Webkit2Gtk
                    : "{ 'setLegacyEncryptedMediaAPIEnabled': true }";  //Mac example for Webkit on Cocoa

            mainWindow = new PhotinoWindow
            {
                //StartUrl = "https://google.com",
                //StartUrl = "https://duckduckgo.com/?t=ffab&q=user+agent+&ia=answer",
                StartUrl = TestPage,
                //StartString = "<h1>Hello Photino!</h1>",

                //Window settings
                IconFile = iconFile,
                Title = $"My Photino Window {_windowNumber++}",
                //Chromeless = true,
                //Transparent = true,
                //FullScreen = true,
                //Maximized = true,
                MaxWidth = 640,
                MaxHeight = 480,
                //MaxSize = new Point(640, 480),
                //Minimized = true,
                MinWidth = 320,
                MinHeight = 240,
                //MinSize = new Point(320, 240),
                //Resizable = false,
                //TopMost = true,
                UseOsDefaultLocation = false,
                UseOsDefaultSize = false,
                Centered = true,
                Size = new Size(800, 600),
                Height = 600,
                Width = 800,
                Location = new Point(50, 50),
                Top = 50,
                Left = 50,
                NotificationRegistrationId = "8FDF1B15-3408-47A6-8EF5-2B0676B76277",  //Replaces the window title when registering toast notifications
                NotificationsEnabled = false,

                //Browser settings
                ContextMenuEnabled = false,
                DevToolsEnabled = false,
                GrantBrowserPermissions = false,
                Zoom = 150,

                //Browser startup flags
                BrowserControlInitParameters = browserInit,
                UserAgent = "Custom Photino User Agent",
                MediaAutoplayEnabled = true,
                FileSystemAccessEnabled = true,
                WebSecurityEnabled = true,
                JavascriptClipboardAccessEnabled = true,
                MediaStreamEnabled = true,
                SmoothScrollingEnabled = true,
                //TemporaryFilesPath = @"C:\Temp",
                //IgnoreCertificateErrorsEnabled = false,

                WindowCreatingHandler = WindowCreating,
                WindowCreatedHandler = WindowCreated,
                WindowLocationChangedHandler = WindowLocationChanged,
                WindowSizeChangedHandler = WindowSizeChanged,
                WindowMaximizedHandler = WindowMaximized,
                WindowRestoredHandler = WindowRestored,
                WindowMinimizedHandler = WindowMinimized,
                WebMessageReceivedHandler = MessageReceivedFromWindow,
                WindowClosingHandler = WindowIsClosing,
                WindowFocusInHandler = WindowFocusIn,
                WindowFocusOutHandler = WindowFocusOut,

                LogVerbosity = _logEvents ? 2 : 0,
            };

            RegisterTestSchemes(mainWindow);

            mainWindow.WaitForClose();

            Console.WriteLine("Done Blocking!");
        }

        private static void RegisterTestSchemes(PhotinoWindow window)
        {
            window.RegisterCustomSchemeHandler("app", AppCustomSchemeUsed);
            if (PhotinoWindow.IsWindowsPlatform) window.RegisterCustomSchemeHandler("https", ServeTestPage);
        }

        private static Stream ServeTestPage(object _, string scheme, string url, out string contentType)
        {
            contentType = null;
            if (!Uri.TryCreate(url, UriKind.Absolute, out var uri) || uri.Host != "photino.test" || !uri.IsDefaultPort) return null;

            if (uri.AbsolutePath is "/test-check.png" or "/photino-logo.png")
            {
                contentType = "image/png";
                return File.OpenRead(Path.Combine(AppContext.BaseDirectory, "wwwroot", uri.AbsolutePath[1..]));
            }

            // WebView2 saves form history on HTTPS. GET submissions reload the same page with a query string.
            if (uri.AbsolutePath != "/main.html") return null;

            contentType = "text/html; charset=utf-8";
            return File.OpenRead(Path.Combine(AppContext.BaseDirectory, "wwwroot", "main.html"));
        }

        private static Stream AppCustomSchemeUsed(object sender, string scheme, string url, out string contentType)
        {
            Log(sender, $"Custom scheme '{scheme}' was used.");
            var currentWindow = sender as PhotinoWindow;

            contentType = "text/javascript";

            var js =
@"
(() =>{
    window.setTimeout(() => {
        const title = document.getElementById('Title');
        const lineage = document.getElementById('Lineage');
        title.innerHTML = "

            + $"'{currentWindow.Title}';" + "\n"

            + $"        lineage.innerHTML = `PhotinoWindow Id: {currentWindow.Id} <br>`;" + "\n";

            //show lineage of this window
            var p = currentWindow.Parent;
            while (p != null)
            {
                js += $"        lineage.innerHTML += `Parent Id: {p.Id} <br>`;" + "\n";
                p = p.Parent;
            }

            js +=
@"        alert(`🎉 Dynamically inserted JavaScript.`);
    }, 1000);
})();
";

            return new MemoryStream(Encoding.UTF8.GetBytes(js));
        }

        internal static PhotinoWindow CreateChildWindow(PhotinoWindow parent)
        {
            var child = new PhotinoWindow(parent).SetNotificationsEnabled(false).SetTemporaryFilesPath(parent.TemporaryFilesPath);

            // WebView2 windows sharing a data folder must use matching browser arguments.
            if (PhotinoWindow.IsWindowsPlatform) child.SetUserAgent(parent.UserAgent);

            return child;
        }

        private static void SendIconPreview(PhotinoWindow window) => window.SendWebMessage($"window-icon|{Path.GetFileNameWithoutExtension(window.IconFile)}");

        private static bool DemoEnabled(PhotinoWindow window) => window.InputDialogRequestedHandler?.GetInvocationList().Contains((EventHandler<InputDialogEventArgs>)HandleDemoDialog) == true;

        private static void HandleDemoDialog(object _, InputDialogEventArgs e)
        {
            if (e.Message == "Photino demo: Hello!") e.DismissDialog();
            else if (e is ConfirmInputDialogEventArgs confirm && e.Message == "Photino demo: Continue?") confirm.SetDialogConfirmation(true);
            else if (e is PromptInputDialogEventArgs prompt && e.Message == "Photino demo: Your name?")
                prompt.SetDialogInput($"Hello, {prompt.DefaultInput} from C#!");
        }

        internal static void ToggleDialogDemo(PhotinoWindow window, Action reloadPage)
        {
            if (window.Capabilities.SupportsInputDialogInterception)
            {
                if (DemoEnabled(window)) window.InputDialogRequested -= HandleDemoDialog;
                else window.InputDialogRequested += HandleDemoDialog;

                // WebView2 reads AreDefaultScriptDialogsEnabled when loading a document.
                if (OperatingSystem.IsWindows())
                {
                    reloadPage();
                    return;
                }
            }

            SendBrowserSettings(window);
        }

        internal static void SendBrowserSettings(PhotinoWindow window)
        {
            var capabilities = window.Capabilities;
            var controls = System.Text.Json.JsonSerializer.Serialize(new
            {
                transparency = capabilities.SupportsRuntimeTransparency,
                menus = capabilities.SupportsMenus,
                notifications = capabilities.SupportsNotificationControl && window.NotificationsEnabled,
                autofill = capabilities.SupportsBrowserAutoFillClearing,
                inputDialogs = capabilities.SupportsInputDialogInterception,
                intercepting = DemoEnabled(window),
                camera = window.MediaStreamEnabled
            });
            window.SendWebMessage($"browser-settings|{window.ContextMenuEnabled}|{window.DevToolsEnabled}|{controls}");
        }

        private static async void MessageReceivedFromWindow(object sender, string message)
        {
            Log(sender, $"MessageReceivedFromWindow Callback Fired.");

            var currentWindow = sender as PhotinoWindow;
            if (message == "browser-settings")
            {
                SendBrowserSettings(currentWindow);
                SendIconPreview(currentWindow);
                return;
            }

            if (message == "toggle-dialog-demo")
            {
                ToggleDialogDemo(currentWindow, () => currentWindow.Load(TestPage));
                return;
            }

            if (message == "reset-menu")
            {
                if (currentWindow.Capabilities.SupportsMenus) mainWindow.Invoke(InstallSampleMenu);
                return;
            }

            if (string.Compare(message, "child-window", true) == 0)
            {
                var iconFile = RuntimeInformation.IsOSPlatform(OSPlatform.Windows)
                    ? "wwwroot/photino-logo.ico"
                    : "wwwroot/photino-logo.png";

                var x = CreateChildWindow(currentWindow)
                    .SetTitle($"Child Window {_windowNumber++}")
                    .SetIconFile(iconFile)
                    .Load(TestPage)

                    //.SetUseOsDefaultLocation(true)
                    //.SetHeight(600)
                    //.SetWidth(800)

                    .SetGrantBrowserPermissions(false)

                    .RegisterWindowCreatingHandler(WindowCreating)
                    .RegisterWindowCreatedHandler(WindowCreated)
                    .RegisterLocationChangedHandler(WindowLocationChanged)
                    .RegisterSizeChangedHandler(WindowSizeChanged)
                    .RegisterWebMessageReceivedHandler(MessageReceivedFromWindow)
                    .RegisterWindowClosingHandler(WindowIsClosing)

                    .SetLogVerbosity(_logEvents ? 2 : 0);

                RegisterTestSchemes(x);
                x.WaitForClose();

                //x.Center();           //WaitForClose() is non-blocking for child windows
                //x.SetHeight(800);
                //x.Close();
            }
            else if (string.Compare(message, "zoom-in", true) == 0)
            {
                currentWindow.Zoom += 5;
                Log(sender, $"Zoom: {currentWindow.Zoom}");
            }
            else if (string.Compare(message, "zoom-out", true) == 0)
            {
                currentWindow.Zoom -= 5;
                Log(sender, $"Zoom: {currentWindow.Zoom}");
            }
            else if (string.Compare(message, "center", true) == 0)
            {
                currentWindow.Center();
            }
            else if (string.Compare(message, "close", true) == 0)
            {
                currentWindow.Close();
            }
            else if (string.Compare(message, "clearbrowserautofill", true) == 0)
            {
                if (currentWindow.Capabilities.SupportsBrowserAutoFillClearing)
                    currentWindow.ClearBrowserAutoFill();
                else
                    Log(sender, "Selective browser autofill clearing is unavailable.");
            }
            else if (string.Compare(message, "minimize", true) == 0)
            {
                currentWindow.SetMinimized(!currentWindow.Minimized);
            }
            else if (string.Compare(message, "maximize", true) == 0)
            {
                currentWindow.SetMaximized(!currentWindow.Maximized);
            }
            else if (string.Compare(message, "setcontextmenuenabled", true) == 0)
            {
                currentWindow.SetContextMenuEnabled(!currentWindow.ContextMenuEnabled);
                if (!OperatingSystem.IsWindows()) SendBrowserSettings(currentWindow);
            }
            else if (string.Compare(message, "setdevtoolsenabled", true) == 0)
            {
                currentWindow.SetDevToolsEnabled(!currentWindow.DevToolsEnabled);
                if (!OperatingSystem.IsWindows()) SendBrowserSettings(currentWindow);
            }
            else if (string.Compare(message, "setgrantbrowserpermissions", true) == 0)
            {
                currentWindow.SetGrantBrowserPermissions(!currentWindow.GrantBrowserPermissions);
            }
            else if (string.Compare(message, "seticonfile", true) == 0)
            {
                var name = Path.GetFileNameWithoutExtension(currentWindow.IconFile) == "test-check" ? "photino-logo" : "test-check";
                var extension = PhotinoWindow.IsWindowsPlatform ? ".ico" : ".png";
                currentWindow.SetIconFile(Path.Combine(AppContext.BaseDirectory, "wwwroot", name + extension));
                SendIconPreview(currentWindow);
            }
            else if (string.Compare(message, "setposition", true) == 0)
            {
                currentWindow.SetLeft(currentWindow.Left + 5);
                currentWindow.SetTop(currentWindow.Top + 5);
            }
            else if (string.Compare(message, "settransparent", true) == 0)
            {
                if (!currentWindow.Capabilities.SupportsRuntimeTransparency)
                {
                    Log(sender, "Runtime transparency is unavailable.");
                    return;
                }

                var t = currentWindow.Transparent;
                Log(sender, $"Transparent: {t}");
                currentWindow.SetTransparent(!t);
            }
            else if (string.Compare(message, "setresizable", true) == 0)
            {
                currentWindow.SetResizable(!currentWindow.Resizable);
            }
            else if (message is "width-up" or "width-down")
                currentWindow.SetWidth(currentWindow.Width + (message == "width-up" ? 50 : -50));
            else if (message is "height-up" or "height-down")
                currentWindow.SetHeight(currentWindow.Height + (message == "height-up" ? 50 : -50));
            else if (string.Compare(message, "setsize-up", true) == 0)
            {
                currentWindow.SetSize(new Size(currentWindow.Width + 5, currentWindow.Height + 5));
            }
            else if (string.Compare(message, "setsize-down", true) == 0)
            {
                currentWindow.SetSize(new Size(currentWindow.Width - 5, currentWindow.Height - 5));
            }
            else if (string.Compare(message, "settitle", true) == 0)
            {
                currentWindow.SetTitle(currentWindow.Title + "*");
            }
            else if (string.Compare(message, "settopmost", true) == 0)
            {
                currentWindow.SetTopMost(!currentWindow.Topmost);
            }
            else if (string.Compare(message, "setfullscreen", true) == 0)
            {
                currentWindow.SetFullScreen(!currentWindow.FullScreen);
            }
            else if (string.Compare(message, "showproperties", true) == 0)
            {
                var properties = GetPropertiesDisplay(currentWindow);
                currentWindow.ShowMessage("Settings", properties);
            }
            else if (string.Compare(message, "sendWebMessage", true) == 0)
            {
                currentWindow.SendWebMessage("web message 🤖");
            }
            else if (string.Compare(message, "setMinSize", true) == 0)
            {
                currentWindow.SetMinSize(320, 240);
            }
            else if (string.Compare(message, "setMaxSize", true) == 0)
            {
                currentWindow.SetMaxSize(640, 480);
            }
            else if (string.Compare(message, "toastNotification", true) == 0)
            {
                if (currentWindow.Capabilities.SupportsNotificationControl && currentWindow.NotificationsEnabled)
                    currentWindow.SendNotification("Toast Title", " Toast message! 🤖");
            }
            else if (string.Compare(message, "showOpenFile", true) == 0)
            {
                var results = currentWindow.ShowOpenFile(filters: new[]{
                    ("All files", new [] {"*.*"}),
                    ("Text files", new [] {"*.txt"}),
                    ("Image files", new [] {"*.png", "*.jpg", "*.jpeg"}),
                    ("PDF files", new [] {"*.pdf"}),
                    ("CSharp files", new [] { "*.cs" })
                });
                if (results.Length > 0)
                    currentWindow.ShowMessage("Open File", string.Join(Environment.NewLine, results));
                else
                    currentWindow.ShowMessage("Open File", "No file chosen", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showOpenFileAsync", true) == 0)
            {
                var results = await currentWindow.ShowOpenFileAsync(filters: new[]{
                    ("All files", new [] {"*.*"}),
                    ("Text files", new [] {"*.txt"}),
                    ("Image files", new [] {"*.png", "*.jpg", "*.jpeg"}),
                    ("PDF files", new [] {"*.pdf"}),
                    ("CSharp files", new [] { "*.cs" })
                });
                if (results.Length > 0)
                    currentWindow.ShowMessage("Open File Async", string.Join(Environment.NewLine, results));
                else
                    currentWindow.ShowMessage("Open File Async", "No file chosen", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showOpenFolder", true) == 0)
            {
                var results = currentWindow.ShowOpenFolder(multiSelect: true);
                if (results.Length > 0)
                    currentWindow.ShowMessage("Open Folder", string.Join(Environment.NewLine, results));
                else
                    currentWindow.ShowMessage("Open Folder", "No folder chosen", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showOpenFolderAsync", true) == 0)
            {
                var results = await currentWindow.ShowOpenFolderAsync(multiSelect: true);
                if (results.Length > 0)
                    currentWindow.ShowMessage("Open Folder Async", string.Join(Environment.NewLine, results));
                else
                    currentWindow.ShowMessage("Open Folder Async", "No folder chosen", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showSaveFile", true) == 0)
            {
                var result = currentWindow.ShowSaveFile("MyTitle", "C:\\", null);
                if (result != null)
                    currentWindow.ShowMessage("Save File", result);
                else
                    currentWindow.ShowMessage("Save File", "File not saved", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showSaveFileAsync", true) == 0)
            {
                var result = await currentWindow.ShowSaveFileAsync("MyTitle", "C:\\", null);
                if (result != null)
                    currentWindow.ShowMessage("Save File Async", result);
                else
                    currentWindow.ShowMessage("Save File Async", "File not saved", icon: PhotinoDialogIcon.Error);
            }
            else if (string.Compare(message, "showMessage", true) == 0)
            {
                // Run off the WebView2 message handler to avoid re-entrancy from the modal dialog's message loop
                _ = Task.Run(() => currentWindow.ShowMessage("Title", "Testing... 🤖"));
            }
            else
                throw new Exception($"Unknown message '{message}'");
        }

        private static void WindowCreating(object sender, EventArgs e)
        {
            Log(sender, "WindowCreating Callback Fired.");
        }

        private static void WindowCreated(object sender, EventArgs e)
        {
            Log(sender, "WindowCreated Callback Fired.");
            if (sender == mainWindow && mainWindow.Capabilities.SupportsMenus) InstallSampleMenu();
        }

        private static void InstallSampleMenu()
        {
            var menu = new PhotinoMenu("""
                [
                  {"id":"sample","title":"Sample","items":[
                    {"id":"child-window","title":"Open Child Window"},
                    {"id":"showproperties","title":"Window Properties"},
                    {"separator":true},
                    {"id":"tests","title":"Menu Tests","items":[
                      {"id":"hello","title":"Say Hello"},
                      {"id":"toggle","title":"Enable or Disable Say Hello"},
                      {"separator":true},
                      {"id":"extra","title":"Add or Remove Extra Command"},
                      {"id":"uninstall","title":"Remove Menu"}
                    ]},
                    {"separator":true},
                    {"id":"close","title":"Close Window"}
                  ]}
                ]
                """);

            var helloEnabled = true;
            var extraAdded = false;
            menu.Command += id =>
            {
                switch (id)
                {
                    case "toggle":
                        menu.SetEnabled("hello", !helloEnabled);
                        helloEnabled = !helloEnabled;
                        break;
                    case "extra":
                        if (extraAdded)
                            menu.Remove("bonus");
                        else
                            menu.Add("tests", """{"id":"bonus","title":"Extra Command"}""");
                        extraAdded = !extraAdded;
                        break;
                    case "hello":
                        mainWindow.SendWebMessage("Hello from the Sample menu!");
                        break;
                    case "bonus":
                        mainWindow.SendWebMessage("The dynamically added command works!");
                        break;
                    case "uninstall":
                        menu.Uninstall();
                        break;
                    case "close":
                        mainWindow.Close();
                        break;
                    case "child-window":
                    case "showproperties":
                        MessageReceivedFromWindow(mainWindow, id);
                        break;
                }
            };
            menu.Install();
        }

        private static void WindowLocationChanged(object sender, Point location)
        {
            Log(sender, $"WindowLocationChanged Callback Fired.  Left: {location.X}  Top: {location.Y}");
        }

        private static void WindowSizeChanged(object sender, Size size)
        {
            Log(sender, $"WindowSizeChanged Callback Fired.  Height: {size.Height}  Width: {size.Width}");
        }

        private static void WindowMaximized(object sender, EventArgs e)
        {
            Log(sender, $"{nameof(WindowMaximized)} Callback Fired.");
        }

        private static void WindowRestored(object sender, EventArgs e)
        {
            Log(sender, $"{nameof(WindowRestored)} Callback Fired.");
        }

        private static void WindowMinimized(object sender, EventArgs e)
        {
            Log(sender, $"{nameof(WindowMinimized)} Callback Fired.");
        }

        private static bool WindowIsClosing(object sender, EventArgs e)
        {
            Log(sender, "WindowIsClosing Callback Fired.");
            return false;   //return true to block closing of the window
        }

        private static void WindowFocusIn(object sender, EventArgs e)
        {
            Log(sender, "WindowFocusIn Callback Fired.");
        }

        private static void WindowFocusOut(object sender, EventArgs e)
        {
            Log(sender, "WindowFocusOut Callback Fired.");
        }




        private static string GetPropertiesDisplay(PhotinoWindow currentWindow)
        {
            var sb = new StringBuilder();
            sb.AppendLine($"Title: {currentWindow.Title}");
            sb.AppendLine($"Zoom: {currentWindow.Zoom}");
            sb.AppendLine();
            sb.AppendLine($"ContextMenuEnabled: {currentWindow.ContextMenuEnabled}");
            sb.AppendLine($"DevToolsEnabled: {currentWindow.DevToolsEnabled}");
            sb.AppendLine($"GrantBrowserPermissions: {currentWindow.GrantBrowserPermissions}");
            sb.AppendLine();
            sb.AppendLine($"Top: {currentWindow.Top}");
            sb.AppendLine($"Left: {currentWindow.Left}");
            sb.AppendLine($"Height: {currentWindow.Height}");
            sb.AppendLine($"Width: {currentWindow.Width}");
            sb.AppendLine();
            sb.AppendLine($"Resizable: {currentWindow.Resizable}");
            sb.AppendLine($"Screen DPI: {currentWindow.ScreenDpi}");
            var capabilities = currentWindow.Capabilities;
            if (capabilities.SupportsDisplayScaleFactor) sb.AppendLine($"Display scale: {currentWindow.DisplayScaleFactor:P0}");
            sb.AppendLine($"Runtime transparency supported: {capabilities.SupportsRuntimeTransparency}");
            sb.AppendLine($"User zoom control supported: {capabilities.SupportsUserZoomControl}");
            sb.AppendLine($"Smooth scrolling support: {capabilities.SmoothScrollingSupport}");
            sb.AppendLine($"Named profiles supported: {capabilities.SupportsBrowserProfiles}");
            sb.AppendLine($"Selective autofill clearing supported: {capabilities.SupportsBrowserAutoFillClearing}");
            sb.AppendLine($"Topmost: {currentWindow.Topmost}");
            sb.AppendLine($"Maximized: {currentWindow.Maximized}");
            sb.AppendLine($"Minimized: {currentWindow.Minimized}");

            return sb.ToString();
        }

        private static void Log(object sender, string message)
        {
            if (!_logEvents) return;
            var currentWindow = sender as PhotinoWindow;
            var windowTitle = currentWindow == null ? string.Empty : currentWindow.Title;
            Console.WriteLine($"-Client App: \"{windowTitle ?? "title?"}\" {message}");
        }
    }
}
