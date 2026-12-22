// The web engine behind WebBrowser: uwpwebhost.exe (programs/uwpwebhost in Wine), a process of the computer's own
// architecture, over Wine's web engine. It draws pages in memory; their pictures come through named
// sections, everything else through its stdin and stdout (its main.c describes the messages; the numbers are the same).
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.IsolatedStorage;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using WinePogue.Phone;

namespace Microsoft.Phone.Controls
{
    internal static class WebEngine
    {
        enum Msg { Init = 1, Create, Destroy, Size, Navigate, NavigateString, Invoke, Eval, Answer, Wheel, Key, Char, Focus, Back, Forward, Script, Drawn, Touch, Cookies, Clear,
                   Question = 100, Navigated, Completed, Notify, Result, History, Frame, Open, Ready }
        public const int AskNavigate = 0, AskAlert = 1, AskConfirm = 2;
        public const string AppPrefix = "ms-local-stream://app/";
        internal const string UserAgent = "Mozilla/5.0 (compatible; MSIE 10.0; Windows Phone 8.0; Trident/6.0; IEMobile/10.0; ARM; Touch; NOKIA; Lumia 920)";

        static readonly object sync = new object();
        static readonly Dictionary<uint, WeakReference<WebBrowser>> views = new Dictionary<uint, WeakReference<WebBrowser>>();
        static readonly Dictionary<uint, (int hr, string text)> results = new Dictionary<uint, (int, string)>();
        static readonly Queue<Action> asked = new Queue<Action>();   // questions for the UI thread
        static readonly Dictionary<uint, TaskCompletionSource<(int, string)>> tasks = new Dictionary<uint, TaskCompletionSource<(int, string)>>();
        static bool? available;
        static bool? ready;
        static Stream toHost, fromHost;
        static uint lastView, lastRequest;
        static bool dead;

        /* the helper runs and found a web engine */
        public static bool Available
        {
            get
            {
                lock (sync)
                {
                    if (available == null) available = Start() && Ready();
                    return available.Value && !dead;
                }
            }
        }

        static bool Ready()
        {
            long until = Environment.TickCount64 + 15000;
            while (ready == null && !dead)
            {
                long left = until - Environment.TickCount64;
                if (left <= 0) { Log.Write("WebBrowser: the web engine does not answer"); return false; }
                Monitor.Wait(sync, (int)left);
            }
            if (ready == false) Log.Write("WebBrowser: there is no web engine (Electron) yet: pages stay empty");
            return ready == true;
        }

