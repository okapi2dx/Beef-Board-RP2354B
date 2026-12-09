using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Forms;

sealed partial class Configurator
{
    // Exclusive upper bound of application flash. The USB bootloader begins here.
    const int ApplicationFlashEnd = 0x1e000;

    object SelectFirmware()
    {
        if (flashing) throw new InvalidOperationException("書き込み中です。");
        selectedHex = null;
        using (var dialog = new OpenFileDialog { Filter = "Intel HEX (*.hex)|*.hex", CheckFileExists = true })
        {
            if (dialog.ShowDialog(this) != DialogResult.OK) return null;
            if (new FileInfo(dialog.FileName).Length > 2 * 1024 * 1024) throw new IOException("HEXファイルが大きすぎます。");
            string text = File.ReadAllText(dialog.FileName);
            var image = new byte[ApplicationFlashEnd];
            var used = new bool[ApplicationFlashEnd];
            int count = 0;
            long offset = 0;
            bool eof = false;
            foreach (var raw in text.Split('\n'))
            {
                string line = raw.Trim();
                if (line.Length == 0) continue;
                if (eof || line[0] != ':' || line.Length < 11 || line.Length > 521 || (line.Length & 1) == 0)
                    throw new InvalidDataException("HEXレコードが不正です。");
                var record = new byte[(line.Length - 1) / 2];
                for (int index = 0; index < record.Length; index++)
                    record[index] = byte.Parse(line.Substring(index * 2 + 1, 2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture);
                int size = record[0], address = record[1] * 256 + record[2], type = record[3];
                if (size + 5 != record.Length || (record.Sum(value => (int)value) & 255) != 0)
                    throw new InvalidDataException("HEXの長さまたはチェックサムが不正です。");
                if (type == 0)
                {
                    long start = offset + address;
                    if (start + size > ApplicationFlashEnd) throw new InvalidDataException("HEXにAT90USB1286のアプリ領域外のアドレスが含まれています。");
                    for (int i = 0; i < size; i++)
                    {
                        int at = (int)start + i;
                        if (used[at]) throw new InvalidDataException("HEXのアドレスが重複しています。");
                        used[at] = true;
                        image[at] = record[4 + i];
                        count++;
                    }
                }
                else if (type == 1 && size == 0 && address == 0) eof = true;
                else if ((type == 2 || type == 4) && size == 2 && address == 0)
                    offset = (record[4] * 256L + record[5]) * (type == 2 ? 16 : 65536);
                else if (!((type == 3 || type == 5) && size == 4 && address == 0))
                    throw new InvalidDataException("未対応のHEXレコードです。");
            }
            if (!eof || count == 0) throw new InvalidDataException("HEXに書き込みデータまたは終了レコードがありません。");
            var magic = Encoding.ASCII.GetBytes("BEEFVER1");
            string hash = null, version = null;
            for (int i = 0; i <= image.Length - 15; i++)
            {
                if (image[i] != magic[0] || !magic.SequenceEqual(image.Skip(i).Take(magic.Length))) continue;
                if (!used.Skip(i).Take(15).All(value => value)) continue;
                hash = BitConverter.ToUInt32(image, i + 8).ToString("x8");
                version = String.Join(".", image.Skip(i + 12).Take(3));
                break;
            }
            selectedHex = text;
            return new { name = Path.GetFileName(dialog.FileName), bytes = count, commitHash = hash, version };
        }
    }

    const string StartArguments = "-F -x start_app";

    bool MatchesDfuPort(string port)
    {
        if (String.IsNullOrEmpty(port)) return false;
        var devices = UsbLocation().Split('\n').Select(row => row.Trim())
            .Where(row => row.StartsWith("03EB2FFB:", StringComparison.OrdinalIgnoreCase)).ToArray();
        if (devices.Length != 1) return false;
        var fields = devices[0].Split(':');
        return fields.Length == 3 && fields[2].Length > 0 &&
            String.Equals(fields[1], port, StringComparison.OrdinalIgnoreCase);
    }

