// The phone's WebBrowser control. Its pages are loaded, drawn and run by Wine's web engine (WebEngine.cs), a
// picture in the control's place. While there is none (it is still to be downloaded) a page loads (Navigating,
// Navigated, LoadCompleted, in that order, as on the phone) and shows nothing, and scripts return nothing; a web address
// is really fetched, and one that can't be had, or a file the app doesn't have, raises NavigationFailed.
using System;
using System.IO;
using System.Net;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Navigation;
using System.Windows.Threading;
using WinePogue.Phone;

namespace Microsoft.Phone.Controls
{
    public partial class NavigatingEventArgs : System.ComponentModel.CancelEventArgs
    {
        readonly Uri uri;
        internal NavigatingEventArgs(Uri uri) { this.uri = uri; }
        public Uri Uri => uri;
    }

    public partial class NotifyEventArgs : EventArgs
    {
        readonly string value;
        internal NotifyEventArgs(string value) { this.value = value; }
        public string Value => value;
    }

    public partial class WebBrowserNavigationException : Exception
    {
        readonly HttpStatusCode status;
        internal WebBrowserNavigationException(string message, HttpStatusCode status, Exception inner) : base(message, inner) { this.status = status; }
        public HttpStatusCode StatusCode => status;
    }

    public static partial class WebBrowserExtensions
    {
        static WebBrowser Of(WebBrowser b) => b ?? throw new ArgumentNullException("browserControl");
        public static CookieCollection GetCookies(this WebBrowser browserControl) => Of(browserControl).PageCookies();
        public static Task ClearCookiesAsync(this WebBrowser browserControl) => Of(browserControl).Clear(WebEngine.AllCookies);
        public static Task ClearInternetCacheAsync(this WebBrowser browserControl) => Of(browserControl).Clear(WebEngine.Cache);
    }

    public sealed partial class WebBrowser : WebBrowserBase, System.ComponentModel.ISupportInitialize
    {
        string page = "";
        readonly System.Collections.Generic.List<Uri> history = new System.Collections.Generic.List<Uri>();
        int at = -1, latest;
        bool quiet;   // Source is being set by a navigation, not by the app
        uint view;    // the engine's web view; 0 without one, or before the first page
        static CookieContainer cookies = new CookieContainer();

        public WebBrowser() { }
        public override void OnApplyTemplate() { }
        void System.ComponentModel.ISupportInitialize.BeginInit() { }
        void System.ComponentModel.ISupportInitialize.EndInit() { if (Source != null) Navigate(Source); }
        protected override void OnGotFocus(RoutedEventArgs e) { if (view != 0) WebEngine.Focus(view); }
        protected override void OnLostFocus(RoutedEventArgs e) { }

        internal override void OnPropertyChanged(DependencyProperty dp, object old, object now)
        {
            base.OnPropertyChanged(dp, old, now);
            if (dp == SourceProperty && !quiet && now is Uri u) Go(u, null, true);
            if (dp == IsScriptEnabledProperty && view != 0) WebEngine.Script(view, (bool)now);
        }

        public void Navigate(Uri uri) => Go(uri, null, true);
        public void Navigate(Uri uri, byte[] postData, string additionalHeaders) => Go(uri, null, true, postData, additionalHeaders);
        public void NavigateToString(string html) => Go(null, html ?? "", true);
        public void GoBack() { if (view != 0) WebEngine.Back(view); else if (at > 0) Go(history[--at], null, false); }
        public void GoForward() { if (view != 0) WebEngine.Forward(view); else if (at + 1 < history.Count) Go(history[++at], null, false); }
        public object InvokeScript(string scriptName, params string[] args)
        {
            if (scriptName == null) throw new ArgumentNullException(nameof(scriptName));
            if (view == 0) return "";
            var (hr, text) = WebEngine.Invoke(view, scriptName, args ?? Array.Empty<string>());
            // no such function, or it threw
            if (hr < 0) throw new SystemException("An unknown error has occurred. Error: 80020006.");
            return text;
        }
        public object InvokeScript(string scriptName) => InvokeScript(scriptName, Array.Empty<string>());
        public string SaveToString() => view == 0 ? page : WebEngine.Eval(view, "document.documentElement.outerHTML").text;

