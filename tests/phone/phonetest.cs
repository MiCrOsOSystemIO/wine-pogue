// Test apps for wine-pogue's Windows Phone runtime (phone/), packed as .xap files by run.sh: an XNA game (settings,
// vertex layouts, sounds) and a Silverlight app (text boxes, pictures, MediaElement). Each writes ok and FAIL lines
// and ends by itself.
using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.IO.IsolatedStorage;
using System.Reflection;
using System.Runtime.InteropServices;
using Microsoft.Xna.Framework;
using Microsoft.Xna.Framework.Audio;
using Microsoft.Xna.Framework.Graphics;

static class T
{
    const BindingFlags Any = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
    static int failed;

    public static void Check(string name, Func<bool> test)
    {
        bool ok = false;
        string why = "";
        try { ok = test(); } catch (Exception e) { why = " (" + (e.InnerException ?? e) + ")"; }
        if (!ok) failed++;
        Console.Error.WriteLine((ok ? "ok   " : "FAIL ") + name + why);
    }
    public static void End()
    {
        Console.Error.WriteLine(failed == 0 ? "all checks passed" : failed + " check(s) FAILED");
        Console.Error.Flush();
        Environment.Exit(failed);
    }
    public static object Get(object of, Type type, string field) => type.GetField(field, Any).GetValue(of);
    public static T1 New<T1>() => (T1)Activator.CreateInstance(typeof(T1), true);

    // a second of a quiet tone: 8000 Hz, 16 bits, mono
    public static byte[] Tone()
    {
        var pcm = new byte[16000];
        for (int i = 0; i < 8000; i++)
        {
            short s = (short)(500 * Math.Sin(i * 0.3));
            pcm[i * 2] = (byte)s; pcm[i * 2 + 1] = (byte)(s >> 8);
        }
        return pcm;
    }
    public static Stream Wav()
    {
        var pcm = Tone();
        var s = new MemoryStream();
        var w = new BinaryWriter(s);
        w.Write("RIFF".ToCharArray()); w.Write(36 + pcm.Length); w.Write("WAVEfmt ".ToCharArray());
        w.Write(16); w.Write((short)1); w.Write((short)1); w.Write(8000); w.Write(16000); w.Write((short)2); w.Write((short)16);
        w.Write("data".ToCharArray()); w.Write(pcm.Length); w.Write(pcm);
        s.Position = 0;
        return s;
    }
}

[StructLayout(LayoutKind.Sequential)]
public struct ColorFirst : IVertexType
{
    public Color Color;
    public Vector3 Position;
    public static VertexDeclaration Declaration = Make();
    public static VertexDeclaration Make() => new VertexDeclaration(
        new VertexElement(0, VertexElementFormat.Color, VertexElementUsage.Color, 0),
        new VertexElement(4, VertexElementFormat.Vector3, VertexElementUsage.Position, 0));
    VertexDeclaration IVertexType.VertexDeclaration => Declaration;
}

public class XnaTest : Game
{
    readonly GraphicsDeviceManager graphics;
    int frames;

    public XnaTest() { graphics = new GraphicsDeviceManager(this); }

    protected override void Draw(GameTime time)
    {
        GraphicsDevice.Clear(Color.Black);
        base.Draw(time);
        if (++frames != 3) return;
        Settings();
        Layouts();
        Sounds();
        T.End();
    }

    static void Settings()
    {
        const string name = "__ApplicationSettings";
        var store = IsolatedStorageFile.GetUserStoreForApplication();
        var settings = IsolatedStorageSettings.ApplicationSettings;
        T.Check("settings are saved and read again", () =>
        {
            settings.Clear();
            settings["level"] = 7;
            settings["name"] = "Zoë";
            settings.Save();
            settings["level"] = 8;
            settings.Save();
            var again = T.New<IsolatedStorageSettings>();
            return again.Count == 2 && (int)again["level"] == 8 && (string)again["name"] == "Zoë";
        });
        T.Check("saving leaves one file", () => store.GetFileNames(name + "*").Length == 1);
        T.Check("settings that can't be read are kept", () =>
        {
            using (var w = new StreamWriter(store.OpenFile(name, FileMode.Create))) w.Write("\nnot settings");
            if (T.New<IsolatedStorageSettings>().Count != 0) return false;
            settings.Save();
            using (var r = new StreamReader(store.OpenFile(name + ".bad", FileMode.Open))) if (!r.ReadToEnd().Contains("not settings")) return false;
            store.DeleteFile(name + ".bad");
            return (int)T.New<IsolatedStorageSettings>()["level"] == 8;
        });
    }

    Color Drawn(Action draw)
    {
        using (var target = new RenderTarget2D(GraphicsDevice, 16, 16))
        {
            GraphicsDevice.SetRenderTarget(target);
            GraphicsDevice.Clear(Color.Black);
            draw();
            GraphicsDevice.SetRenderTarget(null);
            var pixels = new Color[256];
            target.GetData(pixels);
            return pixels[8 * 16 + 8];
        }
    }

