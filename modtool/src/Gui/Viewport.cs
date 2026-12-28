// USM Mod Tool contributors (MIT). Adaptación NATIVE para USMProject.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using UsmModTool.Core;

namespace UsmModTool.Gui
{
    /// <summary>What the preview shows: triangles with their pictures, and the skeleton.</summary>
    public sealed class Scene
    {
        public sealed class Batch
        {
            public float[] Pos, Normal, Uv; public int[] Tris; public Picture Picture, Sphere; public bool Transparent;
            /// <summary>Set when the game draws it with its character shader.</summary>
            public Material Person;
            internal Vertex[] Rest;
        }
        public List<Batch> Batches = new List<Batch>();
        /// <summary>Lines from each bone to its parent, in pairs of points.</summary>
        public float[] Bones = new float[0];
        int[] pairs = new int[0]; Mat[] bind = new Mat[0];
        public V3 Center;
        /// <summary>How far the animation has carried the model: the camera goes with it.</summary>
        public V3 Travel;
        public float Radius = 1;

        public static Scene From(Game game, Pack pack, Entry file, MeshFile mf, Mesh mesh)
        {
            var scene = new Scene();
            V3 lo = new V3(1e9f, 1e9f, 1e9f), hi = new V3(-1e9f, -1e9f, -1e9f);
            var pictures = new Dictionary<uint, Picture>();
            foreach (var s in mesh.Sections)
            {
                var p = mf.Decode(s);
                if (p.Triangles.Length == 0) continue;
                var b = new Batch { Pos = new float[p.Vertices.Length * 3], Normal = new float[p.Vertices.Length * 3], Uv = new float[p.Vertices.Length * 2], Tris = p.Triangles, Rest = p.Vertices };
                for (int i = 0; i < p.Vertices.Length; i++)
                {
                    var v = p.Vertices[i];
                    // The game's X axis points the other way.
                    b.Pos[i * 3] = -v.Pos.X; b.Pos[i * 3 + 1] = v.Pos.Y; b.Pos[i * 3 + 2] = v.Pos.Z;
                    b.Normal[i * 3] = -v.Normal.X; b.Normal[i * 3 + 1] = v.Normal.Y; b.Normal[i * 3 + 2] = v.Normal.Z;
                    b.Uv[i * 2] = v.U; b.Uv[i * 2 + 1] = v.V;
                    lo = new V3(Math.Min(lo.X, -v.Pos.X), Math.Min(lo.Y, v.Pos.Y), Math.Min(lo.Z, v.Pos.Z));
                    hi = new V3(Math.Max(hi.X, -v.Pos.X), Math.Max(hi.Y, v.Pos.Y), Math.Max(hi.Z, v.Pos.Z));
                }
                if (!p.HasNormals) b.Normal = null;
                var m = mf.MaterialOf(s);
                Picture Load(uint hash)
                {
                    if (hash == 0) return null;
                    if (!pictures.TryGetValue(hash, out var pic))
                    {
                        // The pack itself first: after an import its textures exist nowhere else.
                        var own = pack.Find(Tl.Texture, hash);
                        var dds = own != null ? pack.Data(own) : game.Texture(pack, hash);
                        if (dds != null && Dds.Is(dds))
                            try { pic = Dds.Decode(dds); if (pic.W > 1024 || pic.H > 1024) pic = pic.Resize(Math.Min(1024, pic.W), Math.Min(1024, pic.H)); } catch (ToolException) { }
                        pictures[hash] = pic;
                    }
                    return pic;
                }
                if (m != null)
                {
                    b.Picture = Load(m.TextureHash);
                    b.Transparent = !p.Skinned && b.Picture != null && b.Picture.HasAlpha();
                    if (p.Skinned && b.Picture != null && m.Shader.StartsWith("usperson", StringComparison.OrdinalIgnoreCase)) { b.Person = m; if (m.Ink || m.Highlight) b.Sphere = Load(m.SphereHash); }
                }
                scene.Batches.Add(b);
            }
            if (scene.Batches.Count > 0) { scene.Center = (lo + hi) * .5f; scene.Radius = Math.Max(.001f, (hi - lo).Len * .5f); }
            var rig = Rig.Build(mesh, game.Skeleton(pack, file.Hash));
            scene.bind = mesh.Bind;
            if (rig != null && rig.Named) scene.pairs = Enumerable.Range(0, rig.Joints.Length).Where(i => rig.Joints[i].Parent >= 0).SelectMany(i => new[] { i, rig.Joints[i].Parent }).ToArray();
            scene.Bones = new float[scene.pairs.Length * 3];
            scene.Move(null, 0);
            return scene;
        }

