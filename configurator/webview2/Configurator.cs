using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Net;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

sealed partial class Configurator : Form
{
    const string Host = "beefboard-configurator.local";
    const string Page = "https://" + Host + "/index.html";
    const string Repository = "https://github.com/okapi2dx/Beef-Board-RP2354B/";
    readonly string root;
    readonly WebView2 web = new WebView2 { Dock = DockStyle.Fill };
    readonly JavaScriptSerializer json = new JavaScriptSerializer();
    readonly Dictionary<string, HidDevice> devices = new Dictionary<string, HidDevice>(StringComparer.OrdinalIgnoreCase);
    bool flashing;
    string selectedHex;

    public Configurator(string root)
    {
        this.root = root;
        Text = "Beef Board Configurator (WebView2)";
        ClientSize = new Size(980, 740);
        MinimumSize = new Size(720, 560);
        Controls.Add(web);
        Shown += Initialize;
        VisibleChanged += (s, e) => Post(new { topic = "visibility", value = Visible });
        Resize += (s, e) => Post(new { topic = "visibility", value = Visible && WindowState != FormWindowState.Minimized });
        FormClosing += (s, e) => { e.Cancel = flashing; };
        FormClosed += (s, e) => { foreach (var device in devices.Values) device.Dispose(); };
    }

