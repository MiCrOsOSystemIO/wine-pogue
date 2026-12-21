// DrawingSurface and DrawingSurfaceBackgroundGrid: native Direct3D content (Unity's games, ...) under or inside a page.
// The host draws it: it connects the providers the app gives (WinePogue.Phone.NativeSurfaces) to its graphics device.
using System;
using WinePogue.Phone;

namespace System.Windows.Controls
{
    public sealed partial class DrawingSurfaceBackgroundGrid : Grid
    {
        public DrawingSurfaceBackgroundGrid() { }
        public void SetBackgroundContentProvider(object backgroundContentProviderInspectable)
        {
            NativeSurfaces.Background = backgroundContentProviderInspectable;
            Log.Write("DrawingSurfaceBackgroundGrid: native background content");
            NativeSurfaces.Changed?.Invoke();
        }
        public void SetBackgroundManipulationHandler(object backgroundManipulationHandlerInspectable)
        {
            NativeSurfaces.BackgroundHandler = backgroundManipulationHandlerInspectable;
            NativeSurfaces.Changed?.Invoke();
        }
        // the native content is the background: the grid itself draws nothing under its children
        internal override void Render(DrawingContext dc) { }
    }

    public sealed partial class DrawingSurface : FrameworkElement
    {
        public DrawingSurface() { }
        public void SetContentProvider(object contentProviderInspectable)
        {
            NativeSurfaces.Content = contentProviderInspectable;
            NativeSurfaces.ContentElement = this;
            Log.Write("DrawingSurface: native content");
            NativeSurfaces.Changed?.Invoke();
        }
        public void SetManipulationHandler(object manipulationHandlerInspectable)
        {
            NativeSurfaces.ContentHandler = manipulationHandlerInspectable;
            NativeSurfaces.Changed?.Invoke();
        }
        internal override void Render(DrawingContext dc)
        {
            if (NativeSurfaces.ContentBitmap != null) dc.Bitmap(NativeSurfaces.ContentBitmap, new Rect(0, 0, ActualWidth, ActualHeight));
        }
    }
}

namespace WinePogue.Phone
{
    /* the native Direct3D content the app gave, for the host */
    public static class NativeSurfaces
    {
        public static object Background, BackgroundHandler, Content, ContentHandler;
        public static System.Windows.Controls.DrawingSurface ContentElement;
        public static Bitmap ContentBitmap;
        public static Action Changed;
        /* the native background is connected (or could not be) once its first frame is about to draw: what the content
         * is told before that (its orientation) reaches objects it has not made yet */
        public static bool BackgroundConnected;
        static Action whenConnected;
        public static void WhenBackgroundConnected(Action a)
        {
            if (Background == null || BackgroundConnected) a(); else whenConnected += a;
        }
        public static void RaiseBackgroundConnected()
        {
            BackgroundConnected = true;
            var a = whenConnected; whenConnected = null;
            a?.Invoke();
        }
    }
}
