/* Fixed care scenario, printed as CSV every 30 minutes. sim/pet_sim.py runs the same scenario
 * ("--check") and must produce the same numbers: that keeps the Python mirror honest. */
#include <stdio.h>
#include "pet.h"

#define START_MIN (8 * 60)   /* 08:00 */
#define DAYS      3

int main(void)
{
    pet_state_t p;
    pet_init(&p, "Mochi", 1);
    printf("minute,hunger,happiness,energy,hygiene,health,asleep,poop,stage,mood\n");
    for (int t = 0; t < DAYS * 1440; t++) {
        const int mod = (START_MIN + t) % 1440;
        /* Care routine (same in pet_sim.py: scenario_care) */
        if (t % 240 == 0) {
            pet_feed(&p);
        }
        if (t % 300 == 0) {
            pet_play(&p);
        }
        if (p.poop_count >= 2) {
            pet_clean(&p);
        }
        if (mod == 22 * 60) {
            pet_sleep(&p);
        }
        pet_update(&p, 60, mod);
        if (t % 30 == 0) {
            printf("%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%s,%s\n", t, p.hunger, p.happiness, p.energy, p.hygiene,
                   p.health, p.is_asleep, p.poop_count, pet_stage_name((pet_stage_t)p.stage),
                   pet_mood_name(pet_mood(&p, (mod + 1) % 1440)));
        }
    }
    return 0;
}