        void Go(Uri uri, string html, bool record, byte[] post = null, string headers = null)
        {
            Log.Trace($"WebBrowser: {(uri != null ? uri.OriginalString : "a page of " + html.Length + " characters")}");
            int id = ++latest;   // a later navigation ends this one
            Dispatcher.BeginInvoke(() =>
            {
                if (id != latest) return;
                if (OpenView()) { Load(uri, html, post, headers); return; }
                var navigating = new NavigatingEventArgs(uri);
                Events.Raise(this, "Navigating", this, navigating);
                if (navigating.Cancel || id != latest) return;
                if (uri != null && !uri.IsAbsoluteUri)
                {
                    string why = null;
                    try { html = AppFile(uri.OriginalString); }
                    catch (Exception x) when (x is IOException || x is UnauthorizedAccessException || x is System.IO.IsolatedStorage.IsolatedStorageException) { why = x.Message; }
                    if (why != null) { Failed(uri, new WebBrowserNavigationException(why, HttpStatusCode.NotFound, null)); return; }
                }
                if (uri == null || !uri.IsAbsoluteUri || (uri.Scheme != "http" && uri.Scheme != "https")) { Loaded(uri, html ?? "", record); return; }
                Task.Run(() =>
                {
                    Uri final = uri; string text = null; WebBrowserNavigationException error = null;
                    try { text = Fetch(ref final, post, headers); }
                    catch (WebException x)
                    {
                        var r = x.Response as HttpWebResponse;
                        error = new WebBrowserNavigationException(x.Message, r?.StatusCode ?? HttpStatusCode.NotFound, x);
                        r?.Dispose();
                    }
                    catch (Exception x) { error = new WebBrowserNavigationException(x.Message, HttpStatusCode.NotFound, x); }
                    Dispatcher.BeginInvoke(() =>
                    {
                        if (id != latest) return;
                        if (error == null) { Loaded(final, text, record); return; }
                        Failed(uri, error);
                    });
                });
            });
        }

        /* ---- with the web engine ---- */

        Bitmap picture;
        string frame; int frameWidth, frameHeight;   // a new picture of the page, not taken yet (its section and size)
        readonly object frameLock = new object();
        int width, height;                           // the view's size
        Uri loading;                                 // the app's own address of the page being loaded
        bool pressed;

        ~WebBrowser() { if (view != 0) WebEngine.Destroy(view); }

        bool OpenView()
        {
            if (view != 0) return true;
            if (!WebEngine.Available) return false;
            width = (int)Math.Round(ActualWidth); height = (int)Math.Round(ActualHeight);
            if (width < 1 || height < 1) { width = (int)Layout.Screen.Width; height = (int)Layout.Screen.Height; }   // not laid out yet
            view = WebEngine.Create(this, width, height, IsScriptEnabled);
            return true;
        }

        void Load(Uri uri, string html, byte[] post, string headers)
        {
            loading = uri;
            if (uri == null) { WebEngine.NavigateString(view, html); return; }
            if (uri.IsAbsoluteUri) { WebEngine.Navigate(view, uri.AbsoluteUri, headers, post); return; }
            string name = uri.OriginalString.Replace('\\', '/').TrimStart('/');
            int end = name.IndexOfAny(new[] { '?', '#' });
            string path = Uri.UnescapeDataString(end < 0 ? name : name.Substring(0, end));
            if (!HasAppFile(path))
            {
                var e = new NavigatingEventArgs(uri);
                Events.Raise(this, "Navigating", this, e);
                if (!e.Cancel) Failed(uri, new WebBrowserNavigationException("Could not find file '" + path + "'.", HttpStatusCode.NotFound, null));
                return;
            }
            WebEngine.Navigate(view, WebEngine.AppPrefix + Uri.EscapeUriString(path).Replace("#", "%23").Replace("?", "%3F") + (end < 0 ? "" : name.Substring(end)), headers, post);
        }
        static bool HasAppFile(string path)
        {
            try
            {
                using (var store = System.IO.IsolatedStorage.IsolatedStorageFile.GetUserStoreForApplication())
                    if (store.FileExists(path)) return true;
            }
            catch (Exception x) when (x is ArgumentException || x is System.IO.IsolatedStorage.IsolatedStorageException) { }
            return File.Exists(Path.Combine(AppContext.BaseDirectory, path));
        }

