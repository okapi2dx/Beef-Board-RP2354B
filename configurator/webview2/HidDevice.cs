using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

sealed class HidDevice : IDisposable
{
    [StructLayout(LayoutKind.Sequential)]
    struct Attributes { public int Size; public ushort Vendor, Product, Version; }

    [DllImport("hid.dll")] static extern void HidD_GetHidGuid(out Guid guid);
    [DllImport("hid.dll")] static extern bool HidD_GetAttributes(SafeFileHandle handle, ref Attributes attributes);
    [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
    static extern int CM_Locate_DevNode(out uint node, string instance, int flags);
    [DllImport("cfgmgr32.dll")]
    static extern int CM_Get_Parent(out uint parent, uint node, int flags);
    [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)]
    static extern int CM_Get_Device_ID(uint node, StringBuilder instance, int size, int flags);
    [DllImport("hid.dll")] static extern bool HidD_GetProductString(SafeFileHandle handle, byte[] value, int size);
    [DllImport("hid.dll")] static extern bool HidD_GetPreparsedData(SafeFileHandle handle, out IntPtr data);
    [DllImport("hid.dll")] static extern bool HidD_FreePreparsedData(IntPtr data);
    [DllImport("hid.dll")] static extern int HidP_GetCaps(IntPtr data, [Out] ushort[] caps);
    [DllImport("hid.dll")] static extern int HidP_GetValueCaps(int type, [Out] byte[] caps, ref ushort count, IntPtr data);
    [DllImport("hid.dll", SetLastError = true)] static extern bool HidD_GetFeature(SafeFileHandle handle, byte[] value, int size);
    [DllImport("hid.dll", SetLastError = true)] static extern bool HidD_SetFeature(SafeFileHandle handle, byte[] value, int size);
    [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)] static extern int CM_Get_Device_Interface_List_Size(out int size, ref Guid guid, string deviceId, int flags);
    [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)] static extern int CM_Get_Device_Interface_List(ref Guid guid, string deviceId, [Out] char[] list, int size, int flags);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern SafeFileHandle CreateFile(string path, uint access, int sharing, IntPtr security, int disposition, int flags, IntPtr template);

    public string Path { get; private set; }
    public ushort VendorId { get; private set; }
    public ushort ProductId { get; private set; }
    public string ProductName { get; private set; }
    public string SerialNumber { get; private set; }
    public ushort Usage { get; private set; }
    public ushort UsagePage { get { return 0xffeb; } }
    public int InputLength { get; private set; }
    public int FeatureLength { get; private set; }
    public Dictionary<int, int> Features { get; private set; }
    public Dictionary<int, int> Inputs { get; private set; }
    SafeFileHandle handle;
    FileStream input;

    static SafeFileHandle Open(string path, uint access)
    {
        return CreateFile(path, access, 3, IntPtr.Zero, 3, 0x40000000, IntPtr.Zero);
    }

    public static string[] Paths()
    {
        Guid guid;
        HidD_GetHidGuid(out guid);
        for (int attempt = 0; attempt < 3; attempt++)
        {
            int size;
            if (CM_Get_Device_Interface_List_Size(out size, ref guid, null, 0) != 0) break;
            var list = new char[size];
            int result = CM_Get_Device_Interface_List(ref guid, null, list, size, 0);
            if (result == 0) return new string(list).Split(new[] { '\0' }, StringSplitOptions.RemoveEmptyEntries);
            if (result != 0x1a) break;
        }
        throw new IOException("USBデバイスを列挙できませんでした。");
    }

    static string PhysicalUsbSerial(string path, Attributes attributes)
    {
        // Locate the USB parent of the HID interface and read its serial-based instance ID.
        int start = path.IndexOf("hid#", StringComparison.OrdinalIgnoreCase);
        int end = path.LastIndexOf("#{", StringComparison.Ordinal);
        if (start < 0 || end <= start) return null;
        string instance = path.Substring(start, end - start).Replace('#', '\\');
        uint node;
        if (CM_Locate_DevNode(out node, instance, 0) != 0) return null;
        string prefix = String.Format(@"USB\VID_{0:X4}&PID_{1:X4}\", attributes.Vendor, attributes.Product);
        var buffer = new StringBuilder(256);
        for (int depth = 0; depth < 4 && CM_Get_Parent(out node, node, 0) == 0; depth++)
        {
            if (CM_Get_Device_ID(node, buffer, buffer.Capacity, 0) != 0) return null;
            string id = buffer.ToString();
            if (!id.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) continue;
            string serial = id.Substring(prefix.Length);
            return serial.Length > 0 && !serial.Contains("&") ? serial : null;
        }
        return null;
    }

    public static HidDevice Probe(string path)
    {
        string id = path.ToLowerInvariant();
        if (!id.Contains("vid_feed&pid_0000") && !id.Contains("vid_feed&pid_0003") &&
            !id.Contains("vid_1ccf&pid_1018") && !id.Contains("vid_1ccf&pid_8048")) return null;
        using (var handle = Open(path, 0))
        {
            if (handle.IsInvalid) return null;
            var attributes = new Attributes { Size = Marshal.SizeOf(typeof(Attributes)) };
            if (!HidD_GetAttributes(handle, ref attributes)) return null;
            IntPtr data;
            if (!HidD_GetPreparsedData(handle, out data)) return null;
            try
            {
                var caps = new ushort[32];
                if (HidP_GetCaps(data, caps) < 0 || caps[1] != 0xffeb || (caps[0] != 1 && caps[0] != 2)) return null;
                var features = Sizes(data, 2, caps[30]);
                if (caps[0] == 2 && (features.Count != 1 || !features.ContainsKey(0) || features[0] != 16)) return null;
                if (caps[0] == 1 && (!features.ContainsKey(1) || !features.ContainsKey(2))) return null;
                var name = new byte[256];
                if (!HidD_GetProductString(handle, name, name.Length)) return null;
                return new HidDevice {
                    SerialNumber = PhysicalUsbSerial(path, attributes),
                    Path = path, VendorId = attributes.Vendor, ProductId = attributes.Product,
                    ProductName = Encoding.Unicode.GetString(name).TrimEnd('\0'), Usage = caps[0],
                    InputLength = caps[2], FeatureLength = caps[4], Features = features, Inputs = Sizes(data, 0, caps[24])
                };
            }
            finally { HidD_FreePreparsedData(data); }
        }
    }

    static Dictionary<int, int> Sizes(IntPtr data, int type, ushort count)
    {
        var result = new Dictionary<int, int>();
        if (count == 0) return result;
        // HIDP_VALUE_CAPS is 72 bytes. The report byte count is derived from its bit size and count.
        var values = new byte[count * 72];
        if (HidP_GetValueCaps(type, values, ref count, data) < 0) return result;
        for (int i = 0; i < count; i++)
        {
            int offset = i * 72;
            int id = values[offset + 2], bits;
            result.TryGetValue(id, out bits);
            result[id] = bits + BitConverter.ToUInt16(values, offset + 18) * BitConverter.ToUInt16(values, offset + 20);
        }
        return result.ToDictionary(entry => entry.Key, entry => (entry.Value + 7) / 8);
    }

    public void Start()
    {
        if (handle != null) return;
        var opened = Open(Path, 0xc0000000);
        if (opened.IsInvalid) { opened.Dispose(); throw new Win32Exception(); }
        handle = opened;
    }

    public async Task ReadInput(Action<byte[]> publish)
    {
        if (InputLength == 0 || input != null) return;
        var opened = Open(Path, 0x80000000);
        if (opened.IsInvalid) { opened.Dispose(); return; }
        var stream = new FileStream(opened, FileAccess.Read, InputLength, true);
        input = stream;
        try
        {
            var buffer = new byte[InputLength];
            while (input == stream)
            {
                int length = await stream.ReadAsync(buffer, 0, buffer.Length);
                if (length < 1 || input != stream) break;
                int payload;
                if (Inputs.TryGetValue(buffer[0], out payload))
                    publish(buffer.Take(Math.Min(length, payload + 1)).ToArray());
            }
        }
        catch (IOException) { }
        catch (ObjectDisposedException) { }
        finally { if (input == stream) input = null; stream.Dispose(); }
    }

    public byte[] Feature(int id, byte[] payload)
    {
        int size;
        if (!Features.TryGetValue(id, out size) || size >= FeatureLength) throw new ArgumentException("Unsupported HID report.");
        var current = handle;
        if (current == null || current.IsClosed) throw new IOException("基板が接続されていません。");
        var buffer = new byte[FeatureLength];
        buffer[0] = (byte)id;
        if (payload != null)
        {
            if (payload.Length != size) throw new ArgumentException("Invalid HID report size.");
            payload.CopyTo(buffer, 1);
            if (!HidD_SetFeature(current, buffer, buffer.Length)) throw new Win32Exception();
            return null;
        }
        if (!HidD_GetFeature(current, buffer, buffer.Length)) throw new Win32Exception();
        return buffer.Take(size + 1).ToArray();
    }

    public void Dispose()
    {
        if (input != null) { var stream = input; input = null; stream.Dispose(); }
        if (handle != null) { handle.Dispose(); handle = null; }
    }
}
