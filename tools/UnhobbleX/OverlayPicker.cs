// OverlayPicker.cs - the panel's control for where the in-game overlay sits (loader/par_overlay_gfx.c, ParCtl.overlay_pos, docs/OVERLAY.md).  A small picture of the game's screen with the
// overlay card on it: click or drag to put the card anywhere, click one of the eight dots for a corner or the middle of an edge.  Painted by hand like the panel's other controls; the logic
// (what the numbers mean, snapping, names) is in Overlay.cs and has no controls in it.
// Keep this C# 5 compatible like the rest of the panel (the build uses the compiler that ships with .NET Framework 4).
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace UnhobbleX
{
    sealed class PositionEventArgs : EventArgs
    {
        public readonly int X, Y;                       // permille, see OvlPos
        public PositionEventArgs(int x, int y) { X = x; Y = y; }
    }

    class OverlayPicker : Control
    {
        public event EventHandler<PositionEventArgs> PositionChosen;

        // What the card is drawn like: the real simple card is 272 x 108 on a 1920 x 1080 picture, the full one about 272 x 430.
        const double CardW = 272.0 / 1920.0, SimpleH = 108.0 / 1080.0, FullH = 430.0 / 1080.0, MarginH = 12.0 / 1080.0;
        const int SnapPermille = 40, StepPermille = 50;     // snapping reach (4 % of the room) and a key press (5 %)
        static readonly Color ScreenFill = Color.FromArgb(24, 26, 30), ScreenEdge = Color.FromArgb(70, 76, 88), Guide = Color.FromArgb(40, 44, 52), DotColor = Color.FromArgb(110, 118, 132);
        static readonly Color CardFill = Color.FromArgb(52, 60, 76), CardEdge = Color.FromArgb(150, 170, 205), CardInk = Color.FromArgb(120, 140, 175), Accent = Color.FromArgb(70, 200, 120), FocusRing = Color.FromArgb(59, 130, 246);

        int px, py;                                     // the position shown (permille)
        bool usable, full, dragging, hot;
        bool overlayOn = true;
        // Appearance only: an off overlay can still be positioned for later.
        public bool OverlayOn { get { return overlayOn; } set { if(overlayOn==value)return; overlayOn=value; Invalidate(); } }
        int hotDot = -1;                                // the dot under the pointer
        Point grab;                                     // where in the card the drag took hold, relative to the card's centre (so the card does not jump under the pointer)

        public OverlayPicker()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable | ControlStyles.StandardClick, true);
            TabStop = true; AccessibleName = "Overlay position"; AccessibleRole = AccessibleRole.Slider;
        }

        public int X { get { return px; } }
        public int Y { get { return py; } }
        public bool Dragging { get { return dragging; } }

        // The values the control block has now.  Nothing is repainted while they are the same (the refresh timer calls this every quarter second), and nothing changes during a drag:
        // the picker owns the position until the button is up.
        public void SetState(int x, int y, bool isUsable, bool isFull)
        {
            if (dragging) return;
            x = OvlPos.Clamp(x); y = OvlPos.Clamp(y);
            if (x == px && y == py && isUsable == usable && isFull == full) return;
            px = x; py = y; usable = isUsable; full = isFull;
            if (!usable) { dragging = false; hot = false; hotDot = -1; Cursor = Cursors.Default; }
            AccessibleDescription = OvlPos.Name(px, py);
            Invalidate();
        }

        // ---- geometry: the picture of the screen, the card on it, and the dots
        RectangleF Screen() { return new RectangleF(0.5f, 0.5f, Math.Max(1, ClientSize.Width - 2), Math.Max(1, ClientSize.Height - 2)); }
        SizeF CardSize(RectangleF s) { return new SizeF((float)(s.Width * CardW), (float)(s.Height * (full ? FullH : SimpleH))); }
        float EdgeMargin(RectangleF s) { return Math.Max(2f, (float)(s.Height * MarginH)); }
        // the card's top-left for a position, and the centre it has there
        PointF CardOrigin(RectangleF s, int x, int y)
        {
            SizeF c = CardSize(s); float m = EdgeMargin(s);
            return new PointF(s.X + m + (s.Width - c.Width - 2 * m) * x / OvlPos.Max, s.Y + m + (s.Height - c.Height - 2 * m) * y / OvlPos.Max);
        }
        PointF CardCentre(RectangleF s, int x, int y) { SizeF c = CardSize(s); PointF o = CardOrigin(s, x, y); return new PointF(o.X + c.Width / 2, o.Y + c.Height / 2); }
        // the position that puts the card's centre at (cx, cy), unsnapped and clamped
        void PositionFor(RectangleF s, float cx, float cy, out int x, out int y)
        {
            SizeF c = CardSize(s); float m = EdgeMargin(s);
            float rw = s.Width - c.Width - 2 * m, rh = s.Height - c.Height - 2 * m;
            x = rw > 0 ? OvlPos.Clamp((int)Math.Round((cx - c.Width / 2 - s.X - m) / rw * OvlPos.Max)) : 0;
            y = rh > 0 ? OvlPos.Clamp((int)Math.Round((cy - c.Height / 2 - s.Y - m) / rh * OvlPos.Max)) : 0;
        }
        int DotAt(Point p)
        {
            RectangleF s = Screen(); float reach = Math.Max(6f, s.Height / 9f);
            for (int i = 0; i < OvlPos.Count; i++)
            {
                int ax, ay; OvlPos.Anchor(i, out ax, out ay);
                PointF c = CardCentre(s, ax, ay);
                if ((p.X - c.X) * (p.X - c.X) + (p.Y - c.Y) * (p.Y - c.Y) <= reach * reach) return i;
            }
            return -1;
        }

        // ---- the mouse: a press puts the card's centre under the pointer (on a dot: exactly there), moving with the button down drags it
        void Choose(int x, int y)
        {
            if (x == px && y == py) return;
            px = x; py = y; AccessibleDescription = OvlPos.Name(px, py);
            Invalidate();
            if (PositionChosen != null) PositionChosen(this, new PositionEventArgs(px, py));
        }
        void Follow(Point p, bool snap)
        {
            int x, y;
            PositionFor(Screen(), p.X - grab.X, p.Y - grab.Y, out x, out y);
            if (snap) { x = OvlPos.Snap(x, SnapPermille); y = OvlPos.Snap(y, SnapPermille); }
            Choose(x, y);
        }
        protected override void OnMouseDown(MouseEventArgs e)
        {
            base.OnMouseDown(e);
            if (!usable || e.Button != MouseButtons.Left) return;
            Focus();
            RectangleF s = Screen(); PointF c = CardCentre(s, px, py);
            SizeF cs = CardSize(s);
            bool onCard = Math.Abs(e.X - c.X) <= cs.Width / 2 && Math.Abs(e.Y - c.Y) <= cs.Height / 2;
            grab = onCard ? new Point((int)Math.Round(e.X - c.X), (int)Math.Round(e.Y - c.Y)) : Point.Empty;       // taken by the card: it follows without jumping; anywhere else: it jumps to the pointer
            dragging = true; Capture = true; Cursor = Cursors.SizeAll;
            if (onCard) { Invalidate(); return; }
            int d = DotAt(e.Location);
            if (d >= 0) { int ax, ay; OvlPos.Anchor(d, out ax, out ay); Choose(ax, ay); }
            else Follow(e.Location, (ModifierKeys & Keys.Shift) == 0);
        }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            base.OnMouseMove(e);
            if (!usable) return;
            if (dragging) { Follow(e.Location, (ModifierKeys & Keys.Shift) == 0); return; }
            int d = DotAt(e.Location);
            if (d != hotDot || !hot) { hotDot = d; hot = true; Cursor = Cursors.Hand; Invalidate(); }
        }
        protected override void OnMouseUp(MouseEventArgs e)
        {
            base.OnMouseUp(e);
            if (!dragging) return;
            dragging = false; Capture = false; Cursor = usable ? Cursors.Hand : Cursors.Default; Invalidate();
        }
        protected override void OnMouseLeave(EventArgs e) { base.OnMouseLeave(e); if (hot || hotDot >= 0) { hot = false; hotDot = -1; Invalidate(); } }
        protected override void OnLostFocus(EventArgs e) { base.OnLostFocus(e); Invalidate(); }
        protected override void OnGotFocus(EventArgs e) { base.OnGotFocus(e); Invalidate(); }

        // ---- the keyboard: arrow keys move the card by 5 % of the room (so the edges and the middle are stops on the way); Home is the top-left corner
        protected override bool IsInputKey(Keys key)
        {
            switch (key & Keys.KeyCode) { case Keys.Left: case Keys.Right: case Keys.Up: case Keys.Down: case Keys.Home: return true; }
            return base.IsInputKey(key);
        }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (!usable) return;
            int x = px, y = py;
            switch (e.KeyCode)
            {
                case Keys.Left: x = StepTo(px, -1); break;
                case Keys.Right: x = StepTo(px, 1); break;
                case Keys.Up: y = StepTo(py, -1); break;
                case Keys.Down: y = StepTo(py, 1); break;
                case Keys.Home: x = 0; y = 0; break;
                default: return;
            }
            e.Handled = true; e.SuppressKeyPress = true;
            Choose(x, y);
        }
        // the next stop in a direction: a multiple of 5 % (0, 5, ... 50 ... 100), so a free position goes to the stop beside it first
        static int StepTo(int v, int dir)
        {
            int r = v % StepPermille;
            int t = dir > 0 ? v - r + StepPermille : (r == 0 ? v - StepPermille : v - r);
            return OvlPos.Clamp(t);
        }

        // ---- painting
        static GraphicsPath Round(RectangleF r, float rad)
        {
            var p = new GraphicsPath(); float d = Math.Min(rad * 2, Math.Min(r.Width, r.Height));
            if (d < 1f) { p.AddRectangle(r); return p; }
            p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.Right - d, r.Y, d, d, 270, 90); p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90); p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
            p.CloseFigure();
            return p;
        }
        static Color Dim(Color c, bool on) { return on ? c : Color.FromArgb((int)(c.R * 0.55 + 100), (int)(c.G * 0.55 + 100), (int)(c.B * 0.55 + 100)); }
        Color PreviewColor(Color c)
        {
            if(overlayOn || !usable)return c;
            int gray=(int)Math.Round((c.R*0.299+c.G*0.587+c.B*0.114)*0.65+255*0.35);
            return Color.FromArgb(c.A,gray,gray,gray);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            Graphics g = e.Graphics; g.Clear(Parent != null ? Parent.BackColor : BackColor);
            if (ClientSize.Width < 24 || ClientSize.Height < 14) return;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            RectangleF s = Screen(); bool on = usable;
            using (GraphicsPath sp = Round(s, 4f))
            {
                using (var b = new SolidBrush(PreviewColor(on ? ScreenFill : Color.FromArgb(150, 154, 162)))) g.FillPath(b, sp);
                using (var pen = new Pen(PreviewColor(Focused && on ? FocusRing : (on ? ScreenEdge : Color.FromArgb(176, 180, 188))), Focused && on ? 2f : 1f)) g.DrawPath(pen, sp);
            }
            using (var pen = new Pen(PreviewColor(on ? Guide : Color.FromArgb(160, 164, 172)), 1f) { DashStyle = DashStyle.Dash })       // the lines through the middle: where the snapping lands
            {
                g.DrawLine(pen, s.X + s.Width / 2, s.Y + 3, s.X + s.Width / 2, s.Bottom - 3);
                g.DrawLine(pen, s.X + 3, s.Y + s.Height / 2, s.Right - 3, s.Y + s.Height / 2);
            }
            float dr = Math.Max(2f, s.Height / 30f);
            // Visual markers belong to the screen edges, independent of card size.
            // Keep CardCentre/DotAt and the placement/snapping geometry unchanged.
            float inset = dr + 2f;
            for (int i = 0; i < OvlPos.Count; i++)
            {
                int ax, ay; OvlPos.Anchor(i, out ax, out ay);
                PointF c = new PointF(s.Left + inset + (s.Width - 2 * inset) * ax / OvlPos.Max,
                                      s.Top + inset + (s.Height - 2 * inset) * ay / OvlPos.Max);
                bool lit = on && i == hotDot;
                using (var b = new SolidBrush(PreviewColor(lit ? Accent : (on ? DotColor : Color.FromArgb(190, 194, 202))))) g.FillEllipse(b, c.X - dr, c.Y - dr, dr * 2, dr * 2);
            }
            SizeF cs = CardSize(s); PointF o = CardOrigin(s, px, py); var card = new RectangleF(o.X, o.Y, cs.Width, cs.Height);
            using (GraphicsPath cp = Round(card, 2f))
            {
                using (var b = new SolidBrush(PreviewColor(on ? CardFill : Color.FromArgb(120, 124, 132)))) g.FillPath(b, cp);
                using (var pen = new Pen(PreviewColor(dragging ? Color.White : (on ? CardEdge : Color.FromArgb(176, 180, 188))), dragging ? 1.6f : 1f)) g.DrawPath(pen, cp);
            }
            using (var b = new SolidBrush(PreviewColor(Dim(Accent, on))))                                                                // the mode bar at the top of the real card
                g.FillRectangle(b, card.X + 1.5f, card.Y + 1f, Math.Max(1f, card.Width - 3f), Math.Max(2f, card.Height * 0.14f));
            using (var b = new SolidBrush(PreviewColor(Dim(CardInk, on))))                                                                 // the rows of numbers
            {
                int rows = full ? 7 : 3; float top = card.Y + Math.Max(2f, card.Height * 0.12f), avail = card.Height * (full ? 0.78f : 0.55f), step = avail / rows, th = Math.Max(1f, step * 0.45f);
                for (int i = 0; i < rows; i++) g.FillRectangle(b, card.X + card.Width * 0.12f, top + i * step, card.Width * (i % 2 == 0 ? 0.62f : 0.42f), th);
            }
        }

        protected override Size DefaultSize { get { return new Size(192, 108); } }
    }
}