        /// <summary>Puts the model where the animation has it; null brings back the rest pose.</summary>
        public void Move(Pose pose, float frame)
        {
            int n = bind.Length;
            float[] m = null;
            if (pose != null && pose.Bones == n && pose.Frames > 0)
            {
                int a = Math.Max(0, Math.Min(pose.Frames - 1, (int)frame)), b = Math.Min(pose.Frames - 1, a + 1), width = n * 16;
                float t = Math.Max(0, Math.Min(1, frame - a));
                m = new float[width];
                for (int i = 0; i < width; i++) m[i] = pose.Matrices[a * width + i] * (1 - t) + pose.Matrices[b * width + i] * t;
            }
            foreach (var q in Batches)
                System.Threading.Tasks.Parallel.For(0, (q.Rest.Length + 511) / 512, part =>
                {
                    for (int i = part * 512; i < Math.Min(q.Rest.Length, part * 512 + 512); i++)
                    {
                        var v = q.Rest[i];
                        float x = v.Pos.X, y = v.Pos.Y, z = v.Pos.Z, nx = v.Normal.X, ny = v.Normal.Y, nz = v.Normal.Z;
                        if (m != null)
                        {
                            float px = 0, py = 0, pz = 0, qx = 0, qy = 0, qz = 0, sum = 0;
                            for (int k = 0; k < 4; k++)
                            {
                                float w = v.Weight(k); int o = v.Bone(k) * 16;
                                if (w <= 0 || o + 16 > m.Length) continue;
                                sum += w;
                                px += w * (x * m[o] + y * m[o + 4] + z * m[o + 8] + m[o + 12]); py += w * (x * m[o + 1] + y * m[o + 5] + z * m[o + 9] + m[o + 13]); pz += w * (x * m[o + 2] + y * m[o + 6] + z * m[o + 10] + m[o + 14]);
                                qx += w * (nx * m[o] + ny * m[o + 4] + nz * m[o + 8]); qy += w * (nx * m[o + 1] + ny * m[o + 5] + nz * m[o + 9]); qz += w * (nx * m[o + 2] + ny * m[o + 6] + nz * m[o + 10]);
                            }
                            if (sum > 0) { x = px / sum; y = py / sum; z = pz / sum; nx = qx; ny = qy; nz = qz; }
                        }
                        q.Pos[i * 3] = -x; q.Pos[i * 3 + 1] = y; q.Pos[i * 3 + 2] = z;
                        if (q.Normal != null) { q.Normal[i * 3] = -nx; q.Normal[i * 3 + 1] = ny; q.Normal[i * 3 + 2] = nz; }
                    }
                });
            double tx = 0, tz = 0; int count = 0; float low = 1e9f, high = -1e9f;
            if (m != null)
                foreach (var q in Batches)
                    for (int i = 0; i < q.Rest.Length; i++) { var r = q.Rest[i].Pos; tx += q.Pos[i * 3] + r.X; low = Math.Min(low, q.Pos[i * 3 + 1]); high = Math.Max(high, q.Pos[i * 3 + 1]); tz += q.Pos[i * 3 + 2] - r.Z; count++; }
            Travel = count == 0 ? new V3(0, 0, 0) : new V3((float)(tx / count), (low + high) * .5f - Center.Y, (float)(tz / count));
            for (int i = 0; i < pairs.Length; i++)
            {
                var p = bind[pairs[i]].Pos;
                if (m != null) { int o = pairs[i] * 16; p = new V3(p.X * m[o] + p.Y * m[o + 4] + p.Z * m[o + 8] + m[o + 12], p.X * m[o + 1] + p.Y * m[o + 5] + p.Z * m[o + 9] + m[o + 13], p.X * m[o + 2] + p.Y * m[o + 6] + p.Z * m[o + 10] + m[o + 14]); }
                Bones[i * 3] = -p.X; Bones[i * 3 + 1] = p.Y; Bones[i * 3 + 2] = p.Z;
            }
        }
    }