    async Task<object> RestartDfu(string port)
    {
        if (flashing) throw new InvalidOperationException("書き込み中です。");
        flashing = true;
        try
        {
            var result = await StartApplication(root, port);
            return new { success = result.Item1, exitCode = result.Item2 };
        }
        finally { flashing = false; }
    }

    async Task<object> FlashFirmware(string port)
    {
        if (flashing || selectedHex == null) throw new InvalidOperationException("書き込み中、またはファイル未選択です。");
        flashing = true;
        string directory = Path.Combine(Path.GetTempPath(), "beef-flash-" + Guid.NewGuid().ToString("N"));
        string file = Path.Combine(directory, "firmware.hex");
        try
        {
            Directory.CreateDirectory(directory);
            File.WriteAllText(file, selectedHex, new UTF8Encoding(false));
            int? code = await RunAvrdude("-U flash:w:firmware.hex:i", directory, port);
            int? restart = null;
            if (code == 0)
            {
                Post(new { topic = "log", value = "\n[INFO] Starting normal application...\n" });
                var result = await StartApplication(directory, port);
                restart = result.Item2;
                return new { success = true, exitCode = code, restartSuccess = result.Item1, restartExitCode = restart };
            }
            return new { success = code == 0, exitCode = code, restartSuccess = restart == 0, restartExitCode = restart };
        }
        finally
        {
            flashing = false;
            File.Delete(file);
            if (Directory.Exists(directory)) Directory.Delete(directory);
        }
    }

    async Task<Tuple<bool, int?>> StartApplication(string directory, string port)
    {
        int? code = null;
        for (int attempt = 0; attempt < 3; attempt++)
        {
            int? result;
            try {
                result = await RunAvrdude(StartArguments, directory, port, skipIfTargetMissing: true);
            } catch (Exception error) {
                Post(new { topic = "log", value = error.Message });
                break;
            }
            if (!result.HasValue) break;
            code = result;
            if (attempt < 2) await Task.Delay(500);
        }
        return Tuple.Create(false, code);
    }

    Task<int?> RunAvrdude(string arguments, string directory, string port, bool skipIfTargetMissing = false)
    {
        return Task.Run<int?>(() => {
            string folder = Path.Combine(root, "avrdude");
            var info = new ProcessStartInfo(Path.Combine(folder, "avrdude.exe"),
                "-C \"" + Path.Combine(folder, "avrdude.conf") + "\" -c flip1 -p usb1286 " + arguments)
            {
                WorkingDirectory = directory, UseShellExecute = false, CreateNoWindow = true,
                RedirectStandardOutput = true, RedirectStandardError = true
            };
            using (var child = new Process { StartInfo = info })
            {
                DataReceivedEventHandler emit = (sender, entry) => {
                    if (entry.Data != null) Queue(() => Post(new { topic = "log", value = entry.Data + "\n" }));
                };
                child.OutputDataReceived += emit;
                child.ErrorDataReceived += emit;
                bool targetMatches;
                try { targetMatches = MatchesDfuPort(port); }
                catch (Exception)
                {
                    if (!skipIfTargetMissing) throw;
                    targetMatches = false;
                }
                if (!targetMatches)
                {
                    if (!skipIfTargetMissing)
                        throw new IOException("書き込みモードの基板が指定のUSBポートに1台だけ接続されていることを確認してください。");
                    Queue(() => Post(new { topic = "log", value = "[INFO] DFU target could not be verified. Automatic restart skipped.\n" }));
                    return null;
                }
                child.Start();
                child.BeginOutputReadLine();
                child.BeginErrorReadLine();
                if (!child.WaitForExit(arguments == StartArguments ? 8000 : 60000))
                {
                    child.Kill();
                    throw new TimeoutException("AVRDUDEが応答しません。");
                }
                child.WaitForExit();
                return child.ExitCode;
            }
        });
    }
}
