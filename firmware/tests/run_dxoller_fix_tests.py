"""Regression cases for P25/R2 audit repairs. No physical device access."""
from pathlib import Path
import subprocess,sys
for name in ['dxoller_fix_rp_1_test.py','dxoller_fix_rp_2_test.py','dxoller_fix_rp_3_test.py','dxoller_fix_rp_4_test.py','dxoller_fix_eeprom_test.py','dxoller_fix_combo_test.py']:
    subprocess.run([sys.executable,str(Path(__file__).parent/name)],check=True)