    /// <summary>A small OpenGL 1.1 viewer: drag to turn, wheel to zoom, right button to move.</summary>
    internal sealed class Viewport : Control
    {
        const string G = "opengl32.dll";
        [StructLayout(LayoutKind.Sequential)]
        struct Pfd
        {
            public ushort Size, Version; public uint Flags; public byte Type, Color, R, Rs, Gr, Gs, B, Bs, A, As, Accum, Ar, Ag, Ab, Aa, Depth, Stencil, Aux, Layer, Reserved;
            public uint LayerMask, VisibleMask, DamageMask;
        }
        [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr w);
        [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr w, IntPtr dc);
        [DllImport("gdi32.dll")] static extern int ChoosePixelFormat(IntPtr dc, ref Pfd p);
        [DllImport("gdi32.dll")] static extern bool SetPixelFormat(IntPtr dc, int f, ref Pfd p);
        [DllImport("gdi32.dll")] static extern bool SwapBuffers(IntPtr dc);
        [DllImport(G)] static extern IntPtr wglCreateContext(IntPtr dc);
        [DllImport(G)] static extern bool wglMakeCurrent(IntPtr dc, IntPtr rc);
        [DllImport(G)] static extern bool wglDeleteContext(IntPtr rc);
        [DllImport(G)] static extern void glViewport(int x, int y, int w, int h);
        [DllImport(G)] static extern void glClearColor(float r, float g, float b, float a);
        [DllImport(G)] static extern void glClear(uint m);
        [DllImport(G)] static extern void glEnable(uint c);
        [DllImport(G)] static extern void glDisable(uint c);
        [DllImport(G)] static extern void glEnableClientState(uint c);
        [DllImport(G)] static extern void glDisableClientState(uint c);
        [DllImport(G)] static extern void glMatrixMode(uint m);
        [DllImport(G)] static extern void glLoadIdentity();
        [DllImport(G)] static extern void glFrustum(double l, double r, double b, double t, double n, double f);
        [DllImport(G)] static extern void glTranslatef(float x, float y, float z);
        [DllImport(G)] static extern void glRotatef(float a, float x, float y, float z);
        [DllImport(G)] static extern void glColor4f(float r, float g, float b, float a);
        [DllImport(G)] static extern void glLineWidth(float w);
        [DllImport(G)] static extern void glPointSize(float w);
        [DllImport(G)] static extern void glLightfv(uint l, uint p, float[] v);
        [DllImport(G)] static extern void glLightModeli(uint p, int v);
        [DllImport(G)] static extern void glLightModelfv(uint p, float[] v);
        [DllImport(G)] static extern void glBlendFunc(uint a, uint b);
        [DllImport(G)] static extern void glAlphaFunc(uint f, float r);
        [DllImport(G)] static extern void glDepthMask(bool on);
        [DllImport(G)] static extern void glGenTextures(int n, uint[] t);
        [DllImport(G)] static extern void glDeleteTextures(int n, uint[] t);
        [DllImport(G)] static extern void glBindTexture(uint k, uint t);
        [DllImport(G)] static extern void glTexParameteri(uint k, uint p, int v);
        [DllImport(G)] static extern void glTexImage2D(uint k, int level, int inner, int w, int h, int border, uint format, uint type, byte[] px);
        [DllImport(G)] static extern void glVertexPointer(int n, uint type, int stride, IntPtr p);
        [DllImport(G)] static extern void glNormalPointer(uint type, int stride, IntPtr p);
        [DllImport(G)] static extern void glTexCoordPointer(int n, uint type, int stride, IntPtr p);
        [DllImport(G)] static extern void glDrawElements(uint mode, int n, uint type, int[] i);
        [DllImport(G)] static extern void glDrawArrays(uint mode, int first, int n);

