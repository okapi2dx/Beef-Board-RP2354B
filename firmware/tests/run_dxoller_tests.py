"""Build/test the isolated DXOLLER prototype. No flashing commands exist here."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--app49", type=Path, help="Optional V4.9 executable")
parser.add_argument("--app", type=Path, help="Optional local V4.7 executable for emulation")
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
sources = [root/"src/dxoller/protocol.c", root/"src/dxoller/vendor/aes.c"]
with tempfile.TemporaryDirectory(prefix="beef-dxoller-") as directory:
    temp = Path(directory)
    compiler = os.environ.get("CC", "gcc")
    flags = [compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"]
    executable = temp/("test.exe" if os.name == "nt" else "test")
    subprocess.run([*flags, str(root/"tests/dxoller_protocol_test.c"),
                    *map(str, sources), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
    subprocess.run([sys.executable, str(root/"tests/dxoller_usb_test.py")], check=True)
    subprocess.run([sys.executable, str(root/"tests/dxoller_settings_test.py")], check=True)
    subprocess.run([sys.executable, str(root/"tests/dxoller_full_stack_test.py")], check=True)
    gap_test=temp/("gap.exe" if os.name=="nt" else "gap")
    subprocess.run([os.environ.get("CXX","g++"),"-std=c++11","-O2","-Wall","-Wextra","-Werror",
                    str(root/"tests/dxoller_reverse_gap_test.cpp"),"-o",str(gap_test)],check=True)
    subprocess.run([str(gap_test)],check=True)
    print("PASS scratch reverse gap: zero, 8ms, release, repeat reversal and clock wrap")
    rgb_test=temp/("rgb.exe" if os.name=="nt" else "rgb")
    subprocess.run([os.environ.get("CXX","g++"),"-std=c++11","-O2","-Wall","-Wextra","-Werror",str(root/"tests/dxoller_rgb_effect_test.cpp"),"-o",str(rgb_test)],check=True)
    subprocess.run([str(rgb_test)],check=True)
    print("PASS five RGB effects, trigger/release, gradient endpoints, 0..255 LED counts")
    fn_test=temp/("fn.exe" if os.name=="nt" else "fn")
    subprocess.run([os.environ.get("CXX","g++"),"-std=c++11","-O2","-Wall","-Wextra","-Werror",str(root/"tests/dxoller_fn_test.cpp"),"-o",str(fn_test)],check=True)
    subprocess.run([str(fn_test)],check=True)
    for integration in ["usb_personality_test.py","dxoller_encoder_capture_test.py","config_isolation_test.py","dxoller_input_integration_test.py","dxoller_rgb_output_test.py","dxoller_reports_test.py","dxoller_persistence_test.py","dxoller_bug_test.py","dxoller_reset_test.py"]:
        subprocess.run([sys.executable,str(root/"tests"/integration)],check=True)
    if args.app:
        library = temp/("protocol.dll" if os.name == "nt" else "protocol.so")
        subprocess.run([*flags, "-shared", "-fPIC", *map(str, sources),
                        "-o", str(library)], check=True)
        subprocess.run([sys.executable, str(root/"tests/verify_dxoller_v47.py"),
                        "--app", str(args.app.resolve()), "--library", str(library)], check=True)

    if args.app49:
        library49=temp/("protocol49.dll" if os.name=="nt" else "protocol49.so")
        subprocess.run([*flags,"-shared","-fPIC",*map(str,sources),"-o",str(library49)],check=True)
        subprocess.run([sys.executable,str(root/"tests/verify_dxoller_v49.py"),"--app",str(args.app49.resolve()),"--library",str(library49)],check=True)
