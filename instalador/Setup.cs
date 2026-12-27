// Instalador de PACKARDO: un solo exe con los plugins adentro.
// Opciones: /S (silencioso)  /uninstall  /dest:CARPETA (prueba: escribe solo ahi, sin registro)  /shot:ARCHIVO
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

[assembly: AssemblyTitle("PACKARDO Setup")]
[assembly: AssemblyProduct("PACKARDO")]
[assembly: AssemblyCompany("ARDOPOLIS")]
[assembly: AssemblyFileVersion("1.0.0.0")]
[assembly: AssemblyVersion("1.0.0.0")]

class Part
{
    public string Folder, Title, Info; public bool Obs;
    public Part(string f, string t, string i, bool obs) { Folder = f; Title = t; Info = i; Obs = obs; }
}

static class Core
{
    public const string Version = "1.0.0", RegKey = @"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\PACKARDO";
    public static string Dest; // null = instalacion real
    public static readonly Part[] Parts = {
        new Part("efectARDOPOLIS.vst3", "efectARDOPOLIS", "Efectos", false),
        new Part("autoTROLL.vst3", "autoTROLL", "Afina la voz en tiempo real y agrega vibrato", false),
        new Part("QUE MIERDA ESTOY ESCUCHANDO.vst3", "QUE MIERDA ESTOY ESCUCHANDO?", "Dice tonalidad, BPM y acorde", false),
        new Part("AHI SE ESCUCHA MEJOR.vst3", "AHI SE ESCUCHA MEJOR?", "Manda el audio de FL Studio a OBS", false),
        new Part("ahi-se-escucha-mejor", "Receptor para OBS 33", "Necesario para AHI SE ESCUCHA MEJOR?", true) };

