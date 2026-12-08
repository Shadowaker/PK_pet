#!/usr/bin/env python3
"""Pet-logic simulator: a line-by-line mirror of firmware/main/pet/pet.c.

Tuning values are read from firmware/main/pet/pet_tuning.h, so they can't drift apart.
Maths is rounded to 32-bit floats after every operation, like the C code, so results match.

  python3 sim/pet_sim.py --scenario neglect --days 2      # how fast does it fall apart?
  python3 sim/pet_sim.py --scenario care --days 3 --every 120
  python3 sim/pet_sim.py --check                          # compare with the C build (pet_trace)
"""
import argparse
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TUNING_H = os.path.join(ROOT, "firmware", "main", "pet", "pet_tuning.h")
TRACE_BIN = os.path.join(ROOT, "tests", "pet_host", "build", "pet_trace")


def f32(x):
    """Round to a C float."""
    return struct.unpack("f", struct.pack("f", x))[0]


def load_tuning(path=TUNING_H):
    t = {}
    with open(path) as fh:
        for line in fh:
            m = re.match(r"\s*#define\s+PET_(\w+)\s+([-0-9.]+)f?\b", line)
            if m:
                name, val = m.group(1), m.group(2)
                t[name] = f32(float(val)) if "." in val else int(val)
    return t


T = load_tuning()
STAGES = ["EGG", "BABY", "CHILD", "ADULT"]


class Pet:
    def __init__(self):
        self.hunger = f32(80.0)
        self.happiness = f32(80.0)
        self.energy = f32(80.0)
        self.hygiene = f32(100.0)
        self.health = f32(100.0)
        self.age = 0
        self.stage = 0
        self.asleep = False
        self.poop = 0
        self.since_poop = 0
        self.pending = 0

    # ---------------------------------------------------------- mirror of pet.c
    def _stage(self):
        if self.age >= T["CHILD_MINUTES"]:
            self.stage = 3
        elif self.age >= T["BABY_MINUTES"]:
            self.stage = 2
        elif self.age >= T["EGG_MINUTES"]:
            self.stage = 1
        else:
            self.stage = 0

    def step_minute(self, mod):
        self.age += 1
        if self.stage == 0:
            self._stage()
            return
        night = is_night(mod)
        mult = T["SLEEP_DECAY_MULT"] if self.asleep else f32(1.0)
        self.hunger = f32(self.hunger - f32(T["HUNGER_DECAY"] * mult))
        self.happiness = f32(self.happiness - f32(T["HAPPY_DECAY"] * mult))
        self.hygiene = f32(self.hygiene - f32(f32(T["HYGIENE_DECAY"] + f32(T["HYGIENE_PER_POOP"] * self.poop)) * mult))
        if self.asleep:
            self.energy = f32(self.energy + T["ENERGY_RECOVER"])
        else:
            self.energy = f32(self.energy - f32(T["ENERGY_DECAY"] * (T["NIGHT_ENERGY_MULT"] if night else f32(1.0))))
        if not self.asleep:
            self.since_poop += 1
            if self.since_poop >= T["POOP_INTERVAL_MIN"]:
                self.since_poop = 0
                if self.poop < T["POOP_MAX"]:
                    self.poop += 1
        crit = (self.hunger < T["CRITICAL_LEVEL"]) + (self.hygiene < T["CRITICAL_LEVEL"]) + \
               (self.energy < T["CRITICAL_LEVEL"]) + (self.poop >= T["POOP_SICK_COUNT"])
        if crit > 0:
            self.health = f32(self.health - f32(T["HEALTH_DECAY"] * crit))
        elif self.hunger > T["GOOD_LEVEL"] and self.hygiene > T["GOOD_LEVEL"]:
            self.health = f32(self.health + T["HEALTH_RECOVER"])
        for k in ("hunger", "happiness", "energy", "hygiene", "health"):
            setattr(self, k, clamp100(getattr(self, k)))
        if not self.asleep and self.energy <= T["AUTO_SLEEP_ENERGY"]:
            self.asleep = True
        elif self.asleep:
            rested = self.energy >= T["WAKE_ENERGY"]
            morning = mod >= 0 and not night and self.energy >= T["MORNING_WAKE_ENERGY"]
            if (rested and not night) or morning:
                self.asleep = False
        self._stage()

    def update(self, elapsed_s, mod):
        total = elapsed_s + self.pending
        minutes, self.pending = divmod(total, 60)
        for _ in range(minutes):
            self.step_minute(mod)
            if mod >= 0:
                mod = (mod + 1) % 1440

    def mood(self, mod):
        if self.stage == 0:
            return "EGG"
        if self.asleep:
            return "ASLEEP"
        if self.health < T["SICK_HEALTH_BELOW"]:
            return "SICK"
        if self.hunger < T["HUNGRY_BELOW"]:
            return "HUNGRY"
        if self.energy < T["SLEEPY_BELOW"] or is_night(mod):
            return "SLEEPY"
        if self.happiness < T["SAD_HAPPY_BELOW"] or self.hygiene < T["DIRTY_BELOW"] or self.poop >= T["POOP_SICK_COUNT"]:
            return "SAD"
        avg = f32(f32(f32(f32(f32(self.hunger + self.happiness) + self.energy) + self.hygiene) + self.health) / f32(5.0))
        return "HAPPY" if avg >= T["HAPPY_AVG_ABOVE"] else "NEUTRAL"

    # ---------------------------------------------------------- actions
    def _ok(self):
        return self.stage != 0 and not self.asleep

    def feed(self):
        if not self._ok():
            return False
        if self.hunger > T["OVERFEED_LEVEL"]:
            self.health = clamp100(f32(self.health - T["OVERFEED_HEALTH"]))
        self.hunger = clamp100(f32(self.hunger + T["FEED_AMOUNT"]))
        return True

    def play(self):
        if not self._ok() or self.energy < T["PLAY_MIN_ENERGY"]:
            return False
        self.happiness = clamp100(f32(self.happiness + T["PLAY_HAPPY"]))
        self.energy = clamp100(f32(self.energy - T["PLAY_ENERGY"]))
        self.hunger = clamp100(f32(self.hunger - T["PLAY_HUNGER"]))
        return True

    def play_game(self, score):
        if not self._ok() or self.energy < T["PLAY_MIN_ENERGY"]:
            return False
        fun = f32(T["GAME_HAPPY_PER_POINT"] * max(score, 0))
        if fun > T["GAME_HAPPY_MAX"]:
            fun = T["GAME_HAPPY_MAX"]
        self.happiness = clamp100(f32(self.happiness + fun))
        self.energy = clamp100(f32(self.energy - T["GAME_ENERGY"]))
        self.hunger = clamp100(f32(self.hunger - T["GAME_HUNGER"]))
        return True

    def medicine(self):
        if not self._ok() or self.health >= T["MEDICINE_BELOW"]:
            return False
        self.health = clamp100(f32(self.health + T["MEDICINE_HEALTH"]))
        self.happiness = clamp100(f32(self.happiness - T["MEDICINE_FUN"]))
        return True

    def clean(self):
        if self.stage == 0:
            return False
        self.poop = 0
        self.hygiene = f32(100.0)
        return True

    def sleep(self):
        if not self._ok():
            return False
        self.asleep = True
        return True