        /* the engine's address as the app knows it: relative for its own files, none for a page given as text */
        Uri AppUri(string url)
        {
            if (url.StartsWith(WebEngine.AppPrefix, StringComparison.OrdinalIgnoreCase))
            {
                string path = Uri.UnescapeDataString(url.Substring(WebEngine.AppPrefix.Length));
                if (loading != null && !loading.IsAbsoluteUri && loading.OriginalString.Replace('\\', '/').TrimStart('/') == path) return loading;
                return new Uri(path, UriKind.Relative);
            }
            /* a page from a string has no address; apps read the event's Uri without looking whether it's there */
            return url != "about:blank" && Uri.TryCreate(url, UriKind.Absolute, out var u) ? u : new Uri("", UriKind.Relative);
        }

        internal void Asked(int kind, string text, Action<bool> answer)
        {
            if (kind == WebEngine.AskNavigate)
            {
                var e = new NavigatingEventArgs(AppUri(text));
                try { Events.Raise(this, "Navigating", this, e); }
                finally { answer(e.Cancel); }
                return;
            }
            if (WebEngine.Waiting) { Log.Write("WebBrowser: the page says: " + text); answer(false); return; }
            var buttons = kind == WebEngine.AskConfirm ? new[] { "ok", "cancel" } : new[] { "ok" };
            Microsoft.Xna.Framework.GamerServices.Guide.BeginShowMessageBox(" ", text.Length == 0 ? " " : text, buttons, 0, Microsoft.Xna.Framework.GamerServices.MessageBoxIcon.None,
                r => answer(Microsoft.Xna.Framework.GamerServices.Guide.EndShowMessageBox(r) == 0), null);
        }
        internal void PageNavigated(string url)
        {
            var uri = AppUri(url);
            quiet = true;
            try { SetValue(SourceProperty, uri.OriginalString.Length == 0 ? null : uri); } finally { quiet = false; }
            Events.Raise(this, "Navigated", this, new NavigationEventArgs(null, uri));
        }
        internal void PageCompleted(string url, bool success, int status)
        {
            var uri = AppUri(url);
            if (success) { Events.Raise(this, "LoadCompleted", this, new NavigationEventArgs(null, uri)); return; }
            var code = status >= 400 && status < 600 ? (HttpStatusCode)status : HttpStatusCode.NotFound;
            Failed(uri.OriginalString.Length == 0 && loading != null ? loading : uri, new WebBrowserNavigationException("The page could not be loaded (" + (status < 0 ? "0x" + status.ToString("x8") : status.ToString()) + ").", code, null));
        }
        internal void PageNotify(string text) { Log.Trace("WebBrowser: notify " + text); Events.Raise(this, "ScriptNotify", this, new NotifyEventArgs(text)); }
        internal void PageHistory(bool back, bool forward) { SetValue(CanGoBackProperty, back); SetValue(CanGoForwardProperty, forward); }
        internal void OpenOutside(string url) { if (Uri.TryCreate(url, UriKind.Absolute, out var u)) Microsoft.Phone.Tasks.Launch.Uri(u); }
        /* (on the engine's thread) */
        internal void PageFrame(int w, int h, string section)
        {
            lock (frameLock) { frame = section; frameWidth = w; frameHeight = h; }
            Layout.Redraw();
        }

        internal override void Render(DrawingContext dc)
        {
            base.Render(dc);
            if (view == 0) return;
            int w = (int)Math.Round(ActualWidth), h = (int)Math.Round(ActualHeight);
            if (w > 0 && h > 0 && (w != width || h != height)) { width = w; height = h; WebEngine.Size(view, w, h); }
            string section; int fw, fh;
            lock (frameLock) { section = frame; fw = frameWidth; fh = frameHeight; frame = null; }
            if (section != null)
            {
                // the next one comes once this one is taken, so a page that isn't shown isn't drawn either
                var b = picture != null && picture.Width == fw && picture.Height == fh ? picture : new Bitmap(fw, fh);
                if (WebEngine.Copy(section, b)) { b.Version++; picture = b; }
                WebEngine.Drawn(view);
            }
            if (picture != null) dc.Bitmap(picture, new Rect(0, 0, ActualWidth, ActualHeight));
        }

