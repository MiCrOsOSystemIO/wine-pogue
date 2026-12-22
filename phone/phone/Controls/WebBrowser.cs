// The phone's WebBrowser control. There is no web engine behind it yet: a page loads (Navigating, Navigated,
// LoadCompleted, in that order, as on the phone) and shows nothing; scripts return nothing. A web address is really
// fetched, and one that can't be had, or a file the app doesn't have, raises NavigationFailed. A page that only its own
// scripts close stays until the app is closed (FIFA 14's Origin sign-in, a black screen).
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

    public sealed partial class WebBrowser : WebBrowserBase, System.ComponentModel.ISupportInitialize
    {
        string page = "";
        readonly System.Collections.Generic.List<Uri> history = new System.Collections.Generic.List<Uri>();
        int at = -1, latest;
        bool quiet;   // Source is being set by a navigation, not by the app
        static readonly CookieContainer cookies = new CookieContainer();

        public WebBrowser() { }
        public override void OnApplyTemplate() { }
        void System.ComponentModel.ISupportInitialize.BeginInit() { }
        void System.ComponentModel.ISupportInitialize.EndInit() { if (Source != null) Navigate(Source); }
        protected override void OnGotFocus(RoutedEventArgs e) { }
        protected override void OnLostFocus(RoutedEventArgs e) { }

        internal override void OnPropertyChanged(DependencyProperty dp, object old, object now)
        {
            base.OnPropertyChanged(dp, old, now);
            if (dp == SourceProperty && !quiet && now is Uri u) Go(u, null, true);
        }

        public void Navigate(Uri uri) => Go(uri, null, true);
        public void Navigate(Uri uri, byte[] postData, string additionalHeaders) => Go(uri, null, true, postData, additionalHeaders);
        public void NavigateToString(string html) => Go(null, html ?? "", true);
        public void GoBack() { if (at > 0) Go(history[--at], null, false); }
        public void GoForward() { if (at + 1 < history.Count) Go(history[++at], null, false); }
        public object InvokeScript(string scriptName, params string[] args) => "";
        public object InvokeScript(string scriptName) => "";
        public string SaveToString() => page;

        void Go(Uri uri, string html, bool record, byte[] post = null, string headers = null)
        {
            Log.Trace($"WebBrowser: {(uri != null ? uri.OriginalString : "a page of " + html.Length + " characters")}");
            int id = ++latest;   // a later navigation ends this one
            Dispatcher.BeginInvoke(() =>
            {
                if (id != latest) return;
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
            try { SetValue(SourceProperty, uri); } finally { quiet = false; }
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
            q.UserAgent = "Mozilla/5.0 (compatible; MSIE 10.0; Windows Phone 8.0; Trident/6.0; IEMobile/10.0; ARM; Touch; NOKIA; Lumia 920)";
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