        /* the 64-bit one, whatever this process is */
        static string SystemFolder => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), Environment.Is64BitProcess ? "system32" : "sysnative");

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct STARTUPINFO
        {
            public int cb; public string lpReserved, lpDesktop, lpTitle;
            public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
            public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
        }
        [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr psa, IntPtr tsa, bool inherit, uint flags, IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
        [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32")] static extern IntPtr GetStdHandle(int n);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr OpenFileMappingW(uint access, bool inherit, string name);
        [DllImport("kernel32", SetLastError = true)] static extern IntPtr MapViewOfFile(IntPtr map, uint access, uint high, uint low, UIntPtr size);
        [DllImport("kernel32")] static extern bool UnmapViewOfFile(IntPtr p);

        static bool Start()
        {
            try
            {
                var toChild = new AnonymousPipeServerStream(PipeDirection.Out, HandleInheritability.Inheritable, 65536);
                var fromChild = new AnonymousPipeServerStream(PipeDirection.In, HandleInheritability.Inheritable, 65536);
                string exe = SystemFolder + @"\uwpwebhost.exe";
                var si = new STARTUPINFO
                {
                    // Wine's invisible window station: windows there are drawn in memory only, on a desktop of their own
                    lpDesktop = @"__wineservice_winstation\PogueWeb" + System.Diagnostics.Process.GetCurrentProcess().Id,
                    dwFlags = 0x100 /* STARTF_USESTDHANDLES */,
                    hStdInput = toChild.ClientSafePipeHandle.DangerousGetHandle(),
                    hStdOutput = fromChild.ClientSafePipeHandle.DangerousGetHandle(),
                    hStdError = GetStdHandle(-12),
                };
                si.cb = Marshal.SizeOf<STARTUPINFO>();
                bool ok = CreateProcessW(exe, new StringBuilder("uwpwebhost.exe"), IntPtr.Zero, IntPtr.Zero, true, 0, IntPtr.Zero, null, ref si, out var pi);
                int error = Marshal.GetLastWin32Error();
                toChild.DisposeLocalCopyOfClientHandle();
                fromChild.DisposeLocalCopyOfClientHandle();
                if (!ok) { Log.Write("WebBrowser: " + exe + " does not start: error " + error); return false; }
                CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
                toHost = toChild; fromHost = fromChild;
                new Thread(Read) { IsBackground = true, Name = "web engine" }.Start();
                Send(Msg.Init, 0, w => { Put(w, UserAgent); Put(w, StoreFolder()); Put(w, AppContext.BaseDirectory.TrimEnd('\\', '/')); });
                return true;
            }
            catch (Exception e) { Log.Write("WebBrowser: no web engine: " + e.Message); return false; }
        }

        static string StoreFolder()
        {
            try
            {
                using var store = IsolatedStorageFile.GetUserStoreForApplication();
                var root = typeof(IsolatedStorageFile).GetProperty("RootDirectory", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)?.GetValue(store) as string;
                return (root ?? "").TrimEnd('\\', '/');
            }
            catch (Exception e) { Log.Write("WebBrowser: no isolated storage: " + e.Message); return ""; }
        }

        /* ---- messages ---- */

        static void Put(BinaryWriter w, string s) { s ??= ""; w.Write(s.Length); w.Write(MemoryMarshal.AsBytes(s.AsSpan()).ToArray()); }
        static string Text(BinaryReader r) { int n = r.ReadInt32(); return Encoding.Unicode.GetString(r.ReadBytes(n * 2)); }

        static readonly object writing = new object();
        static void Send(Msg type, uint view, Action<BinaryWriter> data = null)
        {
            if (dead) return;
            var m = new MemoryStream();
            var w = new BinaryWriter(m);
            w.Write(0); w.Write((int)type); w.Write(view);
            data?.Invoke(w);
            w.Flush();
            var b = m.ToArray();
            BitConverter.TryWriteBytes(b, b.Length - 12);
            try { lock (writing) { toHost.Write(b, 0, b.Length); toHost.Flush(); } }
            catch (IOException) { Died(); }
        }

        static void Died()
        {
            lock (sync)
            {
                if (!dead) Log.Write("WebBrowser: the web engine ended");
                dead = true;
                foreach (var task in tasks.Values) task.TrySetResult((unchecked((int)0x80004005), ""));
                tasks.Clear();
                Monitor.PulseAll(sync);
            }
        }

        static byte[] Exactly(int n)
        {
            var b = new byte[n];
            for (int at = 0; at < n;)
            {
                int got = fromHost.Read(b, at, n - at);
                if (got <= 0) throw new EndOfStreamException();
                at += got;
            }
            return b;
        }

        static void Read()
        {
            try
            {
                for (;;)
                {
                    var h = Exactly(12);
                    int size = BitConverter.ToInt32(h, 0);
                    var type = (Msg)BitConverter.ToInt32(h, 4);
                    uint id = BitConverter.ToUInt32(h, 8);
                    var r = new BinaryReader(new MemoryStream(Exactly(size)));
                    if (type == Msg.Result)
                    {
                        uint request = r.ReadUInt32(); int hr = r.ReadInt32(); var text = Text(r);
                        TaskCompletionSource<(int, string)> task;
                        lock (sync) { if (!tasks.Remove(request, out task)) { results[request] = (hr, text); Monitor.PulseAll(sync); } }
                        task?.TrySetResult((hr, text));
                        continue;
                    }
                    if (type == Msg.Ready) { lock (sync) { ready = r.ReadInt32() != 0; Monitor.PulseAll(sync); } continue; }
                    WebBrowser view = null;
                    lock (sync) if (views.TryGetValue(id, out var weak)) weak.TryGetTarget(out view);
                    if (type == Msg.Question)
                    {
                        uint question = r.ReadUInt32(); int kind = r.ReadInt32(); var text = Text(r);
                        Action<bool> answer = yes => Send(Msg.Answer, id, w => { w.Write(question); w.Write(yes ? 1 : 0); });
                        if (view == null) { answer(kind == AskNavigate); continue; }
                        // on the UI thread: with its queue, or at once while it waits for a script's result
                        Ask(view, () => view.Asked(kind, text, answer));
                        continue;
                    }
                    if (view == null) continue;
                    switch (type)
                    {
                        case Msg.Navigated: { var u = Text(r); Later(view, () => view.PageNavigated(u)); break; }
                        case Msg.Completed: { var u = Text(r); bool ok = r.ReadInt32() != 0; int status = r.ReadInt32(); Later(view, () => view.PageCompleted(u, ok, status)); break; }
                        case Msg.Notify: { var t = Text(r); Later(view, () => view.PageNotify(t)); break; }
                        case Msg.History: { bool b = r.ReadInt32() != 0, f = r.ReadInt32() != 0; Later(view, () => view.PageHistory(b, f)); break; }
                        case Msg.Open: { var u = Text(r); Later(view, () => view.OpenOutside(u)); break; }
                        case Msg.Frame: { int w = r.ReadInt32(), hh = r.ReadInt32(); var name = Text(r); view.PageFrame(w, hh, name); break; }
                    }
                }
            }
            catch (Exception e) when (e is IOException || e is ObjectDisposedException) { }
            Died();
        }

        static void Later(WebBrowser view, Action a) => view.Dispatcher.BeginInvoke(a);
        static void Ask(WebBrowser view, Action a)
        {
            lock (sync) { asked.Enqueue(a); Monitor.PulseAll(sync); }
            view.Dispatcher.BeginInvoke(() => AnswerAll());
        }
        static void AnswerAll()
        {
            for (;;)
            {
                Action a;
                lock (sync) { if (asked.Count == 0) return; a = asked.Dequeue(); }
                a();
            }
        }

        /* whether the UI thread is waiting for a script: a dialog can't be shown then */
        public static bool Waiting;

        /* the UI thread waits for a script's result, answering what the page asks meanwhile */
        static (int hr, string text) Wait(uint request)
        {
            bool was = Waiting;
            Waiting = true;
            try
            {
                for (;;)
                {
                    lock (sync)
                    {
                        while (!results.ContainsKey(request) && asked.Count == 0 && !dead) Monitor.Wait(sync);
                        if (results.Remove(request, out var result)) return result;
                        if (dead) return (unchecked((int)0x80004005), "");
                    }
                    AnswerAll();
                }
            }
            finally { Waiting = was; }
        }

        /* ---- what the control does ---- */

        public static uint Create(WebBrowser b, int width, int height, bool scripts)
        {
            uint id;
            lock (sync) { id = ++lastView; views[id] = new WeakReference<WebBrowser>(b); }
            Send(Msg.Create, id, w => { w.Write(width); w.Write(height); w.Write(scripts ? 1 : 0); });
            return id;
        }
        public static void Destroy(uint id) { lock (sync) views.Remove(id); Send(Msg.Destroy, id); }
        public static void Size(uint id, int width, int height) => Send(Msg.Size, id, w => { w.Write(width); w.Write(height); });
        public static void Navigate(uint id, string url, string headers, byte[] post)
            => Send(Msg.Navigate, id, w => { Put(w, url); Put(w, headers); w.Write(post?.Length ?? 0); if (post != null) w.Write(post); });
        public static void NavigateString(uint id, string html) => Send(Msg.NavigateString, id, w => Put(w, html));
        public static (int hr, string text) Invoke(uint id, string name, string[] args)
        {
            uint request = ++lastRequest;
            Send(Msg.Invoke, id, w => { w.Write(request); Put(w, name); w.Write(args.Length); foreach (var a in args) Put(w, a); });
            return Wait(request);
        }
        public static (int hr, string text) Eval(uint id, string script)
        {
            uint request = ++lastRequest;
            Send(Msg.Eval, id, w => { w.Write(request); Put(w, script); });
            return Wait(request);
        }
        public static void Touch(uint id, ICollection<KeyValuePair<int, System.Windows.Point>> down)
            => Send(Msg.Touch, id, w => { w.Write(down.Count); foreach (var p in down) { w.Write(p.Key); w.Write((int)p.Value.X); w.Write((int)p.Value.Y); } });
        public static void Wheel(uint id, double x, double y, int delta, bool pinch)
            => Send(Msg.Wheel, id, w => { w.Write((int)x); w.Write((int)y); w.Write(delta); w.Write(pinch ? 1 : 0); });
        public static string Cookies(uint id, string url)
        {
            uint request = ++lastRequest;
            Send(Msg.Cookies, id, w => { w.Write(request); Put(w, url); });
            return Wait(request).text;
        }
        public const int AllCookies = 1, Cache = 0x100;   // UWPWEB_DATA_*
        public static Task Clear(uint id, int kinds)
        {
            uint request = ++lastRequest;
            var task = new TaskCompletionSource<(int, string)>(TaskCreationOptions.RunContinuationsAsynchronously);
            lock (sync) { if (dead) return Task.CompletedTask; tasks[request] = task; }
            Send(Msg.Clear, id, w => { w.Write(request); w.Write(kinds); });
            return task.Task;
        }
        public static void Key(uint id, int vk, bool down) => Send(Msg.Key, id, w => { w.Write(vk); w.Write(down ? 1 : 0); });
        public static void Char(uint id, char c) => Send(Msg.Char, id, w => w.Write((int)c));
        public static void Focus(uint id) => Send(Msg.Focus, id);
        public static void Back(uint id) => Send(Msg.Back, id);
        public static void Forward(uint id) => Send(Msg.Forward, id);
        public static void Script(uint id, bool enabled) => Send(Msg.Script, id, w => w.Write(enabled ? 1 : 0));
        public static void Drawn(uint id) => Send(Msg.Drawn, id);

        /* a page's picture out of its section; false when that is gone (the page has another size by now) */
        public static bool Copy(string section, Bitmap to)
        {
            var map = OpenFileMappingW(4 /* FILE_MAP_READ */, false, section);
            if (map == IntPtr.Zero) return false;
            var p = MapViewOfFile(map, 4, 0, 0, UIntPtr.Zero);
            if (p != IntPtr.Zero) { Marshal.Copy(p, to.Pixels, 0, to.Pixels.Length); UnmapViewOfFile(p); }
            CloseHandle(map);
            return p != IntPtr.Zero;
        }
    }
}
