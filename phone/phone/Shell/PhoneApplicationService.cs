// The app's lifetime on the phone: launched, deactivated when its window is hidden or suspended, activated again
// (its instance kept), closing when it ends.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using WinePogue.Phone;

namespace Microsoft.Phone.Shell
{
    public partial class PhoneApplicationService : System.Windows.IApplicationService
    {
        static PhoneApplicationService current;
        readonly Dictionary<string, object> state = new Dictionary<string, object>();
        bool started, deactivated, closed;

        public PhoneApplicationService()
        {
            if (current == null) current = this;
        }
        public static PhoneApplicationService Current => current ??= Started(new PhoneApplicationService());
        static PhoneApplicationService Started(PhoneApplicationService s) { s.Hook(); return s; }

        public IdleDetectionMode UserIdleDetectionMode { get; set; } = IdleDetectionMode.Enabled;
        public IdleDetectionMode ApplicationIdleDetectionMode { get; set; } = IdleDetectionMode.Enabled;
        public IDictionary<string, object> State => state;
        public StartupMode StartupMode { get; private set; } = StartupMode.Launch;

        public event EventHandler<LaunchingEventArgs> Launching;
        public event EventHandler<ActivatedEventArgs> Activated;
        public event EventHandler<DeactivatedEventArgs> Deactivated;
        public event EventHandler<RunningInBackgroundEventArgs> RunningInBackground;
        public event EventHandler<ClosingEventArgs> Closing;

        public virtual void StartService(System.Windows.ApplicationServiceContext context) { current = this; Hook(); }
        public virtual void StopService() { }

        void Hook()
        {
            if (started) return;
            started = true;
            try
            {
                Windows.ApplicationModel.Core.CoreApplication.Suspending += (s, e) => RaiseDeactivated();
                Windows.ApplicationModel.Core.CoreApplication.Resuming += (s, e) => RaiseActivated();
                Windows.ApplicationModel.Core.CoreApplication.Exiting += (s, e) => RaiseClosing();
            }
            catch (Exception e) { Log.Write("PhoneApplicationService: no lifetime events: " + e.Message); }
        }

        /* the app has started (the Silverlight application or the XNA game): Launching */
        internal void RaiseLaunching()
        {
            Hook();
            try { Launching?.Invoke(this, new LaunchingEventArgs()); }
            catch (Exception e) { Log.Write("Launching: " + e); throw; }
        }
        internal void RaiseDeactivated()
        {
            if (deactivated) return;
            deactivated = true;
            Deactivated?.Invoke(this, new DeactivatedEventArgs(DeactivationReason.ApplicationAction));
        }
        internal void RaiseActivated()
        {
            if (!deactivated) return;
            deactivated = false;
            StartupMode = StartupMode.Activate;
            Activated?.Invoke(this, new ActivatedEventArgs(true));
        }
        /* once, by whichever comes first: CoreApplication's Exiting or the end of the app's run */
        internal void RaiseClosing()
        {
            if (closed) return;
            closed = true;
            if (Closing == null) return;
            ClosingCrash.Watch();
            Closing(this, new ClosingEventArgs());
        }
        internal static PhoneApplicationService Existing => current;
    }

    public partial class ActivatedEventArgs : EventArgs
    {
        bool preserved;
        internal ActivatedEventArgs(bool preserved) { this.preserved = preserved; }
        public bool IsApplicationInstancePreserved => preserved;
    }
}

namespace WinePogue.Phone
{
    /* Some apps' own native code crashes in their Closing handler (FIFA 14 uses a library it has just taken down). On the
       phone nobody sees that, the app is gone either way; here it would be reported as a crash. From Closing on, a null
       pointer used by one of the app's own DLLs ends the process as a normal exit. */
    static unsafe class ClosingCrash
    {
        [UnmanagedFunctionPointer(CallingConvention.Winapi)] delegate int Handler(IntPtr** pointers);
        [DllImport("kernel32.dll")] static extern IntPtr AddVectoredExceptionHandler(uint first, Handler handler);
        [DllImport("kernel32.dll")] static extern int GetModuleHandleExW(uint flags, IntPtr address, out IntPtr module);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern uint GetModuleFileNameW(IntPtr module, StringBuilder name, uint size);
        [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
        [DllImport("kernel32.dll")] static extern int TerminateProcess(IntPtr process, uint code);

        [StructLayout(LayoutKind.Sequential)]
        struct Record { public uint Code, Flags; public IntPtr Next, Address; public uint Count; public UIntPtr Info0, Info1; }

        const uint FromAddress = 4, UnchangedRefcount = 2;
        static Handler handler;

        /* last in line: the runtime's own handler has already taken the exceptions of managed code */
        public static void Watch()
        {
            if (handler != null) return;
            handler = OnException;
            AddVectoredExceptionHandler(0, handler);
        }

        static int OnException(IntPtr** pointers)
        {
            Record* record = (Record*)pointers[0];
            if (record->Code != 0xc0000005 || record->Count < 2 || (ulong)record->Info1 >= 0x10000) return 0;
            if (GetModuleHandleExW(FromAddress | UnchangedRefcount, record->Address, out IntPtr module) == 0) return 0;
            var name = new StringBuilder(1024);
            GetModuleFileNameW(module, name, (uint)name.Capacity);
            string path = name.ToString();
            if (path.IndexOf("\\windows\\", StringComparison.OrdinalIgnoreCase) >= 0 ||
                path.IndexOf("\\dotnet\\", StringComparison.OrdinalIgnoreCase) >= 0) return 0;
            Log.Write("the app's " + path.Substring(path.LastIndexOf('\\') + 1) + " crashed while it was closing: ended");
            TerminateProcess(GetCurrentProcess(), 0);
            return 0;
        }
    }

    /* for the app host: the phone's lifetime events */
    public static class PhoneLifetime
    {
        public static void Launching() => Microsoft.Phone.Shell.PhoneApplicationService.Current.RaiseLaunching();
        public static void Closing() => Microsoft.Phone.Shell.PhoneApplicationService.Existing?.RaiseClosing();
    }
}