def clamp100(v):
    return f32(0.0) if v < 0 else (f32(100.0) if v > 100 else v)


def is_night(mod):
    if mod < 0:
        return False
    return mod >= T["NIGHT_START_MIN"] or mod < T["NIGHT_END_MIN"]


# -------------------------------------------------------------- scenarios
START_MIN = 8 * 60


def scenario_care(p, t, mod):
    """Same routine as tests/pet_host/pet_trace.c"""
    if t % 240 == 0:
        p.feed()
    if t % 300 == 0:
        p.play()
    if p.poop >= 2:
        p.clean()
    if mod == 22 * 60:
        p.sleep()


def scenario_neglect(p, t, mod):
    pass


def scenario_feed_only(p, t, mod):
    if t % 240 == 0:
        p.feed()


SCENARIOS = {"care": scenario_care, "neglect": scenario_neglect, "feed_only": scenario_feed_only}


def run(scenario, days, every, show=True):
    p = Pet()
    rows = []
    first = {}
    for t in range(days * 1440):
        mod = (START_MIN + t) % 1440
        SCENARIOS[scenario](p, t, mod)
        p.update(60, mod)
        mood = p.mood((mod + 1) % 1440)
        first.setdefault(mood, t)
        if t % every == 0:
            rows.append((t, p.hunger, p.happiness, p.energy, p.hygiene, p.health, int(p.asleep), p.poop,
                         STAGES[p.stage], mood))
    if show:
        print(f"scenario {scenario}, {days} day(s), start 08:00")
        print(" time  | hunger happy energy hygiene health | sleep poop | stage mood")
        for r in rows:
            hh, mm = divmod((START_MIN + r[0] + 1) % 1440, 60)
            print(f"d{r[0] // 1440} {hh:02d}:{mm:02d} | {r[1]:6.1f} {r[2]:5.1f} {r[3]:6.1f} {r[4]:7.1f} {r[5]:6.1f} |"
                  f"   {r[6]}    {r[7]}  | {r[8]:5} {r[9]}")
        print("first time in each mood: " +
              ", ".join(f"{m} after {t // 60}h{t % 60:02d}" for m, t in sorted(first.items(), key=lambda kv: kv[1])))
    return rows


def check(trace_bin):
    if not os.path.exists(trace_bin):
        sys.exit(f"{trace_bin} not found: build tests/pet_host first")
    c_lines = subprocess.run([trace_bin], capture_output=True, text=True, check=True).stdout.strip().splitlines()[1:]
    py = run("care", 3, 30, show=False)
    bad = 0
    for cl, pr in zip(c_lines, py):
        c = cl.split(",")
        for i, name in enumerate(["minute", "hunger", "happiness", "energy", "hygiene", "health"]):
            if abs(float(c[i]) - float(pr[i])) > 0.0015:
                bad += 1
                print(f"t={pr[0]} {name}: C {c[i]} vs py {pr[i]:.3f}")
        if [c[6], c[7], c[8], c[9]] != [str(pr[6]), str(pr[7]), pr[8], pr[9]]:
            bad += 1
            print(f"t={pr[0]} state: C {c[6:]} vs py {list(pr[6:])}")
    if len(c_lines) != len(py):
        bad += 1
        print(f"row count: C {len(c_lines)} vs py {len(py)}")
    print(f"compared {len(py)} rows: {'IN SYNC' if bad == 0 else f'{bad} MISMATCHES'}")
    return bad == 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--scenario", choices=SCENARIOS, default="care")
    ap.add_argument("--days", type=int, default=2)
    ap.add_argument("--every", type=int, default=60, help="print a row every N minutes")
    ap.add_argument("--check", action="store_true", help="compare with the C model (pet_trace)")
    ap.add_argument("--trace-bin", default=TRACE_BIN)
    a = ap.parse_args()
    if a.check:
        sys.exit(0 if check(a.trace_bin) else 1)
    run(a.scenario, a.days, a.every)


if __name__ == "__main__":
    main()