        [DllImport(G)] static extern IntPtr wglGetProcAddress([MarshalAs(UnmanagedType.LPStr)] string n);
        [DllImport(G)] static extern void glCullFace(uint m);
        delegate uint CreateShader(uint kind); delegate void ShaderSource(uint s, int n, string[] text, int[] length); delegate void One(uint a); delegate uint CreateProgram(); delegate void Two(uint a, uint b);
        delegate void GetShader(uint s, uint what, out int v); delegate int Where(uint p, [MarshalAs(UnmanagedType.LPStr)] string n); delegate void Int1(int at, int v); delegate void Float4(int at, float x, float y, float z, float w);
        static T Proc<T>(string n) where T : class { var p = wglGetProcAddress(n); return p.ToInt64() >= -1 && p.ToInt64() <= 3 ? null : (T)(object)Marshal.GetDelegateForFunctionPointer(p, typeof(T)); }
        One useProgram, activeTexture; Int1 uniform1i; Float4 uniform4f;
        uint program; int uDiffuse, uSphere, uTint, uMode;

        // The game's own character shader (as USMProject reads it in USM.exe): the texture by the tint of the
        // material, by the alpha of a sphere map that darkens the edges, plus its shine. Then a black shell seen from inside: the ink line.
        const string VertexText = @"#version 120
uniform vec4 mode; // x: outline, y: darken, z: shine, w: alpha test
varying vec2 uv; varying vec2 ball;
void main() {
    vec3 n = normalize(gl_Normal);
    float depth = -(gl_ModelViewMatrix * gl_Vertex).z;
    vec4 p = gl_Vertex;
    if (mode.x > 0.0) p.xyz += n * (depth > 20.0 ? 0.0 : 0.003 * clamp(depth, 1.0, 10.0));
    gl_Position = gl_ModelViewProjectionMatrix * p;
    vec3 seen = gl_NormalMatrix * n;
    ball = vec2(0.5) + vec2(0.5, -0.5) * seen.xy;
    uv = gl_MultiTexCoord0.xy;
}";
        const string PixelText = @"#version 120
uniform sampler2D diffuse; uniform sampler2D sphere; uniform vec4 tint; uniform vec4 mode;
varying vec2 uv; varying vec2 ball;
void main() {
    vec4 c = texture2D(diffuse, uv);
    if (mode.w > 0.0 && c.a <= 0.0) discard;
    if (mode.x > 0.0) { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }
    vec4 s = texture2D(sphere, clamp(ball, 0.004, 0.996));
    gl_FragColor = vec4(c.rgb * tint.rgb * mix(1.0, s.a, mode.y) + s.rgb * mode.z, c.a);
}";
        void Prepare()
        {
            program = 0;
            var create = Proc<CreateShader>("glCreateShader"); var source = Proc<ShaderSource>("glShaderSource"); var compile = Proc<One>("glCompileShader"); var attach = Proc<Two>("glAttachShader");
            var make = Proc<CreateProgram>("glCreateProgram"); var link = Proc<One>("glLinkProgram"); var ask = Proc<GetShader>("glGetProgramiv"); var where = Proc<Where>("glGetUniformLocation");
            useProgram = Proc<One>("glUseProgram"); activeTexture = Proc<One>("glActiveTexture"); uniform1i = Proc<Int1>("glUniform1i"); uniform4f = Proc<Float4>("glUniform4f");
            if (create == null || source == null || compile == null || attach == null || make == null || link == null || ask == null || where == null || useProgram == null || activeTexture == null || uniform1i == null || uniform4f == null) return;
            uint p = make();
            foreach (var k in new[] { (0x8B31u, VertexText), (0x8B30u, PixelText) }) { uint s = create(k.Item1); source(s, 1, new[] { k.Item2 }, null); compile(s); attach(p, s); }
            link(p); ask(p, 0x8B82, out int ok);
            if (ok == 0) return;
            program = p; uDiffuse = where(p, "diffuse"); uSphere = where(p, "sphere"); uTint = where(p, "tint"); uMode = where(p, "mode");
        }
        /// <summary>False on a computer whose graphics driver has no shaders.</summary>
        public bool HasShaders => program != 0;
        bool gameLook = true, outline = true;
        public bool GameShaders { get => gameLook; set { gameLook = value; Invalidate(); } }
        public bool Outline { get => outline; set { outline = value; Invalidate(); } }

