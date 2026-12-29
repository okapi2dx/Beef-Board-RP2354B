"""Check both paths through the RP2354B RGB PIO loop against WS2813B-B timing."""
from pathlib import Path
import re

src = Path(__file__).resolve().parents[1] / "src"
pio = (src / "ws2812.pio").read_text(encoding="utf-8")
settings = dict(re.findall(r"\.define public (\w+) (\d+)", pio))
cycles = int(settings["CYCLES_PER_BIT"])
rate = int(settings["BIT_RATE"])
assert 150_000_000 % (rate * cycles) == 0
tick_ns = 1e9 / (cycles * rate)
instructions = re.findall(r"^\s*(.*?)\s+side (\d) \[(\d+)\]", pio, re.M)
assert [op for op, _, _ in instructions] == [
    "out x, 1", "jmp !x do_zero", "jmp bitloop", "nop"
]
assert re.search(r"do_zero:\s+nop", pio)
for bit in (0, 1):
    # Start at the rising edge and include the next OUT's low phase.
    waveform = []
    for index in (1, 2 if bit else 3, 0):
        _, level, delay = instructions[index]
        waveform.extend([int(level)] * (int(delay) + 1))
    assert waveform == sorted(waveform, reverse=True)
    assert len(waveform) == cycles
    high = waveform.count(1) * tick_ns
    low = waveform.count(0) * tick_ns
    assert (580 <= high <= 1000) if bit else (220 <= high <= 380)
    assert 580 <= low <= 1000 and high + low >= 1250
    print(f"PASS WS2813B bit {bit}: {high:g} ns high, {low:g} ns low")
# integration_cases.c checks that a new frame cannot start before 600 us.
assert 600 - 9 * 24 * 1e6 / rate > 280
