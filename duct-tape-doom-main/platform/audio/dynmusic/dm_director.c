/* Dynamic music: the intensity director. Once per tic it READS the game
   (thinker list, the console player) and turns what it sees into a target tier
   of the music ladder - ambient, light, heavy, boss - with hysteresis so the
   music does not flap. It never writes game state, never calls P_Random or
   P_CheckSight (which bumps validcount), so demos, saves and netgames stay in
   sync whatever the music does.

   Signals: awake monsters that hunt the player (weighted by toughness and
   distance), damage taken, kills, the player shooting while monsters hunt,
   bosses (Cyberdemon, Spider Mastermind, the Barons of E1M8), secrets, quiet
   time. -dynmusic-script "0:0,20:1,40:2,60:3" replaces the director by a
   timeline (seconds since the level began : tier) for testing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "doomdef.h"
#include "doomstat.h"
#include "d_event.h"
#include "d_player.h"
#include "info.h"
#include "m_argv.h"
#include "p_local.h"
#include "s_sound.h"
#include "dynmusic.h"

extern int snd_MusicVolume;

static int in_menu, in_inter; /* [personal] title screen / attract demos; end-of-level screen */
static int in_level, last_tic = -1, tier, candidate, candidate_tics, tier_tic, below_tics;
static int prev_health, prev_kills, prev_secrets, secret_calm;
static float heat, threat;
static int awake, boss_near;
static int script_parsed, script_count;
static struct { int tic, tier; } script[32];

static void parse_script(void) {
    int p;
    if (script_parsed) return;
    script_parsed = 1;
    if (M_CheckParm("-dynmusic-debug")) DynMusic_SetDebug(1);
    p = M_CheckParm("-dynmusic-script");
    if (p && p + 1 < myargc) {
        const char *s = myargv[p + 1];
        while (*s && script_count < 32) {
            float t = 0;
            int tr = 0, n = 0;
            if (sscanf(s, "%f:%d%n", &t, &tr, &n) != 2) break;
            script[script_count].tic = (int)(t * TICRATE);
            script[script_count].tier = tr;
            script_count++;
            s += n;
            while (*s == ',' || *s == ' ') s++;
        }
        fprintf(stderr, "[dynmusic] director script with %d steps\n", script_count);
    }
}

void DynDirector_LevelStart(void) {
    player_t *p = &players[consoleplayer];
    parse_script();
    /* [personal] an attract-loop demo loads its level with precache off: that is still the main menu */
    if ((!precache || demoplayback) && !singledemo) {
        in_level = 0;
        if (!in_menu) { in_menu = 1; DynMusic_MenuStart(); }
        return;
    }
    in_menu = 0;
    in_level = 1;
    last_tic = -1;
    tier = DYNMUSIC_AMBIENT;
    candidate = DYNMUSIC_AMBIENT;
    candidate_tics = 0;
    tier_tic = leveltime;
    below_tics = 0;
    heat = threat = 0;
    awake = boss_near = 0;
    prev_health = p->health;
    prev_kills = p->killcount;
    prev_secrets = p->secretcount;
    secret_calm = 0;
    DynMusic_LevelStart(gameepisode, gamemap, gamemode == commercial);
}

/* How much a hunting monster counts: by toughness, bosses most. */
static float weight(const mobj_t *m) {
    float w;
    if (m->type == MT_CYBORG || m->type == MT_SPIDER) return 6;
    w = m->info->spawnhealth / 60.0f;
    return w < 0.3f ? 0.3f : w > 4 ? 4 : w;
}

static void scan(const mobj_t *pmo) {
    thinker_t *th;
    threat = 0;
    awake = 0;
    boss_near = 0;
    for (th = thinkercap.next; th != &thinkercap; th = th->next) {
        const mobj_t *m;
        fixed_t dist;
        float near;
        if (th->function.acp1 != (actionf_p1)P_MobjThinker) continue;
        m = (const mobj_t *)th;
        if (!(m->flags & MF_COUNTKILL) || m->health <= 0) continue;
        if (!m->target || !m->target->player || m->state == &states[m->info->spawnstate]) continue;
        dist = P_AproxDistance(m->x - pmo->x, m->y - pmo->y);
        if (dist > 2600 * FRACUNIT) continue;
        near = dist < 1024 * FRACUNIT ? 1.0f : (2600.0f - dist / (float)FRACUNIT) / 1576.0f;
        threat += weight(m) * near;
        awake++;
        if (m->type == MT_CYBORG || m->type == MT_SPIDER ||
            (m->type == MT_BRUISER && gamemode != commercial && gameepisode == 1 && gamemap == 8))
            boss_near = 1;
    }
}

