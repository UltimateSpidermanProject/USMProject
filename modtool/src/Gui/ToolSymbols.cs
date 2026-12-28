// Toolbar artwork uses a 24-unit grid, independent of the installed symbol fonts.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;

namespace UsmModTool.Gui
{
    internal static class ToolSymbols
    {
        static PointF[] Points(params float[] xy)
        {
            var result = new PointF[xy.Length / 2];
            for (int i = 0; i < result.Length; ++i)
                result[i] = new PointF(xy[2 * i], xy[2 * i + 1]);
            return result;
        }

        public static void Draw(Graphics g, Rectangle box, string name, Color ink, bool active)
        {
            int side = Math.Min(box.Width, box.Height);
            if (side <= 0 || ink.A == 0) return;
            var state = g.Save();
            try
            {
                g.SetClip(box, CombineMode.Intersect);
                g.TranslateTransform(box.X + (box.Width - side) * .5f, box.Y + (box.Height - side) * .5f);
                g.ScaleTransform(side / 24f, side / 24f);
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.PixelOffsetMode = PixelOffsetMode.Half;

                // Keep selected tools monochrome on a solid accent background.
                var red = ink.GetBrightness() > .6f
                    ? Color.FromArgb(ink.A, 254, 92, 95)
                    : Color.FromArgb(ink.A, 200, 40, 45);
                var accent = active || (ink.GetBrightness() > .35f && ink.GetBrightness() < .6f) ? ink : red;
                using (var pen = new Pen(ink, 2f) { LineJoin = LineJoin.Round, StartCap = LineCap.Round, EndCap = LineCap.Round })
                using (var detail = new Pen(accent, 2.4f) { LineJoin = LineJoin.Round, StartCap = LineCap.Round, EndCap = LineCap.Round })
                using (var solid = new SolidBrush(ink))
                using (var mark = new SolidBrush(accent))
                {
                    switch (name)
                    {
                        case "create":
                            g.DrawLines(pen, Points(10, 21, 4, 21, 4, 3, 14, 3, 19, 8, 19, 11));
                            g.DrawLines(pen, Points(13, 3, 13, 9, 19, 9));
                            g.DrawLine(detail, 17, 13, 17, 21);
                            g.DrawLine(detail, 13, 17, 21, 17);
                            break;
                        case "import":
                            g.DrawLines(pen, Points(3, 14, 3, 20, 21, 20, 21, 14));
                            g.DrawLine(detail, 12, 3, 12, 15);
                            g.DrawLines(detail, Points(7, 10, 12, 15, 17, 10));
                            break;
                        case "folderimport":
                            g.DrawLines(pen, Points(21, 12, 21, 19, 3, 19, 3, 5, 9, 5, 12, 8, 13, 8));
                            g.DrawLine(pen, 3, 9, 12, 9);
                            g.DrawLine(detail, 18, 3, 18, 13);
                            g.DrawLines(detail, Points(15, 10, 18, 13, 21, 10));
                            break;
                        case "models":
                            g.DrawPolygon(pen, Points(12, 2, 21, 7, 21, 17, 12, 22, 3, 17, 3, 7));
                            g.DrawLines(pen, Points(3, 7, 12, 12, 21, 7));
                            g.DrawLine(pen, 12, 12, 12, 21);
                            break;
                        case "animations":
                            g.DrawRectangle(pen, 3, 4, 18, 16);
                            g.FillPolygon(mark, Points(10, 8, 16, 12, 10, 16));
                            for (int x = 5; x <= 17; x += 12)
                                for (int y = 6; y <= 16; y += 5)
                                    g.FillRectangle(solid, x, y, 2, 2);
                            break;
                        case "textures":
                            g.DrawRectangle(pen, 3, 3, 18, 18);
                            for (int x = 0; x < 3; ++x)
                                for (int y = 0; y < 3; ++y)
                                    if ((x + y) % 2 == 0)
                                        g.FillRectangle(x == 1 ? mark : solid, 3 + x * 6, 3 + y * 6, 6, 6);
                            break;
                        case "backup":
                            g.DrawLines(pen, Points(8, 4, 5, 4, 2, 15, 2, 20, 22, 20, 22, 15, 19, 4, 16, 4));
                            g.DrawLine(pen, 2, 15, 22, 15);
                            g.FillEllipse(solid, 17, 16.5f, 2, 2);
                            g.DrawLine(detail, 12, 3, 12, 11);
                            g.DrawLines(detail, Points(9, 8, 12, 11, 15, 8));
                            break;
                        case "restore":
                            g.DrawArc(pen, 4, 3, 17, 18, -154, 286);
                            g.DrawLines(pen, Points(3, 3, 3, 9, 9, 9));
                            g.DrawLines(detail, Points(13, 8, 13, 13, 16, 15));
                            break;
                        case "backups":
                            g.DrawRectangle(pen, 2, 4, 20, 5);
                            g.DrawLines(pen, Points(4, 9, 4, 20, 20, 20, 20, 9));
                            g.DrawLine(pen, 9, 13, 15, 13);
                            break;
                        case "library":
                            g.DrawLines(pen, Points(3, 10, 3, 5, 9, 5, 12, 8, 19, 8, 19, 10));
                            g.DrawPolygon(pen, Points(6, 11, 22, 11, 19, 20, 3, 20));
                            break;
                        case "language":
                            g.DrawEllipse(pen, 2, 2, 20, 20);
                            g.DrawEllipse(pen, 7.7f, 2, 8.6f, 20);
                            g.DrawLine(pen, 3, 12, 21, 12);
                            break;
                        case "settings":
                            var edge = new PointF[32];
                            for (int i = 0; i < edge.Length; ++i)
                            {
                                double a = (i - 1.5) * Math.PI / 16;
                                double r = (i % 4 == 1 || i % 4 == 2) ? 10 : 7.6;
                                edge[i] = new PointF((float)(12 + r * Math.Cos(a)), (float)(12 + r * Math.Sin(a)));
                            }
                            g.DrawPolygon(pen, edge);
                            g.DrawEllipse(pen, 8.5f, 8.5f, 7, 7);
                            break;
                        case "profiles":
                            g.DrawEllipse(pen, 8, 3, 8, 8);
                            g.DrawArc(pen, 4, 14, 16, 12, 180, 180);
                            g.DrawLine(pen, 4, 20, 20, 20);
                            break;
                        case "conflicts":
                            g.DrawPolygon(pen, Points(12, 3, 22, 20, 2, 20));
                            g.DrawLine(detail, 12, 9, 12, 13);
                            g.FillEllipse(mark, 10.6f, 15, 2.8f, 2.8f);
                            break;
                        case "examples":
                            g.DrawRectangle(pen, 3, 3, 7, 7);
                            g.DrawRectangle(pen, 3, 14, 7, 7);
                            g.DrawRectangle(pen, 14, 14, 7, 7);
                            g.FillPolygon(mark, Points(17.5f, 1.5f, 22.5f, 6.5f, 17.5f, 11.5f, 12.5f, 6.5f));
                            break;
                        case "reload":
                            g.DrawArc(pen, 3, 3, 18, 18, -162, 140);
                            g.DrawLines(pen, Points(21, 3, 21, 9, 15, 9));
                            g.DrawArc(pen, 3, 3, 18, 18, 18, 140);
                            g.DrawLines(pen, Points(3, 15, 9, 15));
                            g.DrawLine(pen, 3, 15, 3, 21);
                            break;
                        case "save":
                            g.DrawPolygon(pen, Points(3, 3, 16, 3, 21, 8, 21, 21, 3, 21));
                            g.DrawLines(pen, Points(8, 3, 8, 9, 15, 9, 15, 3));
                            g.DrawLines(pen, Points(7, 20, 7, 13, 17, 13, 17, 20));
                            break;
                        case "play":
                            g.FillPolygon(solid, Points(6, 2, 22, 12, 6, 22));
                            break;
                        case "more":
                        default:
                            for (int x = 3; x <= 17; x += 7) g.FillEllipse(solid, x, 10, 4, 4);
                            break;
                    }
                }
            }
            finally { g.Restore(state); }
        }
    }
}