        internal override bool HitsSelf() => view != 0 || base.HitsSelf();
        internal override bool TakesPointers => view != 0;
        /* the page gets the fingers as they are: it scrolls, flings and pinches by itself */
        readonly System.Collections.Generic.Dictionary<int, Point> fingers = new System.Collections.Generic.Dictionary<int, Point>();
        internal override void OnPointer(int id, System.Windows.Input.TouchAction action, Point screen)
        {
            if (view == 0) return;
            var p = WinePogue.Phone.Input.Relative(screen, this);
            if (action == System.Windows.Input.TouchAction.Up) { if (!fingers.Remove(id)) return; }
            else if (fingers.TryGetValue(id, out var before) && (int)before.X == (int)p.X && (int)before.Y == (int)p.Y) return;
            else fingers[id] = p;
            WebEngine.Touch(view, fingers);
        }
        protected override void OnMouseLeftButtonDown(System.Windows.Input.MouseButtonEventArgs e)
        {
            if (view == 0) return;
            Focus(); CaptureMouse(); pressed = true; e.Handled = true;
        }
        protected override void OnMouseLeftButtonUp(System.Windows.Input.MouseButtonEventArgs e)
        {
            if (view == 0 || !pressed) return;
            pressed = false; e.Handled = true;
        }
        /* a mouse's wheel, with control pinching */
        protected override void OnMouseWheel(System.Windows.Input.MouseWheelEventArgs e)
        {
            if (view == 0) return;
            var p = e.GetPosition(this);
            WebEngine.Wheel(view, p.X, p.Y, e.Delta, ctrl);
            e.Handled = true;
        }

        /* WebBrowserExtensions */
        internal CookieCollection PageCookies()
        {
            var list = new CookieCollection();
            var uri = Source;
            if (uri == null || !uri.IsAbsoluteUri) return list;
            if (view == 0) return cookies.GetCookies(uri);
            foreach (var line in WebEngine.Cookies(view, uri.AbsoluteUri).Split('\n'))
            {
                var part = line.Split('\t');
                if (part.Length < 6) continue;
                try
                {
                    var c = new Cookie { Name = part[0], Value = part[1], Domain = part[2], Path = part[3] };
                    if (double.TryParse(part[4], System.Globalization.NumberStyles.Any, System.Globalization.CultureInfo.InvariantCulture, out var t) && t >= 0)
                        c.Expires = DateTimeOffset.FromUnixTimeSeconds((long)Math.Min(t, 253402300799)).LocalDateTime;
                    int.TryParse(part[5], out var flags);
                    c.Secure = (flags & 1) != 0; c.HttpOnly = (flags & 2) != 0;
                    list.Add(c);
                }
                catch (CookieException x) { Log.Write("WebBrowser: cookie " + part[0] + ": " + x.Message); }
            }
            return list;
        }
        internal Task Clear(int kinds)
        {
            if ((kinds & WebEngine.AllCookies) != 0) cookies = new CookieContainer();
            return OpenView() ? WebEngine.Clear(view, kinds) : Task.CompletedTask;
        }

        // characters come as text; the other keys, and shortcuts, as keys
        static bool ctrl;
        static bool IsText(int vk) => vk == 0x20 || (vk >= 0x30 && vk <= 0x5A) || (vk >= 0x60 && vk <= 0x6F) || vk >= 0xBA;
        void Key(System.Windows.Input.KeyEventArgs e, bool down)
        {
            int vk = e.PlatformKeyCode;
            if (vk == 0x11 || vk == 0xA2 || vk == 0xA3) ctrl = down;
            if (view == 0 || (IsText(vk) && !ctrl)) return;
            WebEngine.Key(view, vk, down);
            e.Handled = true;
        }
        protected override void OnKeyDown(System.Windows.Input.KeyEventArgs e) => Key(e, true);
        protected override void OnKeyUp(System.Windows.Input.KeyEventArgs e) => Key(e, false);
        protected override void OnTextInput(System.Windows.Input.TextCompositionEventArgs e)
        {
            if (view == 0 || ctrl) return;
            foreach (char c in e.Text ?? "") if (c >= ' ') WebEngine.Char(view, c);
            e.Handled = true;
        }

