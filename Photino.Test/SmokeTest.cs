using System.Drawing;
using System.Text;
using System.Runtime.InteropServices;

namespace Photino.NET;

internal static class SmokeTest
{
    [DllImport("Photino.Native", CallingConvention = CallingConvention.Cdecl)]
    private static extern ulong Photino_GetDocumentId_win32_v1(IntPtr hwnd);

    [DllImport("Photino.Native", CallingConvention = CallingConvention.Cdecl, ExactSpelling = true)]
    private static extern void Photino_SendDocumentMessage_win32_v1(IntPtr hwnd, ulong id, [MarshalAs(UnmanagedType.LPUTF8Str)] string message);

    public static void RunMessageStress()
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("This test exercises Windows message dispatch.");

        const int batches = 1000;
        const int batchSize = 100;
        const string page = """
            <script>
            window.external.receiveMessage(message => window.external.sendMessage(message));
            window.external.sendMessage("ready");
            </script>
            """;

        var uiThread = Environment.CurrentManagedThreadId;
        var window = new PhotinoWindow().SetTemporaryFilesPath(SmokeProfile).SetLogVerbosity(0).SetNotificationsEnabled(false);
        var payload = new string('x', 8191) + "✓";
        var received = 0;
        using var process = System.Diagnostics.Process.GetCurrentProcess();
        using var timeout = new Timer(_ =>
        {
            Console.Error.WriteLine($"Message stress test timed out after {received} replies.");
            Environment.Exit(1);
        }, null, TimeSpan.FromMinutes(5), Timeout.InfiniteTimeSpan);

        window.RegisterWebMessageReceivedHandler((_, message) =>
        {
            if (message != "ready")
            {
                if (message != payload) throw new InvalidOperationException("Unexpected reply.");
                received++;
                if (received % batchSize != 0) return;
            }

            if (received % 10000 == 0)
            {
                process.Refresh();
                Console.WriteLine($"{received} replies, {process.PrivateMemorySize64 / 1024} KiB host private bytes, {GC.GetTotalMemory(false) / 1024} KiB managed.");
            }

            if (received == batches * batchSize)
            {
                window.Close();
                return;
            }

            Task.Run(() =>
            {
                try
                {
                    if (received == 0) VerifyConcurrentDispatch(window, uiThread);

                    for (var i = 0; i < batchSize; i++)
                        window.SendWebMessage(payload);
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine(ex);
                    Environment.Exit(1);
                }
            });
        });