    void Layouts()
    {
        var corners = new[] { new Vector3(-3, -3, 0), new Vector3(0, 6, 0), new Vector3(3, -3, 0) };
        var usual = new VertexPositionColor[3];
        var other = new ColorFirst[3];
        for (int i = 0; i < 3; i++)
        {
            usual[i] = new VertexPositionColor(corners[i], Color.Red);
            other[i] = new ColorFirst { Position = corners[i], Color = Color.Lime };
        }
        GraphicsDevice.RasterizerState = RasterizerState.CullNone;
        using (var effect = new BasicEffect(GraphicsDevice) { VertexColorEnabled = true })
        {
            effect.CurrentTechnique.Passes[0].Apply();
            T.Check("two vertex layouts, one after the other", () =>
            {
                for (int i = 0; i < 2; i++)
                {
                    if (Drawn(() => GraphicsDevice.DrawUserPrimitives(PrimitiveType.TriangleList, usual, 0, 1)) != Color.Red) return false;
                    if (Drawn(() => GraphicsDevice.DrawUserPrimitives(PrimitiveType.TriangleList, other, 0, 1)) != Color.Lime) return false;
                }
                return true;
            });
            T.Check("declarations alike share their input layout", () =>
            {
                var layouts = (ICollection)T.Get(GraphicsDevice, typeof(GraphicsDevice), "layouts");
                int before = layouts.Count;
                for (int i = 0; i < 20; i++)
                    if (Drawn(() => GraphicsDevice.DrawUserPrimitives(PrimitiveType.TriangleList, other, 0, 1, ColorFirst.Make())) != Color.Lime) return false;
                return layouts.Count == before;
            });
        }
    }

    static void Sounds()
    {
        if (Environment.GetEnvironmentVariable("PHONETEST_NO_SOUND") == "1")
        {
            T.Check("sounds can be played without a sound device", () =>
            {
                using (var effect = new SoundEffect(T.Tone(), 8000, AudioChannels.Mono))
                using (var sound = effect.CreateInstance())
                {
                    sound.Play();
                    sound.Stop();
                    return effect.Play() || true;
                }
            });
            return;
        }
        T.Check("a sound played again is listed once", () =>
        {
            var playing = (ICollection)T.Get(null, typeof(SoundEffect).Assembly.GetType("Microsoft.Xna.Framework.Audio.AudioEngine"), "Playing");
            using (var effect = new SoundEffect(T.Tone(), 8000, AudioChannels.Mono))
            using (var sound = effect.CreateInstance())
            {
                int before = playing.Count;
                for (int i = 0; i < 5; i++) { sound.Play(); sound.Stop(); }
                sound.Play();
                bool ok = playing.Count <= before + 1 && sound.State == SoundState.Playing;
                sound.Stop();
                return ok;
            }
        });
    }
}

public class SilverlightTest : System.Windows.Application
{
    readonly System.Windows.Controls.Grid root = new System.Windows.Controls.Grid();
    readonly System.Windows.Controls.TextBox box = new System.Windows.Controls.TextBox { Text = "one" };
    readonly System.Windows.Controls.PasswordBox secret = new System.Windows.Controls.PasswordBox { Password = "one" };
    readonly System.Windows.Controls.MediaElement media = new System.Windows.Controls.MediaElement();
    readonly System.Windows.Threading.DispatcherTimer timer = new System.Windows.Threading.DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) };
    int ticks, opened, end;

    public SilverlightTest()
    {
        UnhandledException += (s, e) => e.Handled = e.ExceptionObject is FileNotFoundException;   // there is no MainPage.xaml: the root is made here
        Startup += (s, e) =>
        {
            root.RowDefinitions.Add(new System.Windows.Controls.RowDefinition());
            root.RowDefinitions.Add(new System.Windows.Controls.RowDefinition());
            System.Windows.Controls.Grid.SetRow(secret, 1);
            root.Children.Add(box);
            root.Children.Add(secret);
            root.Children.Add(media);
            RootVisual = root;
            media.MediaOpened += (o, a) => opened++;
            timer.Tick += Tick;
            timer.Start();
        };
    }

    static int[] Picture(System.Windows.UIElement element) =>
        (int[])new System.Windows.Media.Imaging.WriteableBitmap(element, null).Pixels.Clone();
    static bool Same(int[] a, int[] b) => ((ReadOnlySpan<int>)a).SequenceEqual(b);
    static string[] Temporary() => Directory.GetFiles(Path.GetTempPath(), "pogue-media-*");

    string[] before;
    void Tick(object sender, EventArgs e)
    {
        ticks++;
        if (ticks == 5)
        {
            T.Check("a text box shows its new text", () =>
            {
                int[] one = Picture(box), again = Picture(box);
                box.Text = "two";
                int[] two = Picture(box);
                box.Text = "one";
                return Same(one, again) && !Same(one, two) && Same(one, Picture(box));
            });
            T.Check("a text box shows its new size of text", () =>
            {
                var small = Picture(box);
                double size = box.FontSize;
                box.FontSize = size + 9;
                var large = Picture(box);
                box.FontSize = size;
                return !Same(small, large);
            });
            T.Check("a password box shows its new length", () =>
            {
                var three = Picture(secret);
                secret.Password = "longer";
                return !Same(three, Picture(secret));
            });
            before = Temporary();
            media.SetSource(T.Wav());
            T.Check("a stream is played from a file of its own", () => Temporary().Length == before.Length + 1);
        }
        if (ticks < 6 || opened == 0 && ticks < 100) return;
        if (end == 0)
        {
            T.Check("the sound opened", () => opened == 1);
            media.SetSource(T.Wav());
            media.Stop();
            media.SetSource(T.Wav());
            end = ticks + 50;
        }
        int files = Temporary().Length - before.Length;
        if (files > 1 && ticks < end) return;
        timer.Stop();
        T.Check("the files of sources before are deleted", () => files == 1);
        T.End();
    }
}