        IntPtr dc, rc;
        Scene scene;
        uint[] textures = new uint[0];
        bool bones, solid = true;
        float yaw, pitch = 5, distance = 3;
        V3 target;
        Point last;

        public Viewport()
        {
            SetStyle(ControlStyles.Opaque | ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
            BackColor = Theme.Well; ForeColor = Theme.Soft; TabStop = true; AccessibleRole = AccessibleRole.Graphic;
        }
        protected override CreateParams CreateParams { get { var p = base.CreateParams; p.ClassStyle |= 0x20; p.Style |= 0x06000000; return p; } }

        public bool ShowBones { get => bones; set { bones = value; Invalidate(); } }
        public bool ShowModel { get => solid; set { solid = value; Invalidate(); } }

        // OpenGL reads the vertices later than the call that names them, so the collector must not move them.
        readonly Dictionary<float[], GCHandle> pinned = new Dictionary<float[], GCHandle>();
        IntPtr Fixed(float[] a)
        {
            if (!pinned.TryGetValue(a, out var h)) pinned[a] = h = GCHandle.Alloc(a, GCHandleType.Pinned);
            return h.AddrOfPinnedObject();
        }
        void Unpin() { foreach (var h in pinned.Values) h.Free(); pinned.Clear(); }

        public void Show(Scene s, bool keepView = false)
        {
            Unpin();
            scene = s;
            if (rc != IntPtr.Zero) { wglMakeCurrent(dc, rc); Upload(); }
            if (!keepView) Center();
            Invalidate();
        }
        public void Center() { if (scene != null) { yaw = 0; pitch = 5; distance = scene.Radius * 2.4f; target = scene.Center; } Invalidate(); }
        void Zoom(double steps) { if (scene != null) { distance = Math.Max(scene.Radius * .05f, Math.Min(scene.Radius * 20, distance * (float)Math.Pow(.88, steps))); Invalidate(); } }
        protected override bool IsInputKey(Keys k) => k == Keys.Left || k == Keys.Right || k == Keys.Up || k == Keys.Down || base.IsInputKey(k);
        protected override void OnKeyDown(KeyEventArgs e)
        {
            base.OnKeyDown(e);
            if (scene == null || e.Alt || e.Control) return;
            switch (e.KeyCode)
            {
                case Keys.Left: yaw -= 6; break; case Keys.Right: yaw += 6; break;
                case Keys.Up: pitch = Math.Max(-89, pitch - 6); break; case Keys.Down: pitch = Math.Min(89, pitch + 6); break;
                case Keys.Add: case Keys.Oemplus: Zoom(1); break; case Keys.Subtract: case Keys.OemMinus: Zoom(-1); break; case Keys.Home: Center(); break;
                default: return;
            }
            e.Handled = true; Invalidate();
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            dc = GetDC(Handle);
            var p = new Pfd { Size = (ushort)Marshal.SizeOf(typeof(Pfd)), Version = 1, Flags = 0x25, Color = 32, Depth = 24 };
            int f = ChoosePixelFormat(dc, ref p);
            if (f != 0 && SetPixelFormat(dc, f, ref p)) rc = wglCreateContext(dc);
            if (rc != IntPtr.Zero && wglMakeCurrent(dc, rc)) { Prepare(); Upload(); }
        }
        protected override void OnHandleDestroyed(EventArgs e)
        {
            if (rc != IntPtr.Zero) { wglMakeCurrent(IntPtr.Zero, IntPtr.Zero); wglDeleteContext(rc); rc = IntPtr.Zero; }
            Unpin();
            if (dc != IntPtr.Zero) { ReleaseDC(Handle, dc); dc = IntPtr.Zero; }
            base.OnHandleDestroyed(e);
        }

        void Upload()
        {
            if (textures.Length > 0) glDeleteTextures(textures.Length, textures);
            textures = new uint[0];
            if (scene == null) return;
            var pictures = scene.Batches.SelectMany(b => new[] { b.Picture, b.Sphere }).Where(p => p != null).Distinct().ToList();
            var ids = new uint[pictures.Count];
            if (ids.Length > 0) glGenTextures(ids.Length, ids);
            for (int i = 0; i < ids.Length; i++)
            {
                // OpenGL 1.1 wants powers of two.
                int Up(int v) { int r = 1; while (r < v) r *= 2; return r; }
                var p = pictures[i];
                if (Up(p.W) != p.W || Up(p.H) != p.H) p = p.Resize(Up(p.W), Up(p.H));
                glBindTexture(0x0DE1, ids[i]);
                glTexParameteri(0x0DE1, 0x2801, 0x2601); glTexParameteri(0x0DE1, 0x2800, 0x2601);
                glTexImage2D(0x0DE1, 0, 0x1908, p.W, p.H, 0, Bgra, 0x1401, p.Px);
            }
            textures = ids;
            of = pictures.Select((p, i) => (p, i)).ToDictionary(x => x.p, x => ids[x.i]);
        }
        const uint Bgra = 0x80E1; // blue first, like the pictures
        Dictionary<Picture, uint> of = new Dictionary<Picture, uint>();
        uint Id(Picture p) => p != null && of.TryGetValue(p, out var t) ? t : 0;

        protected override void OnPaint(PaintEventArgs e)
        {
            if (rc == IntPtr.Zero || !wglMakeCurrent(dc, rc))
            {
                e.Graphics.Clear(BackColor);
                Theme.Wrapped(e.Graphics, L.T("This computer cannot show 3D here (OpenGL is not available)."), Theme.Body, Theme.Soft, new Rectangle(8, Height / 2, Math.Max(1, Width - 16), Height / 2), true);
                return;
            }
            int w = Math.Max(1, ClientSize.Width), h = Math.Max(1, ClientSize.Height);
            glViewport(0, 0, w, h);
            glClearColor(BackColor.R / 255f, BackColor.G / 255f, BackColor.B / 255f, 1);
            glClear(0x4100);
            if (scene != null) Draw(w, h);
            SwapBuffers(dc);
        }

        void Draw(int w, int h)
        {
            float near = Math.Max(distance * .02f, scene.Radius * .002f), far = distance + scene.Radius * 6, half = near * .4f;
            glMatrixMode(0x1701); glLoadIdentity();
            float ax = w >= h ? half * w / h : half, ay = w >= h ? half : half * h / w;
            glFrustum(-ax, ax, -ay, ay, near, far);
            glMatrixMode(0x1700); glLoadIdentity();
            glLightfv(0x4000, 0x1203, new[] { .35f, .6f, 1f, 0f });
            glLightfv(0x4000, 0x1201, new[] { .75f, .75f, .75f, 1f });
            glLightModelfv(0x0B53, new[] { .5f, .5f, .5f, 1f });
            glLightModeli(0x0B52, 1);
            glTranslatef(0, 0, -distance); glRotatef(pitch, 1, 0, 0); glRotatef(yaw, 0, 1, 0); glTranslatef(-target.X - scene.Travel.X, -target.Y - scene.Travel.Y, -target.Z - scene.Travel.Z);
            glEnable(0x0B71); glEnable(0x4000); glEnable(0x0B57); glEnable(0x0BA1);
            glEnableClientState(0x8074);
            if (solid)
                for (int pass = 0; pass < 2; pass++)
                    foreach (var b in scene.Batches.Where(b => b.Transparent == (pass == 1)))
                    {
                        uint id = Id(b.Picture);
                        if (gameLook && program != 0 && b.Person != null && b.Normal != null && id != 0) { if (pass == 0) Person(b, id); continue; }
                        if (b.Normal != null) { glEnable(0x0B50); glEnableClientState(0x8075); glNormalPointer(0x1406, 0, Fixed(b.Normal)); } else { glDisable(0x0B50); glDisableClientState(0x8075); }
                        if (id != 0) { glEnable(0x0DE1); glBindTexture(0x0DE1, id); glEnableClientState(0x8078); glTexCoordPointer(2, 0x1406, 0, Fixed(b.Uv)); } else { glDisable(0x0DE1); glDisableClientState(0x8078); }
                        if (pass == 1) { glEnable(0x0BE2); glBlendFunc(0x0302, 0x0303); glEnable(0x0BC0); glAlphaFunc(0x0204, .03f); glDepthMask(false); }
                        glColor4f(id != 0 ? 1 : .72f, id != 0 ? 1 : .74f, id != 0 ? 1 : .78f, 1);
                        glVertexPointer(3, 0x1406, 0, Fixed(b.Pos));
                        glDrawElements(4, b.Tris.Length, 0x1405, b.Tris);
                    }
            glDepthMask(true); glDisable(0x0BE2); glDisable(0x0BC0); glDisable(0x0DE1); glDisable(0x0B50); glDisableClientState(0x8075); glDisableClientState(0x8078);
            if (bones && scene.Bones.Length > 0)
            {
                glDisable(0x0B71);
                glVertexPointer(3, 0x1406, 0, Fixed(scene.Bones));
                glLineWidth(2); glColor4f(1, .75f, .1f, 1); glDrawArrays(1, 0, scene.Bones.Length / 3);
                glPointSize(5); glColor4f(1, .25f, .2f, 1); glDrawArrays(0, 0, scene.Bones.Length / 3);
            }
        }

        void Person(Scene.Batch b, uint id)
        {
            var m = b.Person; uint ball = Id(b.Sphere);
            glDisable(0x0B50); glDisable(0x0BE2); glDisable(0x0BC0);
            glEnableClientState(0x8075); glNormalPointer(0x1406, 0, Fixed(b.Normal));
            glEnableClientState(0x8078); glTexCoordPointer(2, 0x1406, 0, Fixed(b.Uv));
            glVertexPointer(3, 0x1406, 0, Fixed(b.Pos));
            useProgram(program);
            activeTexture(0x84C1); glBindTexture(0x0DE1, ball != 0 ? ball : id); activeTexture(0x84C0); glBindTexture(0x0DE1, id);
            uniform1i(uDiffuse, 0); uniform1i(uSphere, 1);
            uniform4f(uTint, m.Tint[0], m.Tint[1], m.Tint[2], 1);
            glEnable(0x0B44);
            if (m.Blend == 2) { glEnable(0x0BE2); glBlendFunc(0x0302, 0x0303); }
            glCullFace(0x0405); uniform4f(uMode, 0, m.Ink && ball != 0 ? 1 : 0, m.Highlight && ball != 0 ? 1 : 0, m.Blend != 0 ? 1 : 0);
            glDrawElements(4, b.Tris.Length, 0x1405, b.Tris);
            glDisable(0x0BE2);
            if (outline && m.Outline) { glCullFace(0x0404); uniform4f(uMode, 1, 0, 0, m.Blend != 0 ? 1 : 0); glDrawElements(4, b.Tris.Length, 0x1405, b.Tris); }
            glDisable(0x0B44);
            useProgram(0);
        }

        protected override void OnMouseDown(MouseEventArgs e) { Focus(); last = e.Location; base.OnMouseDown(e); }
        protected override void OnMouseMove(MouseEventArgs e)
        {
            int dx = e.X - last.X, dy = e.Y - last.Y;
            last = e.Location;
            if (scene != null && e.Button == MouseButtons.Left) { yaw += dx * .5f; pitch = Math.Max(-89, Math.Min(89, pitch + dy * .5f)); Invalidate(); }
            else if (scene != null && (e.Button == MouseButtons.Right || e.Button == MouseButtons.Middle))
            {
                float k = distance * .8f / Math.Max(1, Math.Min(Width, Height)), a = yaw * (float)Math.PI / 180;
                target += new V3(-dx * k * (float)Math.Cos(a), dy * k, -dx * k * (float)Math.Sin(a));
                Invalidate();
            }
            base.OnMouseMove(e);
        }
        protected override void OnMouseWheel(MouseEventArgs e)
        {
            Zoom(e.Delta / 120.0);
            base.OnMouseWheel(e);
        }
    }
}