        /* ---- without it ---- */

        void Failed(Uri uri, WebBrowserNavigationException error)
        {
            Log.Write($"WebBrowser: {(uri.IsAbsoluteUri ? uri.Host : uri.OriginalString)}: {error.Message}");
            Events.Raise(this, "NavigationFailed", this, new NavigationFailedEventArgs(uri, error));
        }

        /* a page of the app: of its isolated storage, else of its package */
        static string AppFile(string name)
        {
            int end = name.IndexOfAny(new[] { '?', '#' });
            name = Uri.UnescapeDataString(end < 0 ? name : name.Substring(0, end)).Replace('\\', '/').TrimStart('/');
            using (var store = System.IO.IsolatedStorage.IsolatedStorageFile.GetUserStoreForApplication())
                if (store.FileExists(name))
                    using (var f = store.OpenFile(name, FileMode.Open, FileAccess.Read)) using (var r = new StreamReader(f)) return r.ReadToEnd();
            return File.ReadAllText(Path.Combine(AppContext.BaseDirectory, name));
        }

        void Loaded(Uri uri, string text, bool record)
        {
            int id = latest;
            page = text;
            if (uri != null && record)
            {
                if (at + 1 < history.Count) history.RemoveRange(at + 1, history.Count - at - 1);
                history.Add(uri); at = history.Count - 1;
            }
            quiet = true;
            try { SetValue(SourceProperty, uri.OriginalString.Length == 0 ? null : uri); } finally { quiet = false; }
            SetValue(CanGoBackProperty, at > 0);
            SetValue(CanGoForwardProperty, at + 1 < history.Count);
            var done = new NavigationEventArgs(null, uri);
            Events.Raise(this, "Navigated", this, done);
            if (id == latest) Events.Raise(this, "LoadCompleted", this, done);
        }

        /* the page's text; uri becomes the address it came from in the end */
        static string Fetch(ref Uri uri, byte[] post, string headers)
        {
            // Microsoft's account servers are never contacted (ws2_32 refuses Xbox Live's)
            if (uri.Host.Equals("login.live.com", StringComparison.OrdinalIgnoreCase)) throw new WebException("not contacted", WebExceptionStatus.ConnectFailure);
            var q = (HttpWebRequest)WebRequest.Create(uri);
            q.CookieContainer = cookies;
            q.Timeout = q.ReadWriteTimeout = 30000;
            q.UserAgent = WebEngine.UserAgent;
            q.Accept = "text/html, application/xhtml+xml, */*";
            if (post != null) { q.Method = "POST"; q.ContentType = "application/x-www-form-urlencoded"; }
            foreach (var line in (headers ?? "").Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                int c = line.IndexOf(':');
                if (c > 0) q.Headers[line.Substring(0, c).Trim()] = line.Substring(c + 1).Trim();
            }
            if (post != null) using (var o = q.GetRequestStream()) o.Write(post, 0, post.Length);
            using (var r = (HttpWebResponse)q.GetResponse())
            {
                uri = r.ResponseUri;
                var enc = Encoding.UTF8;
                try { if (r.ContentType.IndexOf("charset", StringComparison.OrdinalIgnoreCase) >= 0 && !string.IsNullOrEmpty(r.CharacterSet)) enc = Encoding.GetEncoding(r.CharacterSet.Trim('"')); } catch (ArgumentException) { }
                using (var t = new StreamReader(r.GetResponseStream(), enc))
                {
                    var b = new StringBuilder(); var buf = new char[16384]; int n;
                    while (b.Length < 8 << 20 && (n = t.Read(buf, 0, buf.Length)) > 0) b.Append(buf, 0, n);
                    return b.ToString();
                }
            }
        }
    }
}