    static string Root(string real, string test) { return Dest == null ? real : Path.Combine(Dest, test); }
    public static string Vst { get { return Root(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonProgramFiles), "VST3"), "VST3"); } }
    public static string Obs { get { return Root(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), @"obs-studio\plugins"), "obs-plugins"); } }
    public static string App { get { return Root(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "PACKARDO"), "PACKARDO"); } }
    public static string Target(Part p) { return Path.Combine(p.Obs ? Obs : Vst, p.Folder); }
    static string ListFile { get { return Path.Combine(App, "instalado.txt"); } }

    public static string Busy()
    {
        if (Dest != null) return null;
        var open = new List<string>();
        if (Process.GetProcessesByName("FL64").Length > 0 || Process.GetProcessesByName("FL").Length > 0) open.Add("FL Studio");
        if (Process.GetProcessesByName("obs64").Length > 0) open.Add("OBS");
        return open.Count == 0 ? null : string.Join(" y ", open.ToArray());
    }

    public static bool HasObs()
    {
        return Dest != null || File.Exists(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), @"obs-studio\bin\64bit\obs64.exe"));
    }

    static List<string> Installed()
    {
        return File.Exists(ListFile) ? new List<string>(File.ReadAllLines(ListFile)) : new List<string>();
    }

    static string Hash(string file)
    {
        using (var sha = SHA256.Create()) using (var f = File.OpenRead(file)) return BitConverter.ToString(sha.ComputeHash(f)).Replace("-", "").ToLowerInvariant();
    }

    static void Discard(string dir)
    {
        try { if (Directory.Exists(dir)) Directory.Delete(dir, true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
    }

    public static void Install(ICollection<Part> chosen, Action<int, string> progress)
    {
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("payload.zip"))
        using (var zip = new ZipArchive(stream, ZipArchiveMode.Read))
        {
            var hashes = new Dictionary<string, string>();
            using (var r = new StreamReader(zip.GetEntry("hashes.txt").Open()))
                for (string line; (line = r.ReadLine()) != null;) if (line.Length > 66) hashes[line.Substring(66)] = line.Substring(0, 64);

            int done = 0;
            var list = Installed();
            foreach (var p in chosen)
            {
                progress(done * 100 / (chosen.Count + 1), "Instalando " + p.Title);
                string target = Target(p), root = Path.GetDirectoryName(target), fresh = Path.Combine(root, "packardo-nuevo"), old = Path.Combine(root, "packardo-anterior");
                Directory.CreateDirectory(root);
                if (Directory.Exists(fresh)) Directory.Delete(fresh, true);
                if (Directory.Exists(old)) Directory.Delete(old, true);
                int files = 0; bool had = false;
                try
                {
                foreach (var e in zip.Entries)
                {
                    string name = e.FullName.Replace('\\', '/'), prefix = p.Folder + "/";
                    if (!name.StartsWith(prefix, StringComparison.Ordinal) || name.EndsWith("/")) continue;
                    string to = Path.GetFullPath(Path.Combine(fresh, name.Substring(prefix.Length)));
                    if (!to.StartsWith(Path.GetFullPath(fresh) + "\\", StringComparison.OrdinalIgnoreCase)) throw new IOException("Paquete invalido");
                    Directory.CreateDirectory(Path.GetDirectoryName(to));
                    using (var a = e.Open()) using (var b = File.Create(to)) a.CopyTo(b);
                    if (!hashes.ContainsKey(name) || Hash(to) != hashes[name]) throw new IOException("Archivo danado: " + name);
                    ++files;
                }
                if (files == 0) throw new IOException("Falta en el paquete: " + p.Title);
                // Se cambia recien con todo verificado; si falla, vuelve la version anterior.
                had = Directory.Exists(target);
                if (had) Directory.Move(target, old);
                try { Directory.Move(fresh, target); }
                catch { if (had) Directory.Move(old, target); throw; }
                }
                catch { Discard(fresh); throw; } // que no quede una copia a medias donde FL Studio busca plugins
                if (had) Directory.Delete(old, true);
                if (!list.Contains(p.Folder)) list.Add(p.Folder);
                Directory.CreateDirectory(App);
                File.WriteAllLines(ListFile, list.ToArray());
                ++done;
            }
        }
        progress(95, "Terminando");
        string self = Application.ExecutablePath, copy = Path.Combine(App, "PACKARDO-Setup.exe");
        if (!string.Equals(self, copy, StringComparison.OrdinalIgnoreCase)) File.Copy(self, copy, true);
        if (Dest == null)
            using (var k = Registry.LocalMachine.CreateSubKey(RegKey))
            {
                k.SetValue("DisplayName", "PACKARDO (plugins para FL Studio)"); k.SetValue("DisplayVersion", Version); k.SetValue("Publisher", "ARDOPOLIS");
                k.SetValue("InstallLocation", App); k.SetValue("UninstallString", "\"" + copy + "\" /uninstall"); k.SetValue("QuietUninstallString", "\"" + copy + "\" /uninstall /S");
                k.SetValue("NoModify", 1); k.SetValue("NoRepair", 1);
            }
        progress(100, "Listo");
    }

    // Borra solo las carpetas que este instalador anoto.
    public static void Uninstall()
    {
        var list = Installed();
        foreach (var p in Parts)
            if (list.Contains(p.Folder) && Directory.Exists(Target(p))) Directory.Delete(Target(p), true);
        if (File.Exists(ListFile)) File.Delete(ListFile);
        if (Dest == null) Registry.LocalMachine.DeleteSubKey(RegKey, false);
        string exe = Path.Combine(App, "PACKARDO-Setup.exe");
        if (!File.Exists(exe)) return;
        if (!string.Equals(exe, Application.ExecutablePath, StringComparison.OrdinalIgnoreCase)) { File.Delete(exe); Directory.Delete(App, false); return; }
        // El exe no puede borrarse mientras corre.
        Process.Start(new ProcessStartInfo("cmd.exe", "/c ping -n 3 127.0.0.1 >nul & del /q \"" + exe + "\" & rmdir \"" + App + "\"") { CreateNoWindow = true, UseShellExecute = false, WorkingDirectory = Path.GetTempPath() });
    }
}

class SetupForm : Form
{
    static readonly Color Back = Color.FromArgb(14, 21, 38), Panel = Color.FromArgb(24, 36, 62), Cyan = Color.FromArgb(53, 233, 245), Violet = Color.FromArgb(166, 107, 250), Soft = Color.FromArgb(185, 199, 226);
    readonly List<CheckBox> checks = new List<CheckBox>();
    readonly Button go = new Button();
    readonly ProgressBar bar = new ProgressBar();
    readonly Label status = new Label();
    bool finished, working;

