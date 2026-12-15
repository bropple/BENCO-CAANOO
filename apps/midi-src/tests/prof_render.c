/* Where the synth's time goes, under qemu: render a song (as host_render.c),
   sampling the program counter 1000 times a second of CPU time. Prints the
   samples' addresses; tools/prof.sh maps them to functions.
     prof_render.elf SOUNDFONT.sf2 SONG.mid > samples */
#define _GNU_SOURCE
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <ucontext.h>
#include "synth.h"
static uint32_t pcs[1 << 20];
static volatile int npc;
static void sample(int sig, siginfo_t *si, void *ctx)
{
    (void)sig, (void)si;
    ucontext_t *u = ctx;
    if (npc < (1 << 20)) pcs[npc++] = u->uc_mcontext.arm_pc, pcs[npc++] = u->uc_mcontext.arm_lr;
}
int main(int argc, char **argv)
{
    char err[128];
    if (argc < 3) return 2;
    tsf *f = synth_load(argv[1], NULL, err, sizeof err);
    Player *p = player_new(f, 22050, 64);
    if (!f || !p || !player_open(p, argv[2], err, sizeof err)) return 1;
    struct sigaction sa = {0};
    sa.sa_sigaction = sample, sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    struct itimerval it = {{0, 1000}, {0, 1000}};
    setitimer(ITIMER_PROF, &it, NULL);
    static int16_t buf[2 * 512];
    long frames = 0;
    while (!player_done(p) && frames < 22050L * 60) player_render(p, buf, 512, 160), frames += 512;
    it = (struct itimerval){0};
    setitimer(ITIMER_PROF, &it, NULL);
    for (int i = 0; i < npc; i += 2) printf("%08x %08x\n", pcs[i], pcs[i + 1]);
    return 0;
}