    async void Initialize(object sender, EventArgs args)
    {
        try
        {
            var environment = await CoreWebView2Environment.CreateAsync(null, Path.Combine(Path.GetDirectoryName(root), "profile"));
            await web.EnsureCoreWebView2Async(environment);
            var core = web.CoreWebView2;
            core.Settings.AreHostObjectsAllowed = false;
            core.Settings.AreDevToolsEnabled = false;
            core.Settings.AreDefaultContextMenusEnabled = false;
            core.NavigationStarting += (s, e) => {
                if (e.Uri == Page) return;
                e.Cancel = true;
                if (e.IsUserInitiated) OpenRelease(e.Uri);
            };
            core.NewWindowRequested += (s, e) => { e.Handled = true; if (e.IsUserInitiated) OpenRelease(e.Uri); };
            core.PermissionRequested += (s, e) => e.State = CoreWebView2PermissionState.Deny;
            core.SetVirtualHostNameToFolderMapping(Host, Path.Combine(root, "ui"), CoreWebView2HostResourceAccessKind.Deny);
            core.WebMessageReceived += HandleMessage;
            await core.AddScriptToExecuteOnDocumentCreatedAsync(File.ReadAllText(Path.Combine(root, "bridge.js")));
            core.Navigate(Page);
        }
        catch (Exception error)
        {
            MessageBox.Show(this, error.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            Close();
        }
    }

    void Post(object value)
    {
        if (!IsDisposed && !web.IsDisposed && web.CoreWebView2 != null)
            web.CoreWebView2.PostWebMessageAsJson(json.Serialize(value));
    }

    void Queue(Action action)
    {
        try { if (!IsDisposed && IsHandleCreated) BeginInvoke(action); }
        catch (InvalidOperationException) { }
    }

    static void OpenRelease(string url)
    {
        if (url != null && url.StartsWith(Repository + "releases/", StringComparison.Ordinal))
            Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });
    }

    public sealed class Request
    {
        public int Id { get; set; }
        public string Method { get; set; }
        public string Device { get; set; }
        public string Port { get; set; }
        public int Report { get; set; }
        public string Data { get; set; }
        public string Url { get; set; }
    }

    async void HandleMessage(object sender, CoreWebView2WebMessageReceivedEventArgs args)
    {
        if (args.Source != Page || args.WebMessageAsJson.Length > 16000) return;
        Request request;
        try { request = json.Deserialize<Request>(args.WebMessageAsJson); }
        catch (ArgumentException) { return; }
        if (request == null || request.Id <= 0) return;
        try { Post(new { id = request.Id, result = await Dispatch(request) }); }
        catch (Exception error) { Post(new { id = request.Id, error = error.Message }); }
    }

    string UsbLocation()
    {
        string script;
        using (var reader = new StreamReader(typeof(Configurator).Assembly.GetManifestResourceStream("UsbLocation")))
            script = reader.ReadToEnd();
        var options = new ProcessStartInfo {
            FileName = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe"),
            Arguments = "-NoProfile -NonInteractive -Command \"" + script + "\"",
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true
        };
        using (var process = Process.Start(options))
        {
            var output = process.StandardOutput.ReadToEndAsync();
            if (!process.WaitForExit(8000)) {
                process.Kill();
                throw new TimeoutException("USB接続先の確認がタイムアウトしました。");
            }
            if (process.ExitCode != 0) throw new IOException("USB接続先を確認できません。");
            return output.Result;
        }
    }

    async Task<object> Dispatch(Request request)
    {
        switch (request.Method)
        {
            case "usbLocation": return await Task.Run(() => UsbLocation());
            case "devices": return await Discover();
            case "visible": return Visible && WindowState != FormWindowState.Minimized;
            case "release": OpenRelease(request.Url); return null;
            case "fetchRelease": return await Task.Run(() => FetchRelease(request.Url));
            case "select": return SelectFirmware();
            case "flash": return await FlashFirmware(request.Port);
            case "restart": return await RestartDfu(request.Port);
        }

        HidDevice device;
        if (request.Device == null || !devices.TryGetValue(request.Device, out device))
            throw new IOException("基板が接続されていません。");
        switch (request.Method)
        {
            case "open":
                device.Start();
                return null;
            case "listen":
                await device.ReadInput(data => Post(new { topic = "input", device = device.Path, data = Convert.ToBase64String(data) }));
                return null;
            case "close":
                device.Dispose();
                return null;
            case "read":
                return Convert.ToBase64String(await Task.Run(() => device.Feature(request.Report, null)));
            case "write":
                var payload = Convert.FromBase64String(request.Data);
                await Task.Run(() => device.Feature(request.Report, payload));
                return null;
            default: throw new ArgumentException("Unsupported operation.");
        }
    }

    async Task<object> Discover()
    {
        var known = new HashSet<string>(devices.Keys, StringComparer.OrdinalIgnoreCase);
        var scan = await Task.Run(() => {
            var paths = new HashSet<string>(HidDevice.Paths(), StringComparer.OrdinalIgnoreCase);
            return new { paths, added = paths.Where(path => !known.Contains(path)).Select(HidDevice.Probe).Where(device => device != null).ToArray() };
        });
        foreach (var path in devices.Keys.Where(path => !scan.paths.Contains(path)).ToArray())
        {
            devices[path].Dispose();
            devices.Remove(path);
        }
        foreach (var device in scan.added)
            if (!devices.ContainsKey(device.Path)) devices.Add(device.Path, device);
        return devices.Values.Select(device => new {
            id = device.Path, vendorId = device.VendorId, productId = device.ProductId, productName = device.ProductName,
            serialNumber = device.SerialNumber, usagePage = device.UsagePage, usage = device.Usage, inputLength = device.InputLength,
            features = device.Features.ToDictionary(entry => entry.Key.ToString(), entry => entry.Value)
        }).ToArray();
    }

    static string FetchRelease(string url)
    {
        const string api = "https://api.github.com/repos/okapi2dx/Beef-Board-RP2354B/releases/latest";
        Uri parsed;
        bool manifest = Uri.TryCreate(url, UriKind.Absolute, out parsed) &&
            url.StartsWith(Repository + "releases/download/", StringComparison.Ordinal) &&
            System.Text.RegularExpressions.Regex.IsMatch(parsed.AbsolutePath,
                @"/firmware-versions(?:-(?:V\d+\.\d{2}(?:\.\d+)?|\d+\.\d+\.\d+))?\.json$",
                System.Text.RegularExpressions.RegexOptions.IgnoreCase) &&
            String.IsNullOrEmpty(parsed.Query) && String.IsNullOrEmpty(parsed.Fragment);
        if (url != api && !manifest) throw new ArgumentException("Unsupported update URL.");
        var request = (HttpWebRequest)WebRequest.Create(url);
        request.UserAgent = "Beef-Board-Configurator-WebView2";
        request.Timeout = 10000;
        request.ReadWriteTimeout = 10000;
        using (var response = request.GetResponse())
        using (var reader = new StreamReader(response.GetResponseStream()))
        {
            var buffer = new char[262145];
            int length = reader.ReadBlock(buffer, 0, buffer.Length);
            if (length == buffer.Length) throw new IOException("Update response is too large.");
            return new string(buffer, 0, length);
        }
    }
}
