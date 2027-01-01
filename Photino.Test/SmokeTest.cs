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

    public static void VerifyDialogDemo()
    {
        var window = new PhotinoWindow().SetTemporaryFilesPath(SmokeProfile).SetNotificationsEnabled(false).SetMediaStreamEnabled(false);
        var html = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "wwwroot", "main.html"));
        const string probe = """
            <script>
            let step = 0;
            window.external.receiveMessage(message => {
                if (!message.startsWith('browser-settings|')) return;
                const toggle = document.getElementById('dialogToggle');
                if (toggle.disabled || toggle.getAttribute('aria-pressed') !== String(step === 1))
                    return window.external.sendMessage('Unexpected toggle state');
                if (step === 1) {
                    for (const [id, expected] of [['demoAlert', 'Alert dismissed by C#.'], ['demoConfirm', 'confirm() returned true'],
                        ['demoPrompt', 'prompt() returned "Hello, Photino from C#!"']]) {
                        document.getElementById(id).click();
                        if (document.getElementById('dialogResult').textContent !== expected)
                            return window.external.sendMessage('Unexpected result for ' + id + ': ' + document.getElementById('dialogResult').textContent);
                    }
                }
                if (++step === 3) window.external.sendMessage('passed');
                else toggle.click();
            });
            </script>
            """;

        using var timeout = new Timer(_ => Environment.Exit(1), null, TimeSpan.FromSeconds(45), Timeout.InfiniteTimeSpan);
        var page = html.Replace("</body>", probe + "</body>");
        var toggles = 0;
        string result = null;
        window.WebMessageReceived += (_, message) =>
        {
            if (message == "browser-settings") Program.SendBrowserSettings(window);
            else if (message == "toggle-dialog-demo")
            {
                toggles++;
                Program.ToggleDialogDemo(window, () => window.LoadRawString(page.Replace("let step = 0;", $"let step = {toggles};")));
            }
            else
            {
                result = message;
                window.Close();
            }
        };

        window.LoadRawString(page).WaitForClose();
        if (result != "passed" || toggles != 2) throw new InvalidOperationException(result ?? "Dialog demo closed early.");
        Console.WriteLine("Dialog demo passed.");
    }

    public static void RunInputDialogs()
    {
        const string page = """
            <meta charset="utf-8"><script>
            alert("notice");
            const answers = [confirm("yes"), confirm("no"), prompt("value", "seed"), prompt("empty"), prompt("cancel")];
            window.external.sendMessage(JSON.stringify(answers));
            </script>
            """;
        var window = new PhotinoWindow().SetNotificationsEnabled(false).SetTemporaryFilesPath(SmokeProfile);
        if (!window.Capabilities.SupportsInputDialogInterception) throw new InvalidOperationException("Missing input dialog support.");

        using var timeout = new Timer(_ => Environment.Exit(1), null, TimeSpan.FromSeconds(45), Timeout.InfiniteTimeSpan);
        var calls = 0;
        string result = null;
        window.RegisterInputDialogRequestedHandler((_, e) =>
        {
            calls++;
            if (e.Message == "notice")
            {
                var handler = window.InputDialogRequestedHandler;
                window.InputDialogRequestedHandler = null;
                window.InputDialogRequested += handler;
            }

            if (e is ConfirmInputDialogEventArgs confirm) confirm.SetDialogConfirmation(e.Message == "yes");
            else if (e is PromptInputDialogEventArgs prompt && e.Message != "cancel")
                prompt.SetDialogInput(e.Message == "empty" ? string.Empty : prompt.DefaultInput + " ✓");
            else e.DismissDialog();
        });

        window.RegisterWebMessageReceivedHandler((_, message) =>
        {
            result = message;
            window.InputDialogRequestedHandler = null;
            window.Close();
        });
        window.LoadRawString(page).WaitForClose();

        if (calls != 6 || result != """[true,false,"seed ✓","",null]""") throw new InvalidOperationException($"Unexpected dialog results ({calls} callbacks): {result}");
        Console.WriteLine("Input dialog test passed.");
    }

    public static void RunMessageStress()
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("This test exercises Windows message dispatch.");

        const int batches = 1000;
        const int batchSize = 100;
        const int sampleInterval = 10000;
        List<(long PrivateBytes, int Handles, uint Gdi, uint User)> samples = [];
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

            if (received % sampleInterval == 0)
            {
                process.Refresh();
                var gdi = GetGuiResources(process.Handle, 0);
                var user = GetGuiResources(process.Handle, 1);
                if (received > 0) samples.Add((process.PrivateMemorySize64, process.HandleCount, gdi, user));
                Console.WriteLine($"{received} replies, {process.PrivateMemorySize64 / 1024} KiB private, {GC.GetTotalMemory(false) / 1024} KiB managed, {process.HandleCount} handles, {gdi} GDI, {user} USER.");
            }

            if (received == batches * batchSize)
            {
                window.Close();
                return;
            }

            var batch = received / batchSize;
            Task.Run(async () =>
            {
                try
                {
                    if (batch == 0) VerifyConcurrentDispatch(window, uiThread);

                    for (var i = 0; i < batchSize; i++)
                        if (batch % 2 == 0) window.SendWebMessage(payload);
                        else await window.SendWebMessageAsync(payload);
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
        if (samples.Count != batches * batchSize / sampleInterval) throw new InvalidOperationException("Missing resource measurements.");

        // Compare three early and three late samples after startup. One transient spike should not fail the test.
        static long Median(IEnumerable<long> values) => values.Order().ElementAt(1);

        void CheckGrowth(string resource, Func<(long PrivateBytes, int Handles, uint Gdi, uint User), long> select, long limit)
        {
            var early = Median(samples.Take(3).Select(select));
            var late = Median(samples.TakeLast(3).Select(select));
            if (late - early > limit) throw new InvalidOperationException($"Excessive {resource} growth from {early} to {late} (limit {limit}).");
        }

        CheckGrowth("host private bytes", s => s.PrivateBytes, 32L * 1024 * 1024);
        CheckGrowth("process handles", s => s.Handles, 64);
        CheckGrowth("GDI objects", s => s.Gdi, 16);
        CheckGrowth("USER objects", s => s.User, 16);
        VerifyCloseDuringResize();
        Console.WriteLine("Windows message stress test passed.");
    }

    private static void VerifyCloseDuringResize()
    {
        const uint wmSize = 0x0005;
        const uint wmClose = 0x0010;
        var window = new PhotinoWindow().SetNotificationsEnabled(false).SetTemporaryFilesPath(SmokeProfile);
        var closing = false;
        var lateRestore = false;
        window.WindowCreated += (_, _) =>
        {
            var hwnd = window.WindowHandle;
            window.WindowRestored += (_, _) => lateRestore |= closing;
            window.WindowSizeChanged += (_, _) =>
            {
                if (closing) return;
                closing = true;
                SendWindowMessage(hwnd, wmClose, IntPtr.Zero, IntPtr.Zero);
            };
            SendWindowMessage(hwnd, wmSize, IntPtr.Zero, IntPtr.Zero);
        };

        window.LoadRawString("<p>Close during resize</p>").WaitForClose();
        if (!closing || lateRestore) throw new InvalidOperationException("Unexpected callback sequence when closing during resize.");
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
    private static extern IntPtr SendWindowMessage(IntPtr window, uint message, IntPtr kind, IntPtr unused);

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
            var small = SendWindowMessage(handle, getIcon, IntPtr.Zero, IntPtr.Zero);
            var large = SendWindowMessage(handle, getIcon, new IntPtr(1), IntPtr.Zero);
            window.SetIconFile(index % 2 == 0 ? second : first);
            if (small == IntPtr.Zero || large == IntPtr.Zero) return false;
            if (small == SendWindowMessage(handle, getIcon, IntPtr.Zero, IntPtr.Zero) || large == SendWindowMessage(handle, getIcon, new IntPtr(1), IntPtr.Zero)) return false;
        }

        var after = GetGuiResources(new IntPtr(-1), userObjects);
        Console.WriteLine($"USER objects across 100 icon changes {before} -> {after}");
        return before > 0 && after > 0 && after <= before + 4;
    }

    [DllImport("user32.dll", EntryPoint = "SendMessageW")]
    private static extern IntPtr QueryScaledSize(IntPtr window, uint message, IntPtr dpi, [In, Out] int[] dimensions);

    private static bool VerifyDpiTransition(PhotinoWindow window)
    {
        const uint wmGetDpiScaledSize = 0x02E4;
        var dpi = (int)window.ScreenDpi;
        var target = dpi == 192 ? 144 : 192;
        var pending = new[] { (601 * dpi + 48) / 96, (501 * dpi + 48) / 96 };
        return QueryScaledSize(window.WindowHandle, wmGetDpiScaledSize, new IntPtr(target), pending) != IntPtr.Zero
            && pending[0] == 640 * target / 96 && pending[1] == 460 * target / 96
            && HasWindowSize(window, 680, 460);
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

    [DllImport("libgtk-3.so.0", EntryPoint = "gtk_widget_get_scale_factor")]
    private static extern int GetGtkScale(IntPtr widget);

    [DllImport("user32.dll")]
    private static extern IntPtr GetDC(IntPtr hwnd);

    [DllImport("user32.dll")]
    private static extern int ReleaseDC(IntPtr hwnd, IntPtr dc);

    [DllImport("user32.dll")]
    private static extern bool SetWindowPos(IntPtr hwnd, IntPtr after, int x, int y, int width, int height, uint flags);

    [DllImport("gdi32.dll")]
    private static extern uint GetPixel(IntPtr dc, int x, int y);

    // Opt in on an unobstructed Windows desktop. Read only pixels inside the two test windows.
    public static void VerifyTransparencyPixels()
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException();
        const string ready = "<script>window.onload=()=>window.external.sendMessage('ready')</script>";
        using var timeout = new Timer(_ => Environment.Exit(1), null, TimeSpan.FromSeconds(30), Timeout.InfiniteTimeSpan);
        var back = new PhotinoWindow().SetTemporaryFilesPath(SmokeProfile).SetNotificationsEnabled(false);
        Task verification = null;
        back.WebMessageReceived += (_, _) =>
        {
            var front = Program.CreateChildWindow(back);
            front.WebMessageReceived += (_, _) =>
            {
                const uint show = 0x0040;
                var topmost = new IntPtr(-1);
                if (!SetWindowPos(back.NativeWindowHandle, topmost, 100, 100, 600, 480, show) ||
                    !SetWindowPos(front.NativeWindowHandle, topmost, 200, 200, 360, 290, show))
                    throw new InvalidOperationException("Could not position the test windows.");

                verification = Task.Run(async () =>
                {
                    try
                    {
                        foreach (var transparent in new[] { false, true, false })
                        {
                            front.SetTransparent(transparent);
                            var matched = false;
                            for (var attempt = 0; attempt < 20 && !matched; attempt++)
                            {
                                await Task.Delay(100);
                                front.Invoke(() => matched = CheckPixels(transparent));
                            }

                            if (!matched) throw new InvalidOperationException($"Unexpected pixels with transparency set to {transparent}.");
                        }
                    }
                    finally
                    {
                        front.Close();
                        back.Close();
                    }
                });
            };
            front.LoadRawString("<style>html,body{background:transparent;margin:0}aside{background:red;width:25vw;height:100vh}</style><aside></aside>" + ready).WaitForClose();
        };
        back.LoadRawString("<div style='position:fixed;inset:0;background:lime'></div>" + ready).WaitForClose();
        if (verification == null) throw new InvalidOperationException("Test windows did not load.");
        verification.GetAwaiter().GetResult();
        Console.WriteLine("Windows transparency pixel test passed.");
    }

    private static bool CheckPixels(bool transparent)
    {
        var dc = GetDC(IntPtr.Zero);
        try
        {
            const uint green = 0x00FF00;
            const uint red = 0x0000FF;
            const uint white = 0xFFFFFF;
            return GetPixel(dc, 140, 340) == green && GetPixel(dc, 245, 345) == red && GetPixel(dc, 380, 345) == (transparent ? green : white);
        }
        finally
        {
            ReleaseDC(IntPtr.Zero, dc);
        }
    }

    private static void VerifyWindowIntegration(PhotinoWindow window)
    {
        var features = window.Capabilities;
        if (!features.SupportsNativeWindowHandle || !features.SupportsDisplayScaleFactor || !features.SupportsUserZoomControl ||
            !features.SupportsMenus || !features.SupportsNotificationControl || !features.SupportsWindowFocus || !features.SupportsMediaAutoplayControl ||
            !features.SupportsWebObjects || !features.SupportsSmoothScrollingControl)
            throw new InvalidOperationException("Missing live window capabilities.");

        if (features.SupportsBrowserProfiles != PhotinoWindow.SupportsBrowserProfiles ||
            features.SupportsBrowserAutoFillClearing != OperatingSystem.IsWindows() ||
            features.SupportsRuntimeCustomSchemes != OperatingSystem.IsLinux() ||
            features.SupportsApplicationIcon != OperatingSystem.IsMacOS() ||
            features.SmoothScrollingSupport != (OperatingSystem.IsMacOS() ? PhotinoSmoothScrollingSupport.CssOnly : PhotinoSmoothScrollingSupport.Native))
            throw new InvalidOperationException("Incorrect platform capabilities.");

        var handle = window.NativeWindowHandle;
        var scale = window.DisplayScaleFactor;
        if (handle == IntPtr.Zero || !double.IsFinite(scale) || scale <= 0)
            throw new InvalidOperationException("Invalid native window or backing scale.");
        if (OperatingSystem.IsWindows() && (handle != window.WindowHandle || scale != window.ScreenDpi / 96d))
            throw new InvalidOperationException("Windows handle or DPI scale mismatch.");
        if (OperatingSystem.IsLinux() && GetGtkScale(handle) != scale)
            throw new InvalidOperationException("GTK window scale mismatch.");
        if (OperatingSystem.IsMacOS())
        {
            var documentIcon = window.IconFile;
            window.SetMacApplicationIcon("wwwroot/test-check.png");
            window.SetMacApplicationIcon(null);
            if (window.IconFile != documentIcon) throw new InvalidOperationException("Dock icon replaced the document icon.");
        }

        if (OperatingSystem.IsLinux()) return;
        if (!features.SupportsRuntimeTransparency) throw new InvalidOperationException("Expected runtime transparency support.");
        if (window.Transparent) throw new InvalidOperationException("Window should start opaque.");
        for (var i = 0; i < 3; i++)
        {
            window.SetTransparent(true);
            if (!window.Transparent) throw new InvalidOperationException("Failed to enable transparency.");
            window.SetTransparent(false);
            if (window.Transparent || window.NativeWindowHandle != handle)
                throw new InvalidOperationException("Restoring opacity changed the window.");
        }
    }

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

        if (!window.Capabilities.SupportsUserZoomControl || !window.Capabilities.SupportsNotificationControl ||
            !window.Capabilities.SupportsNativeWindowHandle || window.Capabilities.SupportsBrowserProfiles != PhotinoWindow.SupportsBrowserProfiles)
            throw new InvalidOperationException("Startup capabilities depend on enabled settings or window creation.");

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
                    sizingVerified &= VerifyDpiTransition(window);
                }
                VerifyWindowIntegration(window);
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
        VerifySampleControls();
        VerifyWebObjects(scheme);
        VerifyBrowserProfiles(scheme);
        VerifyStartupFailure();
        if (OperatingSystem.IsLinux()) VerifyLinuxSoftwareRendering();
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

    private static void VerifyLinuxSoftwareRendering()
    {
        var window = new PhotinoWindow().SetNotificationsEnabled(false)
            .SetBrowserControlInitParameters("""{"hardware-acceleration-policy":"never"}""");
        window.RegisterCustomSchemeHandler("app", (object _, string _, string _, out string type) =>
        {
            type = "text/html";
            return new MemoryStream("<script>window.onload=()=>window.external.sendMessage('loaded')</script>"u8.ToArray());
        });

        var loaded = false;
        window.WebMessageReceived += (_, message) =>
        {
            loaded = message == "loaded";
            window.Close();
        };

        window.Load(new Uri("app://localhost/")).WaitForClose();
        if (!loaded) throw new InvalidOperationException("WebKit did not load the custom scheme with software rendering requested.");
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

    private static void VerifySampleControls()
    {
        var window = new PhotinoWindow().SetTemporaryFilesPath(Path.Combine(AppContext.BaseDirectory, "Controls.WebView2"))
            .SetNotificationsEnabled(false).SetMediaStreamEnabled(false).SetZoomEnabled(false);
        var html = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "wwwroot", "main.html"));
        const string probe = """
            <script>
            window.external.receiveMessage(message => {
                if (!message.startsWith('browser-settings|')) return;
                const enabled = feature => !document.querySelector('[data-feature="' + feature + '"]').disabled;
                const states = ['transparency', 'menus', 'notifications', 'autofill'].map(enabled);
                states.push(!document.getElementById('startbutton').disabled);
                states.push(!document.querySelector('[onclick="ZoomIn()"]').disabled);
                states.push([...document.querySelectorAll('button[data-feature]:disabled')].every(button => button.title.length > 0));
                window.external.sendMessage(states.join('|'));
            });
            </script>
            """;
        var page = html.Replace("</body>", probe + "</body>");
        var reports = 0;
        string failure = null;
        window.WebMessageReceived += (_, message) =>
        {
            if (message == "browser-settings")
            {
                Program.SendBrowserSettings(window);
                return;
            }

            var caps = window.Capabilities;
            var expected = reports % 2 == 0
                ? $"{caps.SupportsRuntimeTransparency}|{caps.SupportsMenus}|False|{caps.SupportsBrowserAutoFillClearing}|False|True|True"
                : "False|False|False|False|False|True|True";
            if (!string.Equals(message, expected, StringComparison.OrdinalIgnoreCase))
            {
                failure = $"Expected {expected}, received {message}.";
                window.Close();
                return;
            }

            reports++;
            if (reports == 2)
                window.LoadRawString(page);
            else if (reports == 4)
                window.Close();
            else
                window.SendWebMessage("browser-settings|True|True|{}");
        };

        window.LoadRawString(page).WaitForClose();
        if (reports != 4) throw new InvalidOperationException($"Sample control checks failed. {failure}");
    }

    private static void VerifyBrowserProfiles(string scheme)
    {
        if (!PhotinoWindow.SupportsBrowserProfiles)
        {
            if (OperatingSystem.IsMacOS() && !OperatingSystem.IsMacOSVersionAtLeast(14)) return;
            throw new InvalidOperationException("Missing native profile support.");
        }

        var token = Guid.NewGuid().ToString("N");
        var prefix = $"Photino.Test.{RuntimeInformation.ProcessArchitecture}.";
        foreach (var (profile, action, expected) in new[] { ("A", "write", token), ("B", "read", "missing"), ("A", "remove", token) })
        {
            string response = null;
            var window = new PhotinoWindow().SetNotificationsEnabled(false).SetBrowserProfile(prefix + profile).SetSmoothScrollingEnabled(false);
            window.WindowCreated += (_, _) =>
            {
                if (window.SmoothScrollingEnabled) throw new InvalidOperationException("Smooth scrolling remained enabled.");
                if (!OperatingSystem.IsWindows())
                {
                    var cleared = window.TryClearBrowserAutoFillAsync();
                    if (!cleared.IsCompletedSuccessfully || cleared.Result)
                        throw new InvalidOperationException("WebKit incorrectly claimed selective autofill clearing.");
                }

                try
                {
                    window.SetBrowserProfile("late-profile");
                }
                catch (InvalidOperationException)
                {
                    return;
                }

                throw new InvalidOperationException("Profile selection succeeded after startup.");
            };
            var html = $$"""
                <style>html { scroll-behavior: smooth }</style>
                <script>
                window.onload = () => {
                    try {
                        const key = "{{token}}";
                        if ("{{action}}" === "write") localStorage.setItem(key, key);
                        const result = localStorage.getItem(key) || "missing";
                        if ("{{action}}" === "remove") localStorage.removeItem(key);
                        const css = getComputedStyle(document.documentElement).scrollBehavior;
                        window.external.sendMessage(result + ":" + css);
                    } catch (error) { window.external.sendMessage(String(error)); }
                };
                </script>
                """;
            window.RegisterCustomSchemeHandler(scheme, (object _, string _, string _, out string type) =>
            {
                type = "text/html";
                return new MemoryStream(Encoding.UTF8.GetBytes(html));
            });
            window.WebMessageReceived += (_, message) =>
            {
                response = message;
                window.Close();
            };
            window.Load(new Uri($"{scheme}://localhost/profile.html")).WaitForClose();
            if (response?.StartsWith(expected + ":", StringComparison.Ordinal) != true ||
                (OperatingSystem.IsMacOS() && response != expected + ":auto"))
                throw new InvalidOperationException($"Profile {profile} {action} failed with {response}.");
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
                api.Method<string, string>("echo", value => value);
                api.Method<int, int>("add", amount => changes += amount);
            });
        const string page = """
            <script type="module">
            import { app } from "./photino-objects.js";
            try {
                if (location.hostname === "localhost") {
                    const values = await Promise.all([app.counter.add(2), app.counter.add(3)]);
                    if (Math.max(...values) !== 5 || await app.counter.read() !== 5) throw Error("wrong result");
                    const text = "Caf\u00e9 \u6771\u4eac \ud83d\ude80 \"quoted\" \\ path";
                    if (await app.counter.echo(text) !== text) throw Error("Unicode web object round trip failed");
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

    private static async Task VerifySelectiveClear(PhotinoWindow window)
    {
        if (!PhotinoWindow.SupportsBrowserAutoFillClearing || !await window.TryClearBrowserAutoFillAsync())
            throw new InvalidOperationException("WebView2 autofill clearing unavailable.");
    }

    private static void VerifyAutoFillCompletion()
    {
        var window = new PhotinoWindow().SetNotificationsEnabled(false)
            .SetTemporaryFilesPath(Path.Combine(AppContext.BaseDirectory, "AutofillSmoke.WebView2"));
        Task clear = null;
        window.WebMessageReceived += (_, _) =>
        {
            clear = VerifySelectiveClear(window);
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
            if (!OperatingSystem.IsLinux()) child.SetTransparent(true);
            child.RegisterWebMessageReceivedHandler((_, _) =>
            {
                childReceived = child.NativeWindowHandle != root.NativeWindowHandle && (OperatingSystem.IsLinux() || child.Transparent);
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

            try
            {
                _ = closed.Capabilities;
                throw new InvalidOperationException("Closed window returned live capabilities.");
            }
            catch (ObjectDisposedException) { }

            try
            {
                _ = closed.NativeWindowHandle;
                throw new InvalidOperationException("Closed window returned a native handle.");
            }
            catch (ObjectDisposedException) { }

            try
            {
                _ = closed.DisplayScaleFactor;
                throw new InvalidOperationException("Closed window returned a scale.");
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
