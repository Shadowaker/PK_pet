# Gameplay

How Mochi lives, what it needs, and how you look after it. Every number here comes from the
firmware. The balancing values are in `firmware/main/pet/pet_tuning.h`, which `sim/pet_sim.py`
also reads, so the simulator and the board always use the same rules.

> Mochi is a placeholder name and look (a round mint blob with big eyes) until the final monster
> is chosen. Both live in `firmware/main/pet/personality.h`.

---

## 1. The idea in short

Mochi lives on the screen in real time. Its five needs slowly run down, and you keep it happy by
feeding, playing, cleaning, petting and letting it sleep. It reacts to touch, to being shaken, rocked
or turned over, and it calls you with sounds when it needs something. It grows from an egg to an
adult over three days. **Mochi can't die**: if it's neglected it gets sick and sad, but it always
recovers with care.

---

## 2. Life stages

| Stage | Age | Notes |
|---|---|---|
| **Egg** | first 2 min | Wobbles on its own and shows a hatching progress. It only ages; needs, actions and taps don't apply. |
| **Baby** | up to 1 day | Hatches with a surprised face and a hatching sound |
| **Child** | 1–3 days | |
| **Adult** | from 3 days | |

Baby, child and adult look and behave the same for now. Different looks per stage and an adult
form that depends on how Mochi was raised are planned for Phase 9.

---

## 3. The five needs

All needs go from 0 to 100, and **higher is better**. They change once per minute of pet time.

| Need (Stats name) | Drops while awake | What raises it |
|---|---|---|
| **Food** (hunger) | 0.14 / min: full → hungry in ~9 h, about 4 meals a day | Feed: +40 |
| **Fun** (happiness) | 0.08 / min: full → sad in ~14.5 h | Play +25, petting +3, mini-game up to +40 |
| **Energy** | 0.075 / min (twice as fast when awake at night) | Sleep: +0.5 / min, empty → full in ~3.5 h |
| **Clean** (hygiene) | 0.06 / min, plus 0.15 / min for each poop on the floor | Clean: back to 100, poops removed |
| **Health** | Only when something is critical (see below) | Recovers by itself when well fed and clean |

**While asleep** food, fun and clean drop at only 30 % of the normal rate, and energy recovers.

### 3.1 Poop
An awake Mochi poops every **4 hours awake** (~4 a day), up to **3** on the floor. The poops show
in the bottom corners of the screen. Each poop makes it get dirty faster. From **2 poops** on it hurts health and makes Mochi sad. Cleaning removes them all.

### 3.2 Health
Each minute, every one of these "critical" conditions takes **0.1 health**:
- food below 20
- clean below 20
- energy below 20
- 2 or more poops on the floor

With nothing critical, and food and clean both above 50, health comes back at **0.05 / min**
(sick → fine takes ~10 h). **Medicine** works much faster: **+30 health** per dose, enough to end
"sick" at once. It tastes bad, so fun drops by 5. It's refused when health is already 80 or more
("I'm not sick!").
**Over-feeding**, feeding while food is already above 90, costs **3 health**.

### 3.3 Starting values
A new egg starts with food, fun and energy at 80, clean and health at 100.

---

## 4. Mood and face

Mood isn't stored. It's worked out from the needs every moment, and Mochi's face shows it. The
first matching row wins:

| # | Mood | When | Face |
|---|---|---|---|
| 1 | Egg | still an egg | the egg |
| 2 | Asleep | sleeping | closed eyes, "Z z z" |
| 3 | **Sick** | health below 30 | sick face |
| 4 | **Hungry** | food below 25 | hungry face |
| 5 | **Sleepy** | energy below 25, **or it's night** (21:00–07:00) | droopy eyes |
| 6 | **Sad** | fun below 30, or clean below 25, or 2+ poops | sad face |
| 7 | **Happy** | average of all five needs ≥ 75 | happy face |
| 8 | Neutral | anything else | calm face |

On top of the mood, Mochi always blinks every 2–6 s (sometimes twice), looks around, "breathes", and
its pupils follow your finger while you touch the screen.

**Need tags.** The face shows only the most important mood, so small coloured tags in the
top-left corner list every need that is low right now (up to 3, most urgent first). The colours
match the menu:

| Tag | When | Fix with |
|---|---|---|
| **Sick** (red) | health below 30 | Medicine |
| **Hungry** (orange) | food below 25 | Feed |
| **Tired** (purple) | energy below 25 | Sleep |
| **Dirty** (blue) | clean below 25 | Clean |
| **Bored** (pink) | fun below 30 | Play, Game, petting |

There are no tags for an egg or while Mochi sleeps. Poops stay visible either way. Short reactions (giggle, love, angry,
dizzy, surprised) show for a few seconds and then it goes back to its mood.