        window.LoadRawString(page).WaitForClose();
        if (received != batches * batchSize) throw new InvalidOperationException("Incomplete message round trip.");
        Console.WriteLine("Windows message stress test passed.");
    }

    private static void VerifyConcurrentDispatch(PhotinoWindow window, int uiThread)
    {
        var expected = new InvalidOperationException("Expected dispatch failure");
        try
        {
            window.Invoke(() => throw expected);
            throw new InvalidOperationException("The dispatch exception was lost.");
        }
        catch (InvalidOperationException ex) when (ReferenceEquals(ex, expected))
        {
            // The original exception must reach the caller before the next dispatch.
        }

        Parallel.For(0, 4, worker =>
        {
            for (var i = 0; i < 250; i++)
            {
                var result = -1;
                window.Invoke(() =>
                {
                    if (Environment.CurrentManagedThreadId != uiThread) throw new InvalidOperationException("Wrong dispatch thread.");
                    result = worker;
                });
                if (result != worker) throw new InvalidOperationException("Cross-thread dispatch returned the wrong result.");
            }
        });
    }

    [DllImport("user32.dll")]
    private static extern bool GetWindowRect(IntPtr hwnd, [Out] int[] bounds);

    [DllImport("user32.dll")]
    private static extern uint GetGuiResources(IntPtr process, uint flags);

    [DllImport("user32.dll", EntryPoint = "SendMessageW")]
    private static extern IntPtr ReadIcon(IntPtr window, uint message, IntPtr kind, IntPtr unused);

    private static bool VerifyIconOwnership(PhotinoWindow window)
    {
        const uint userObjects = 1;
        const uint getIcon = 0x007F;
        var handle = window.WindowHandle;
        var first = Path.Combine(AppContext.BaseDirectory, "wwwroot", "photino-logo.ico");
        var second = Path.Combine(AppContext.BaseDirectory, "wwwroot", "test-check.ico");
        window.SetIconFile(first);
        var before = GetGuiResources(new IntPtr(-1), userObjects);

        for (var index = 0; index < 100; index++)
        {
            var small = ReadIcon(handle, getIcon, IntPtr.Zero, IntPtr.Zero);
            var large = ReadIcon(handle, getIcon, new IntPtr(1), IntPtr.Zero);
            window.SetIconFile(index % 2 == 0 ? second : first);
            if (small == IntPtr.Zero || large == IntPtr.Zero) return false;
            if (small == ReadIcon(handle, getIcon, IntPtr.Zero, IntPtr.Zero) || large == ReadIcon(handle, getIcon, new IntPtr(1), IntPtr.Zero)) return false;
        }

        var after = GetGuiResources(new IntPtr(-1), userObjects);
        Console.WriteLine($"USER objects across 100 icon changes {before} -> {after}");
        return before > 0 && after > 0 && after <= before + 4;
    }

    private static bool HasWindowSize(PhotinoWindow window, int width, int height)
    {
        var bounds = new int[4];
        if (!GetWindowRect(window.WindowHandle, bounds)) return false;
        var dpi = window.ScreenDpi;
        return window.Size == new Size(width, height)
            && bounds[2] - bounds[0] == (width * dpi + 48) / 96
            && bounds[3] - bounds[1] == (height * dpi + 48) / 96;
    }

    [DllImport("libnotify.so.4", EntryPoint = "notify_is_initted")]
    private static extern int IsNotifyInitialized();

    public static void Run()
    {
        const string message = "Photino round trip ✓";
        const string page = """
            <script>
            window.external.receiveMessage(value => window.external.sendMessage(value));
            window.onload = () => window.external.sendMessage("ready");
            </script>
            <iframe src="//other.test/frame.html"></iframe>
            """;

        var checkNotifications = OperatingSystem.IsLinux() && IsNotifyInitialized() == 0;
        var window = new PhotinoWindow()
            .SetTemporaryFilesPath(SmokeProfile)
            .SetZoomEnabled(false)
            .SetMediaAutoplayEnabled(OperatingSystem.IsWindows())
            .SetLogVerbosity(0)
            .SetNotificationsEnabled(false)
            .SetMinSize(320, 200).SetMinWidth(360)
            .SetMaxSize(1280, 900).SetMaxHeight(800);
        if (window.MinSize != new Point(360, 200) || window.MaxSize != new Point(1280, 800))
            throw new InvalidOperationException("Updating one size limit changed the other dimension.");

        var lastSize = Size.Empty;
        var sizingVerified = !OperatingSystem.IsWindows();
        if (OperatingSystem.IsWindows())
        {
            window.SetHeight(360).SetWidth(520);
            window.RegisterSizeChangedHandler((_, size) => lastSize = size);
        }

        var title = "Photino window title longer than thirty-one characters ✓ — 日本語";
        window.SetTitle(title);
        const string scheme = "photino-test";
        window.WindowCreating += (_, _) =>
        {
            window.RegisterCustomSchemeHandler(scheme, (object sender, string name, string url, out string type) =>
            {
                type = "text/html";
                var uri = new Uri(url);
                var html = uri.Host == "localhost" ? page : uri.AbsolutePath == "/frame.html"
                    ? "<script>if(window.external?.sendMessage)window.external.sendMessage('frame');else window.webkit?.messageHandlers.photinointerop?.postMessage('frame')</script>"
                    : "<script>window.external.receiveMessage(m=>window.external.sendMessage(m));window.external.sendMessage('navigated')</script>";
                return new MemoryStream(Encoding.UTF8.GetBytes(html));
            });
            window.RegisterCustomSchemeHandler(scheme, (object sender, string name, string url, out string type) =>
            {
                type = null;
                return null;
            });
        };

        var iconsVerified = !OperatingSystem.IsWindows();
        var settingsStep = 0;
        var settingsVerified = true;
        ulong initialDocument = 0;
        bool staleDelivery = false;
        bool received = false;
        bool frameAccepted = false;
        bool navigationVerified = false;
        bool legacyReceived = false;
        window.RegisterWebMessageReceivedHandler((_, value) => legacyReceived |= value == message);
        window.RegisterWebMessageReceivedWithOriginHandler((_, args) =>
        {
            var sender = args.Origin;
            var value = args.Message;
            if (value == "frame")
                frameAccepted |= sender?.Host == "localhost";
            else if (value == "navigated")
            {
                navigationVerified = sender?.Host == "other.test";
                if (OperatingSystem.IsWindows())
                {
                    Photino_SendDocumentMessage_win32_v1(window.WindowHandle, initialDocument, "stale");
                    Photino_SendDocumentMessage_win32_v1(window.WindowHandle,
                        Photino_GetDocumentId_win32_v1(window.WindowHandle), "current");
                }
                else window.Close();
            }
            else if (value == "stale") staleDelivery = true;
            else if (value == "current") window.Close();
            else if (value == "ready")
            {
                if (OperatingSystem.IsWindows())
                {
                    // Each toggle must navigate again and preserve the other setting.
                    settingsVerified &= window.ContextMenuEnabled == (settingsStep is 0 or 3 or 4);
                    settingsVerified &= window.DevToolsEnabled == (settingsStep is 0 or 1 or 4);
                    if (settingsStep < 4)
                    {
                        if (settingsStep++ % 2 == 0)
                            window.SetContextMenuEnabled(!window.ContextMenuEnabled);
                        else
                            window.SetDevToolsEnabled(!window.DevToolsEnabled);
                        return;
                    }

                    iconsVerified = VerifyIconOwnership(window);
                    initialDocument = Photino_GetDocumentId_win32_v1(window.WindowHandle);
                    sizingVerified = !window.ZoomEnabled && HasWindowSize(window, 520, 360);

                    window.SetWidth(601);
                    sizingVerified &= HasWindowSize(window, 601, 360);
                    window.SetHeight(401);
                    sizingVerified &= HasWindowSize(window, 601, 401) && lastSize == window.Size;
                    window.SetMinSize(640, 420);
                    sizingVerified &= HasWindowSize(window, 640, 420);
                    window.SetMaxSize(680, 460).SetSize(800, 600);
                    sizingVerified &= HasWindowSize(window, 680, 460);
                }
                if (!window.SendWebMessageAsync(message).IsCompletedSuccessfully) throw new InvalidOperationException("Owner-thread send did not complete.");
            }
            else
            {
                received = value == message && window.Title == title &&
                    sender?.Scheme == scheme && sender.Host == "localhost";
                if (!received) Console.Error.WriteLine($"Unexpected message source '{sender}'.");
                window.Load(new Uri($"{scheme}://other.test/next.html"));
            }
        });

        window.WindowCreated += (_, _) =>
        {
            if (window.NotificationsEnabled || (checkNotifications && IsNotifyInitialized() != 0))
                throw new InvalidOperationException("Disabled notifications initialized the notification service.");
            window.SendNotification("Disabled", "This notification must not be displayed.");
            if (!OperatingSystem.IsWindows())
            {
                if (window.MediaAutoplayEnabled || window.ZoomEnabled)
                    throw new InvalidOperationException("Disabled autoplay or zoom was ignored at startup.");
                window.SetZoom(125);
                if (window.Zoom != 125) throw new InvalidOperationException("Disabled user zoom blocked programmatic zoom.");
                window.SetZoomEnabled(true);
                if (!window.ZoomEnabled) throw new InvalidOperationException("User zoom could not be enabled.");
                window.SetZoomEnabled(false);
                if (window.ZoomEnabled || window.Zoom != 125) throw new InvalidOperationException("Zoom changed while disabling user input.");
                window.SetZoom(100);
            }

            static Stream Missing(object sender, string name, string url, out string type)
            {
                type = null;
                return null;
            }

            window.RegisterCustomSchemeHandler(scheme, Missing);
            if (OperatingSystem.IsWindows()) window.RegisterCustomSchemeHandler("https", Missing);
            if (OperatingSystem.IsLinux())
            {
                window.RegisterCustomSchemeHandler("late-test", Missing);
                return;
            }

            try
            {
                window.RegisterCustomSchemeHandler("late-test", Missing);
            }
            catch (InvalidOperationException)
            {
                return;
            }

            throw new InvalidOperationException("An unsupported late scheme registration succeeded.");
        };

        using var timeout = new Timer(_ =>
        {
            Console.Error.WriteLine("Timed out waiting for the WebView message round trip.");
            Environment.Exit(1);
        }, null, TimeSpan.FromSeconds(45), Timeout.InfiniteTimeSpan);
        window.Load(new Uri($"{scheme}://localhost/index.html")).WaitForClose();
        if (!iconsVerified) throw new InvalidOperationException("Window icons were not replaced or USER objects accumulated.");
        if (!settingsVerified) throw new InvalidOperationException("Windows context menu or DevTools settings did not survive navigation.");
        if (!sizingVerified) throw new InvalidOperationException("Windows DPI sizing or zoom controls failed.");
        if (!received || !legacyReceived || frameAccepted || !navigationVerified || staleDelivery || (OperatingSystem.IsWindows() && initialDocument == 0))
            throw new InvalidOperationException("The WebView message or native window title did not round trip.");
        VerifyWebObjects(scheme);
        VerifyStartupFailure();
        VerifyChildLifetime();
        if (OperatingSystem.IsWindows())
        {
            VerifyAutoFillCompletion();
            VerifyChildStartupFailure();
            var invalid = new PhotinoWindow().Win32SetWebView2Path(Path.Combine(Path.GetTempPath(), Guid.NewGuid().ToString()));
            try
            {
                invalid.LoadRawString("<p>Invalid runtime</p>").WaitForClose();
                throw new InvalidOperationException("An invalid fixed runtime path should fail startup.");
            }
            catch (ApplicationException) { }
            finally { new PhotinoWindow().Win32SetWebView2Path(string.Empty); }
        }
        Console.WriteLine("Photino desktop smoke test passed.");
    }

    private static void VerifyStartupFailure()
    {
        var window = new PhotinoWindow().SetNotificationsEnabled(false);
        // Oversized NavigateToString fails in the asynchronous controller callback.
        if (OperatingSystem.IsWindows())
            window.SetTemporaryFilesPath(Path.Combine(AppContext.BaseDirectory, "InvalidDocument.WebView2")).LoadRawString(new string('x', 3 * 1024 * 1024));
        else
            window.SetBrowserControlInitParameters("{").LoadRawString("<p>Invalid preferences</p>");

        try
        {
            window.WaitForClose();
            throw new InvalidOperationException("The invalid startup request succeeded.");
        }
        catch (ApplicationException ex) when (OperatingSystem.IsWindows() ? ex.InnerException is ArgumentException : ex.InnerException?.Message.Contains("JSON object") == true)
        {
            // The next test must be able to open a fresh root window in this process.
        }
    }

    private static void VerifyWebObjects(string scheme)
    {
        var trusted = new Uri($"{scheme}://localhost/");
        var foreign = new Uri($"{scheme}://other.test/");
        int changes = 0;
        var window = new PhotinoWindow().SetNotificationsEnabled(false)
            .SetTemporaryFilesPath(SmokeProfile)
            .SetIgnoreCertificateErrorsEnabled(OperatingSystem.IsLinux())
            .RegisterWebObject(trusted, "counter", api =>
            {
                api.Method("read", () => changes);
                api.Method<int, int>("add", amount => changes += amount);
            });
        const string page = """
            <script type="module">
            import { app } from "./photino-objects.js";
            try {
                if (location.hostname === "localhost") {
                    const values = await Promise.all([app.counter.add(2), app.counter.add(3)]);
                    if (Math.max(...values) !== 5 || await app.counter.read() !== 5) throw Error("wrong result");
                    let rejected = false;
                    try { await app.counter.reset(); } catch { rejected = true; }
                    if (!rejected) throw Error("unregistered member accepted");
                    window.external.sendMessage("trusted-ok");
                } else {
                    let rejected = false;
                    try { await app.counter.add(100); } catch { rejected = true; }
                    window.external.sendMessage(rejected ? "foreign-denied" : "foreign-accepted");
                }
            } catch (error) { window.external.sendMessage(String(error)); }
            </script>
            """;
        window.RegisterCustomSchemeHandler(scheme, (object _, string _, string url, out string type) =>
        {
            if (new Uri(url).AbsolutePath == "/photino-objects.js")
            {
                type = "text/javascript";
                return File.OpenRead(Path.Combine(AppContext.BaseDirectory, "wwwroot", "photino-objects.js"));
            }
            type = "text/html";
            return new MemoryStream(Encoding.UTF8.GetBytes(page));
        });
        bool trustedPassed = false, foreignDenied = false;
        window.RegisterWebMessageReceivedWithOriginHandler((_, args) =>
        {
            if (args.Origin == trusted && args.Message == "trusted-ok")
            {
                trustedPassed = true;
                window.Load(foreign);
                return;
            }
            foreignDenied = args.Origin == foreign && args.Message == "foreign-denied";
            if (!foreignDenied) Console.Error.WriteLine(args.Message);
            window.Close();
        });
        window.Load(trusted).WaitForClose();
        if (!trustedPassed || !foreignDenied || changes != 5)
            throw new InvalidOperationException("Origin-scoped web object calls failed.");
    }

    private static string SmokeProfile => OperatingSystem.IsWindows() ? Path.Combine(AppContext.BaseDirectory, "Smoke.WebView2") : null;

    private static void VerifyAutoFillCompletion()
    {
        var window = new PhotinoWindow().SetNotificationsEnabled(false)
            .SetTemporaryFilesPath(Path.Combine(AppContext.BaseDirectory, "AutofillSmoke.WebView2"));
        Task clear = null;
        window.WebMessageReceived += (_, _) =>
        {
            clear = window.ClearBrowserAutoFillAsync();
            _ = clear.ContinueWith(_ => window.Close(), TaskScheduler.Default);
        };
        window.LoadRawString("<script>window.onload=()=>window.external.sendMessage('ready')</script>").WaitForClose();
        if (clear?.IsCompletedSuccessfully != true) throw new InvalidOperationException("WebView2 did not complete autofill clearing.", clear?.Exception);
    }

    private static void VerifyChildStartupFailure()
    {
        var root = new PhotinoWindow().SetNotificationsEnabled(false).SetTemporaryFilesPath(SmokeProfile);
        List<Exception> failures = [];
        root.WindowCreated += (_, _) =>
        {
            var child = Program.CreateChildWindow(root);
            child.CallbackFailed += (_, error) =>
            {
                failures.Add(error);
                root.Close();
            };
            child.LoadRawString(new string('x', 3 * 1024 * 1024)).WaitForClose();
        };
        root.LoadRawString("<p>Parent</p>").WaitForClose();
        if (failures.Count != 1 || failures[0] is not ArgumentException)
            throw new InvalidOperationException("Child startup did not report the WebView2 navigation error exactly once.");
    }

    private static void VerifyChildLifetime()
    {
        // Earlier tests use different WebView2 browser arguments.
        var root = new PhotinoWindow()
            .SetNotificationsEnabled(false)
            .SetTemporaryFilesPath(Path.Combine(AppContext.BaseDirectory, "ChildWindow.WebView2"))
            .SetUserAgent("Custom Photino User Agent");
        var childReceived = false;
        PhotinoWindow child = null;
        root.RegisterWebMessageReceivedHandler((_, _) =>
        {
            child = Program.CreateChildWindow(root);
            child.RegisterWebMessageReceivedHandler((_, _) =>
            {
                childReceived = true;
                child.Close();
                root.Close();
            });
            child.LoadRawString("<script>window.onload=()=>window.external.sendMessage('ready')</script>").WaitForClose();
            GC.Collect();
        });
        root.LoadRawString("<script>window.onload=()=>window.external.sendMessage('ready')</script>").WaitForClose();
        if (!childReceived) throw new InvalidOperationException("The child WebView callback was lost.");

        foreach (var closed in new[] { root, child })
        {
            try
            {
                closed.SetTitle("Closed");
                throw new InvalidOperationException("Closed window accepted configuration.");
            }
            catch (ObjectDisposedException) { }

            var rejected = Task.Run(() =>
            {
                try
                {
                    closed.Invoke(() => throw new InvalidOperationException("Dispatched after window destruction."));
                    return false;
                }
                catch (ObjectDisposedException)
                {
                    return true;
                }
            });

            if (!rejected.Wait(TimeSpan.FromSeconds(3)) || !rejected.Result) throw new InvalidOperationException("Closed window dispatch was not rejected.");
        }
    }

}