static void set_tier(int t, const char *why) {
    char reason[160];
    if (t == tier) return;
    snprintf(reason, sizeof reason, "%s: threat %.1f heat %.1f awake %d%s", why, threat, heat, awake, boss_near ? " boss" : "");
    tier = t;
    tier_tic = leveltime;
    below_tics = 0;
    DynMusic_SetTier(t, reason);
}

static void director_tic(player_t *p) {
    float sens = DynMusic_Sensitivity(), score;
    int target, damage = 0, kills, secrets;
    if (p->health < prev_health) damage = prev_health - p->health;
    prev_health = p->health;
    kills = p->killcount - prev_kills;
    prev_kills = p->killcount;
    secrets = p->secretcount - prev_secrets;
    prev_secrets = p->secretcount;
    if ((leveltime & 3) == 0 && p->mo) scan(p->mo);
    /* heat: damage taken, kills, shooting at hunters; half-life ~4 s */
    heat *= 0.995f;
    heat += damage * 0.5f + kills * 3.0f + ((p->attackdown && awake) ? 0.08f : 0.0f);
    if (heat > 40) heat = 40;
    score = (threat + heat * 0.5f) * sens;
    if (boss_near) target = DYNMUSIC_BOSS;
    else if (score >= 9.0f) target = DYNMUSIC_HEAVY;
    else if (score >= 1.5f) target = DYNMUSIC_LIGHT;
    else target = DYNMUSIC_AMBIENT;
    /* a secret in a quiet moment calms the music right away */
    if (secrets > 0 && awake == 0 && tier <= DYNMUSIC_LIGHT) secret_calm = 3 * TICRATE;
    if (secret_calm > 0) {
        secret_calm--;
        if (awake == 0) { set_tier(DYNMUSIC_AMBIENT, "secret"); return; }
    }
    if (target > tier) {
        /* up quickly: boss and heavy fights within half a second, light after 0.6 s */
        if (candidate != target) { candidate = target; candidate_tics = 0; }
        candidate_tics++;
        if (candidate_tics >= (target == DYNMUSIC_BOSS ? 6 : target == DYNMUSIC_HEAVY ? 14 : 20)) set_tier(target, "up");
        below_tics = 0;
    } else if (target < tier) {
        /* down slowly, one step at a time, after the fight has really cooled */
        int hold = tier == DYNMUSIC_BOSS ? 10 * TICRATE : tier == DYNMUSIC_HEAVY ? 9 * TICRATE : 16 * TICRATE;
        candidate = tier;
        candidate_tics = 0;
        below_tics++;
        if (below_tics >= hold && leveltime - tier_tic >= 12 * TICRATE) set_tier(tier - 1, "cooled down");
    } else {
        candidate = tier;
        candidate_tics = 0;
        below_tics = 0;
    }
}

void DynDirector_Update(void) {
    player_t *p;
    int mode = DynMusic_Mode();
    if (!script_parsed) parse_script();
    DynMusic_SetGameVolume(snd_MusicVolume / 15.0f);
    if (!in_level) {
        /* [personal] main menu: the title screen and its demo loop */
        int menu = gamestate == GS_DEMOSCREEN || (demoplayback && !singledemo);
        int inter = gamestate == GS_INTERMISSION && !menu;
        if (menu && !in_menu) { in_menu = 1; DynMusic_MenuStart(); }
        else if (!menu && gamestate != GS_LEVEL) in_menu = 0;
        if (inter && !in_inter) { in_inter = 1; DynMusic_IntermissionStart(); }
        else if (!inter) in_inter = 0;
        return;
    }
    if (gamestate != GS_LEVEL || gameaction == ga_completed || gameaction == ga_victory || gameaction == ga_worlddone) {
        in_level = 0;
        DynMusic_LevelEnd();
        return;
    }
    if (mode == DYNMUSIC_ORIGINAL || paused) return;
    if (gametic == last_tic) return;
    last_tic = gametic;
    p = &players[consoleplayer];
    if (script_count) {
        int i, t = tier;
        for (i = 0; i < script_count; ++i) if (leveltime >= script[i].tic) t = script[i].tier;
        if (t != tier) { tier = t; DynMusic_SetTier(t, "script"); }
        return;
    }
    director_tic(p);
}
