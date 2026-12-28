// NATIVE. The only file with colors, fonts, sizes, spacing and icons. Every control reads them from here.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace UsmModTool.Gui
{
    internal static class Theme
    {
        // ---- Scale. Measures are written for 100 % and pass through S().
        static float scale = 1;
        public static float Scale { get => scale; set { scale = value; fonts.Clear(); } }
        public static int S(int px) => (int)Math.Round(px * scale);

        // ---- Spacing and sizes (at 100 %).
        public const int Edge = 24, Pad = 16, Gap = 8, Control = 34, Bar = 64, Nav = 216, NavSmall = 60, Round = 3, ScrollWidth = 12;

        // ---- Colors.
        sealed class Palette { public Color Window, Nav, Panel, Raised, Hover, Line, Ink, Soft, Faint, Accent, AccentHot, OnAccent, Chosen, Warn, Bad, Well; }
        static Color C(int rgb) => Color.FromArgb(255, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255);
        // The game viewer uses graphite panels and a vermilion selection.
        // The small text accent is lighter on graphite for readability.
        public static readonly Color ActionRed = C(0xC8282D);
        static readonly Palette dark = new Palette
        {
            Window=C(0x1E1F24), Nav=C(0x282A31), Panel=C(0x282A31), Raised=C(0x373A43), Hover=C(0x454953), Line=C(0x4E525E),
            Ink=C(0xE6E7EB), Soft=C(0xC0C2CB), Faint=C(0xA0A4B0), Accent=C(0xFF8788), AccentHot=C(0xD93339), OnAccent=Color.White,
            Chosen=C(0x463137), Warn=C(0xF5C46B), Bad=C(0xFF8C91), Well=C(0x18191D)
        };
        static readonly Palette light = new Palette
        {
            Window=C(0xF1F2F4), Nav=C(0xFFFFFF), Panel=C(0xFFFFFF), Raised=C(0xE1E3E8), Hover=C(0xD5D7DC), Line=C(0xC8CBD2),
            Ink=C(0x1E1F24), Soft=C(0x42454E), Faint=C(0x606470), Accent=C(0xAB1E26), AccentHot=C(0xAD1E26), OnAccent=Color.White,
            Chosen=C(0xF8DFE1), Warn=C(0x844F00), Bad=C(0xAB1922), Well=C(0x262930)
        };
        static Palette now = dark;
        public static bool Dark { get => now == dark; set => now = value ? dark : light; }
        public static Color Window => now.Window; public static Color NavBack => now.Nav; public static Color Panel => now.Panel;
        public static Color Raised => now.Raised; public static Color Hover => now.Hover; public static Color Line => now.Line;
        public static Color Ink => now.Ink; public static Color Soft => now.Soft; public static Color Faint => now.Faint;
        public static Color Accent => now.Accent; public static Color AccentHot => now.AccentHot; public static Color OnAccent => now.OnAccent;
        public static Color Chosen => now.Chosen; public static Color Warn => now.Warn; public static Color Bad => now.Bad; public static Color Well => now.Well;
        public static Color Mix(Color a, Color b, float t) => Color.FromArgb((int)(a.R + (b.R - a.R) * t), (int)(a.G + (b.G - a.G) * t), (int)(a.B + (b.B - a.B) * t));

        // ---- Fonts, in pixels so that they follow the same scale as the rest.
        static readonly Dictionary<string, Font> fonts = new Dictionary<string, Font>();
        static readonly HashSet<string> installed = new HashSet<string>(new InstalledFontCollection().Families.Select(f => f.Name), StringComparer.OrdinalIgnoreCase);
        static Font Face(string family, float px)
        {
            var key = family + px;
            if (!fonts.TryGetValue(key, out var f)) fonts[key] = f = new Font(family, px * scale, FontStyle.Regular, GraphicsUnit.Pixel);
            return f;
        }
        public static Font Small => Face("Segoe UI", 12.5f);
        public static Font Body => Face("Segoe UI", 14);
        public static Font Strong => Face("Segoe UI Semibold", 14);
        public static Font Caption => Face("Segoe UI Semibold", 12);
        public static Font Head => Face("Segoe UI Semibold", 18);
        public static Font Title => Face("Segoe UI Semibold", 23);
        public static Font Mono => Face(installed.Contains("Cascadia Mono") ? "Cascadia Mono" : "Consolas", 13.5f);

        // ---- Icons: the ones Windows ships as a font. Without the font the text stays alone.
        static readonly string glyphs = installed.Contains("Segoe Fluent Icons") ? "Segoe Fluent Icons" : installed.Contains("Segoe MDL2 Assets") ? "Segoe MDL2 Assets" : null;
        public static bool HasIcons => glyphs != null;
        public static Font Icons(float px) => Face(glyphs ?? "Segoe UI", px);
        public static class Ic
        {
            public const string Library = "\uE8F1", Examples = "\uE82D", Profiles = "\uE8FD", Conflicts = "\uE7BA", Create = "\uE710", Model = "\uE7B8", Animation = "\uE714", Texture = "\uE8B9",
                Settings = "\uE713", Play = "\uE768", Pause = "\uE769", Save = "\uE74E", Import = "\uE896", Export = "\uE898", Folder = "\uE8B7", Remove = "\uE74D", Edit = "\uE70F", Search = "\uE721",
                Up = "\uE74A", Down = "\uE74B", Refresh = "\uE72C", Undo = "\uE7A7", More = "\uE70D", Close = "\uE711", Check = "\uE73E", Error = "\uE783", Info = "\uE946", Back = "\uE72B",
                Music = "\uE8D6", Font = "\uE8D2", Words = "\uE8C1", Sound = "\uE767", Pack = "\uE7B8", Suit = "\uE77B", Screen = "\uE7F4", Stop = "\uE71A", Fit = "\uE9A6", Grip = "\uE784", Code = "\uE943", Archive = "\uE7B8", Other = "\uE8A5";
        }

        // ---- Drawing.
        public static GraphicsPath Rounded(Rectangle r, int radius)
        {
            var p = new GraphicsPath();
            int d = Math.Max(1, Math.Min(S(radius) * 2, Math.Min(r.Width, r.Height)));
            p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
            p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }
        public static void Fill(Graphics g, Rectangle r, Color c, int radius = Round)
        {
            if (r.Width <= 0 || r.Height <= 0) return;
            using (var b = new SolidBrush(c))
            {
                if (radius <= 0) { g.FillRectangle(b, r); return; }
                g.SmoothingMode = SmoothingMode.AntiAlias; g.PixelOffsetMode = PixelOffsetMode.Half;
                using (var p = Rounded(r, radius)) g.FillPath(b, p);
                g.SmoothingMode = SmoothingMode.Default; g.PixelOffsetMode = PixelOffsetMode.Default;
            }
        }
        public static void Frame(Graphics g, Rectangle r, Color c, int width = 1, int radius = Round)
        {
            if (r.Width <= 2 || r.Height <= 2) return;
            int w = Math.Max(1, S(width));
            r = Rectangle.Inflate(r, -(w + 1) / 2, -(w + 1) / 2);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using (var pen = new Pen(c, w)) using (var p = Rounded(r, radius)) g.DrawPath(pen, p);
            g.SmoothingMode = SmoothingMode.Default;
        }
        const TextFormatFlags Base = TextFormatFlags.NoPrefix | TextFormatFlags.NoPadding;
        const TextFormatFlags One = Base | TextFormatFlags.SingleLine | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis;
        const TextFormatFlags Many = Base | TextFormatFlags.WordBreak | TextFormatFlags.TextBoxControl;
        /// <summary>One line: -1 left, 0 centered, 1 right.</summary>
        public static void Text(Graphics g, string text, Font f, Color c, Rectangle r, int align = -1, bool path = false)
        {
            if (r.Width > 0) TextRenderer.DrawText(g, text, f, r, c, (path ? One & ~TextFormatFlags.EndEllipsis | TextFormatFlags.PathEllipsis : One) | (align < 0 ? TextFormatFlags.Left : align > 0 ? TextFormatFlags.Right : TextFormatFlags.HorizontalCenter));
        }
        public static void Wrapped(Graphics g, string text, Font f, Color c, Rectangle r, bool centered = false) => TextRenderer.DrawText(g, text, f, r, c, Many | (centered ? TextFormatFlags.HorizontalCenter : TextFormatFlags.Left));
        // Measuring without a Graphics uses other hints than drawing, and a text that fits in one line can come out with two.
        static readonly Graphics ruler = Graphics.FromImage(new Bitmap(1, 1));
        public static int Wide(string text, Font f) => string.IsNullOrEmpty(text) ? 0 : TextRenderer.MeasureText(ruler, text, f, new Size(int.MaxValue, 100), Base | TextFormatFlags.SingleLine).Width;
        public static int High(string text, Font f, int width) => TextRenderer.MeasureText(ruler, text, f, new Size(Math.Max(1, width), int.MaxValue), Many).Height;
        public static void Glyph(Graphics g, string icon, float px, Color c, Rectangle r)
        {
            if (glyphs != null && !string.IsNullOrEmpty(icon)) TextRenderer.DrawText(g, icon, Icons(px), r, c, Base | TextFormatFlags.SingleLine | TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
        }
        /// <summary>A small label with its own background; returns its width.</summary>
        public static int Chip(Graphics g, string text, Color c, int x, int middle, Color back, int limit = int.MaxValue)
        {
            int w = Math.Min(limit, Wide(text, Caption) + S(16)), h = S(22);
            var r = new Rectangle(x, middle - h / 2, w, h);
            Fill(g, r, Mix(back, c, .16f), 11);
            Text(g, text, Caption, c, Rectangle.Inflate(r, -S(7), 0), 0);
            return w;
        }

        // ---- What Windows draws by itself.
        [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr w, int a, ref int v, int size);
        [DllImport("uxtheme.dll", CharSet = CharSet.Unicode)] static extern int SetWindowTheme(IntPtr w, string app, string ids);
        public static void Caption_(Form f)
        {
            int on = Dark ? 1 : 0;
            if (DwmSetWindowAttribute(f.Handle, 20, ref on, 4) != 0) DwmSetWindowAttribute(f.Handle, 19, ref on, 4);
            // Windows 11 also takes the exact color of the title bar.
            int color = NavBack.R | NavBack.G << 8 | NavBack.B << 16;
            DwmSetWindowAttribute(f.Handle, 35, ref color, 4);
        }
        public static void ScrollBars(Control c)
        {
            void Set() => SetWindowTheme(c.Handle, Dark ? "DarkMode_Explorer" : "Explorer", null);
            if (c.IsHandleCreated) Set(); else c.HandleCreated += (s, e) => Set();
        }
        public sealed class MenuColors : ProfessionalColorTable
        {
            public MenuColors() { UseSystemColors = false; }
            public override Color ToolStripDropDownBackground => Raised; public override Color MenuBorder => Line; public override Color MenuItemBorder => Hover;
            public override Color MenuItemSelected => Hover; public override Color MenuItemSelectedGradientBegin => Hover; public override Color MenuItemSelectedGradientEnd => Hover;
            public override Color ImageMarginGradientBegin => Raised; public override Color ImageMarginGradientMiddle => Raised; public override Color ImageMarginGradientEnd => Raised;
            public override Color CheckBackground => Chosen; public override Color CheckSelectedBackground => Chosen; public override Color CheckPressedBackground => Chosen;
            public override Color ButtonSelectedBorder => Accent; public override Color SeparatorDark => Line; public override Color SeparatorLight => Line;
        }
    }
}