---

## 5. Day, night and sleep

The clock comes from Wi-Fi (see the README and `docs/battery_improv.md`). The day/night rules only
apply once the clock is set.

- **Night is 21:00–07:00.** Mochi looks sleepy, gets tired twice as fast if kept awake, and doesn't
  call for attention.
- **Falls asleep by itself** when energy drops to 10.
- **Wakes up by itself** when fully rested (energy 100) during the day, or **from 07:00** if energy is at least 60.
- **Putting it to sleep:** long press on the face, or Menu → Sleep. Also by rocking it while it's
  sleepy, or leaving it lying flat while it's sleepy (see section 7).
- **Waking it:** long press, Menu → Wake, or shaking it. Waking it while energy is below 30 makes
  it grumpy: **−10 fun**.
- While asleep it snores now and then (every 25 s, with the screen on) and refuses food and play.

---

## 6. Things you can do

### 6.1 Touch

| Gesture | What it does |
|---|---|
| **Tap** the face | Poke: Mochi giggles right away (there's no double tap to wait for). **5 pokes within 6 s** and it gets angry ("Stop poking!"). Taps on the egg or a sleeper do nothing. |
| **Long press** (0.7 s) | Sleep / wake |
| **Swipe up** | Open the menu (or close an open panel) |
| **Swipe down** | Close the menu / panel |
| **Stroke**: slowly rub back and forth over the face (≥ 0.8 s, 3 direction changes) | Petting: **+3 fun**, heart eyes, a happy chirp |

A tap while the menu, stats or settings are open just closes them.

### 6.2 Buttons

| Button | What it does |
|---|---|
| **PLUS** | Open / close the menu (also closes Stats or Settings) |
| **PLUS double-click** | Stats panel |
| **BOOT** | Back: closes whatever is open |
| **PWR** | Screen off (Mochi dozes off first) / on (it opens its eyes) |
| **PLUS + BOOT** held 1.5 s | New egg (starts over) |

During the mini-game the buttons are ignored.

### 6.3 Menu

Swipe up or press PLUS. The menu fills the screen with **two pages of four big tiles**. Each
tile is a soft 3D button with a small icon. The tiles pop in one after another, squish when
pressed, and shrink away when the menu closes. Swipe left/right to switch pages (the new tiles
pop in, and a pill slides between the dots at the bottom). Swipe down, BOOT or PLUS closes it.
It always opens on page 1. While Mochi sleeps, the Sleep tile says "Wake" and its moon becomes
a sun.

| Page 1: everyday | Page 2: occasionally |
|---|---|
| Feed · Play · Clean · Sleep/Wake | Game · Medicine · Stats · Settings |


| Item | Effect | Refused when |
|---|---|---|
| **Feed** | Food +40; eating sound, sometimes a burp (30 %). Over-feeding (food > 90) costs 3 health | egg, asleep |
| **Play** | Fun +25, energy −5, food −5; giggle, heart eyes | egg, asleep, energy below 15 |
| **Game** | Starts "Catch the snack" (section 8) | egg, asleep, energy below 15, no motion calibration |
| **Clean** | Clean back to 100, all poops removed | egg (works while asleep) |
| **Medicine** | Health +30, fun −5; Mochi pulls a face: "Yuck! ...but better" | egg, asleep, health 80 or more ("I'm not sick!") |
| **Sleep / Wake** | Puts it to bed / wakes it | egg |
| **Stats** | Needs as bars, age, stage, mood, poops, battery | – |
| **Settings** | Wi-Fi & time, sound & screen, new egg | – |

A refused action gives an angry face, a short sound and a reason: "Still an egg!",
"Shh... sleeping", "Too tired to play", "I'm not sick!" or "Not now".

### 6.4 Attention: getting bored
Playing, petting, poking, feeding, cleaning, medicine and the mini-game all count as attention.
If Mochi gets **none for 2 hours** during the day, it's sad when you switch the screen on: it
whines and says **"I'm bored... play with me?"**. This happens once, and then the 2 hours start
again. It's only a reaction: the "Bored" tag (low fun) is the stat side.

---

## 7. Moving the board

The IMU notices how you handle the board. These reactions need the one-time motion calibration
(Kconfig `PET_IMU_CAL`) and are ignored during the mini-game. **With the screen off only "lying
flat" counts.** Picking the board up doesn't wake the screen.

| What you do | Mochi |
|---|---|
| **Shake** it (3 jolts in 1 s) | Dizzy for 3 s with a surprised sound. A sleeping Mochi wakes up: "Whoa! Who woke me?" |
| **Turn it upside down** (0.8 s) | Surprised face and "Hey! Upside down!" until you turn it back |
| **Rock it gently** (5 back-and-forths within 4 s) | If it's sleepy, it falls asleep ("Zzz..."); otherwise heart eyes and a chirp |
| **Lay it flat, screen up, for 3 min**, while it's sleepy (tired or night) | Dozes off: "Zzz... cosy" (also with the screen off). Not when it's wide awake, so the board can rest on a desk. |

---

## 8. Mini-game: Catch the snack

Menu → **Game**.

- **Start:** a 3-2-1 countdown, then a **40 s** round.
- **Controls:** tilt the board left and right to slide Mochi along the bottom.
- **Cookies:** catching one is **+1 point**.
- **Stinky blobs:** catching one costs a **heart**. You have **3 hearts**.
- **Getting harder:** items fall faster (70 → 170 px/s) and more often (every 0.9 s → 0.45 s)
  as the round goes on. About 30 % of items are stinky.
- **End:** when time runs out or the hearts are gone.

**Reward:** fun **+2 per point, up to +40** (20 points), but energy −8 and food −6. Mochi shows heart
eyes for 6 points or more, and a toast shows the score ("Score 12: Mochi loved it!").

The owner tested it as "a little hard", which is intended.

---

## 9. Sounds

All sounds are generated in code (`audio/sfx_synth.c`), no sound files.

| When | Sound |
|---|---|
| Poke | giggle, or an angry sound when poked too much |
| Feed | eating, sometimes a burp |
| Play | giggle |
| Clean | happy |
| Going to sleep / waking | yawn / chirp |
| Petting, rocking (not sleepy) | chirp |
| Refused action | angry |
| Shake, upside down | surprised |
| Bored when you come back | whine |
| Medicine | surprised |
| Hatching | hatch sparkle |
| Menu, stats | click |
| Game | catch, ouch, a happy jingle at the end |
| Asleep (screen on) | snore every 25 s |
| Needs attention / low battery | alert or whine (see below) |

### Attention calls
When Mochi becomes **hungry** or **sick** it sounds the **alert**. When it becomes **sad** it **whines**.
It does this once when the mood starts, then every **20 min** while the mood lasts. It stays quiet
at night and while it's asleep.

**With the screen off**, only the alert plays (hungry, sick, low battery). Everything else stays
quiet. Volume is in Settings; at 0 Mochi is silent.

---

## 10. Screen and battery (gameplay side)

- **Screen timing:** after 20 s without use the screen dims. After 90 s Mochi dozes off and the
  screen turns off. Neither happens during the game or Wi-Fi setup.
- **Waking the screen:** a **tap** or **any button** brings it back, with Mochi opening its eyes.
  After a PWR press, only PWR turns it on.
- **Pet time keeps running** while the screen is off.
- **Battery icon:** top-right. At **15 %** or below (not charging) Mochi gets sleepy, shows
  "Battery low... charge me!" and warns every 10 min.
- **Empty battery** (≤ 3.40 V for 90 s): Mochi says "Bye... charge me!", is saved, and the board
  switches itself off. Charge it and press PWR.

Details: `docs/battery_improv.md`.

---

## 11. Saving, switching off and coming back

- Mochi is saved to flash **every 5 min** and **2 s after any important change** (actions, falling
  asleep, hatching…). It survives resets, flashing new firmware and power cuts.
- **Catch-up:** when the board starts again and the clock is known, Mochi lives through the time it
  was off. That's **at most 12 h** of it, and during catch-up needs never drop below **15** (health
  below **30**). So a week in a drawer won't wreck it, but it'll be hungry and want attention.
- If the clock isn't known yet (no Wi-Fi after a power cut), Mochi carries on from where it was
  saved, and the missing time is applied once the clock is set.

---

## 12. Starting over

- **Settings → Pet → New egg...** (asks for confirmation), or
- **PLUS + BOOT held together** for 1.5 s.

Mochi is replaced by a fresh egg, and **the old one is gone for good**.

---

## 13. A typical day

| Time | What to do |
|---|---|
| ~07:00 | Mochi wakes up on its own if it slept enough. Feed it, clean up the night. |
| Morning–afternoon | Feed about every 4–5 h when it looks hungry, play or pet it a few times, clean when poops pile up |
| Afternoon | A round of "Catch the snack" for a big fun boost (costs energy and food) |
| Evening | One more meal; from 21:00 it gets sleepy. Rock it, lay it flat, or long press to put it to bed |
| Night | Let it sleep. It refills energy, and the other needs drop only slowly |

A well-kept Mochi spends most of the day **happy** (average need ≥ 75).

---

## 14. Balancing

To try other numbers, change `firmware/main/pet/pet_tuning.h` and run the simulator. It simulates
days in seconds with the same rules (`sim/pet_sim.py`, see the README). Host unit tests for the pet
logic are in `tests/pet_host/`.
