from pathlib import Path
import re

src = Path("main/main.c").read_text(encoding="utf-8")
pump = src.index("aoi_input_pump")
after = src.index("const uint32_t after")
power = src.index("power_tick(after)")
assert pump < after < power, "power tick uses stale pre-input time"
assert "aoi_idle_since(now, s_last_key_ms)" in src, "idle arithmetic lost its guard"
assert "if (idle >= SLEEP_MS && aoi_app_idle_ms() > 0) enter_sleep();" in src, "sleep gate changed"

def define(name):
    m = re.search(r"^#define\s+" + name + r"\s+(\d+)u", src, re.M)
    assert m, name + " missing"
    return int(m.group(1))

dim = define("DIM_MS")
off = define("SCREEN_OFF_MS")
sleep = define("SLEEP_MS")
assert (dim, off, sleep) == (60000, 300000, 1800000), (dim, off, sleep)

def state(now, last_key, busy=False, app_idle_ms=1):
    idle = 0 if busy else (now - last_key if now >= last_key else 0)
    if idle >= sleep and app_idle_ms > 0:
        return "sleep"
    if idle >= off:
        return "off"
    if idle >= dim:
        return "dim"
    return "full"

# 30-minute boundary model: dim -> off -> sleep, with a future stamp and busy gates.
assert state(dim - 1, 0) == "full"
assert state(dim, 0) == "dim"
assert state(off - 1, 0) == "dim"
assert state(off, 0) == "off"
assert state(sleep - 1, 0) == "off"
assert state(sleep, 0) == "sleep"
assert state(sleep + 1, 0) == "sleep"
assert state(0, sleep) == "full"
assert state(sleep, 0, busy=True) == "full"
assert state(sleep, 0, app_idle_ms=0) == "off"
assert state(0xFFFFFFFF, 0xFFFFFFFE) == "full"
print("POWER post-pump timestamp/underflow guard PASS")
print("POWER 30-minute threshold/order model PASS")