    public SetupForm()
    {
        Text = "PACKARDO Setup"; BackColor = Back; ForeColor = Color.White; FormBorderStyle = FormBorderStyle.FixedSingle; MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen; AutoScaleDimensions = new SizeF(96, 96); AutoScaleMode = AutoScaleMode.Dpi; ClientSize = new Size(560, 520); Font = new Font("Segoe UI", 10);
        Controls.Add(new Label { Text = "PACKARDO", Font = new Font("Segoe UI Black", 32), ForeColor = Cyan, Location = new Point(24, 14), Size = new Size(512, 62) });
        Controls.Add(new Label { Text = "4 plugins VST3 para FL Studio (64 bits)", ForeColor = Soft, Location = new Point(30, 78), Size = new Size(500, 24) });
        Controls.Add(new Label { BackColor = Violet, Location = new Point(30, 108), Size = new Size(500, 3) });
        int y = 124;
        foreach (var p in Core.Parts)
        {
            var c = new CheckBox { Text = p.Title, Tag = p, Checked = !p.Obs || Core.HasObs(), Font = new Font("Segoe UI Semibold", 11), Location = new Point(34, y), Size = new Size(496, 26) };
            Controls.Add(c); checks.Add(c);
            Controls.Add(new Label { Text = p.Info + (p.Obs && !Core.HasObs() ? " (no encontr\u00e9 OBS en esta PC)" : ""), ForeColor = Soft, Font = new Font("Segoe UI", 9), Location = new Point(53, y + 26), Size = new Size(477, 20) });
            y += 54;
        }
        status.Text = "Cerr\u00e1 FL Studio y OBS antes de instalar."; status.ForeColor = Soft; status.Location = new Point(30, 404); status.Size = new Size(500, 24); Controls.Add(status);
        bar.Location = new Point(30, 432); bar.Size = new Size(500, 10); Controls.Add(bar);
        go.Text = "INSTALAR"; go.Location = new Point(330, 458); go.Size = new Size(200, 44); go.FlatStyle = FlatStyle.Flat; go.BackColor = Panel; go.ForeColor = Cyan; go.Font = new Font("Segoe UI", 12, FontStyle.Bold);
        go.FlatAppearance.BorderColor = Cyan; go.FlatAppearance.BorderSize = 2; go.Click += delegate { Run(); }; Controls.Add(go); AcceptButton = go;
        FormClosing += delegate(object s, FormClosingEventArgs e) { if (working) e.Cancel = true; };
    }

    void Run()
    {
        if (finished) { Close(); return; }
        var chosen = new List<Part>();
        foreach (var c in checks) if (c.Checked) chosen.Add((Part)c.Tag);
        if (chosen.Count == 0) { status.Text = "Eleg\u00ed al menos un plugin."; return; }
        string open = Core.Busy();
        if (open != null) { status.ForeColor = Color.Gold; status.Text = "Cerr\u00e1 " + open + " y volv\u00e9 a tocar INSTALAR."; return; }
        go.Enabled = false; working = true; foreach (var c in checks) c.Enabled = false;
        new Thread(delegate()
        {
            Exception error = null;
            try { Core.Install(chosen, delegate(int n, string t) { BeginInvoke((Action)delegate { bar.Value = n; status.ForeColor = Soft; status.Text = t + "..."; }); }); }
            catch (Exception e) { error = e; }
            BeginInvoke((Action)delegate
            {
                working = false; go.Enabled = true; finished = error == null;
                status.ForeColor = finished ? Color.LightGreen : Color.Gold;
                status.Text = finished ? "Listo. En FL Studio: Options > Manage plugins > Find installed plugins." : "No se pudo instalar.";
                go.Text = finished ? "CERRAR" : "REINTENTAR";
                foreach (var c in checks) c.Enabled = !finished;
                if (!finished) MessageBox.Show(this, error.Message, "PACKARDO", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            });
        }) { IsBackground = true }.Start();
    }
}

static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        bool silent = false, uninstall = false; string shot = null;
        foreach (var a in args)
        {
            if (a.Equals("/S", StringComparison.OrdinalIgnoreCase)) silent = true;
            else if (a.Equals("/uninstall", StringComparison.OrdinalIgnoreCase)) uninstall = true;
            else if (a.StartsWith("/dest:")) Core.Dest = Path.GetFullPath(a.Substring(6));
            else if (a.StartsWith("/shot:")) shot = a.Substring(6);
        }
        Application.EnableVisualStyles(); Application.SetCompatibleTextRenderingDefault(false);
        try
        {
            if (shot != null)
            {
                var f = new SetupForm { ShowInTaskbar = false }; f.Show(); Application.DoEvents();
                using (var b = new Bitmap(f.Width, f.Height)) { f.DrawToBitmap(b, new Rectangle(0, 0, f.Width, f.Height)); b.Save(shot); }
                return 0;
            }
            if (!silent && !uninstall) { Application.Run(new SetupForm()); return 0; }
            string open = Core.Busy();
            if (open != null) { if (!silent) MessageBox.Show("Cerr\u00e1 " + open + " y prob\u00e1 de nuevo.", "PACKARDO"); return 3; }
            if (uninstall)
            {
                if (!silent && MessageBox.Show("\u00bfQuitar los plugins de PACKARDO?", "PACKARDO", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return 1;
                Core.Uninstall();
                if (!silent) MessageBox.Show("PACKARDO se quit\u00f3.", "PACKARDO");
                return 0;
            }
            var parts = new List<Part>(); foreach (var p in Core.Parts) if (!p.Obs || Core.HasObs()) parts.Add(p);
            Core.Install(parts, delegate { });
            return 0;
        }
        catch (Exception e) { if (!silent) MessageBox.Show(e.Message, "PACKARDO", MessageBoxButtons.OK, MessageBoxIcon.Warning); return 2; }
    }
}
