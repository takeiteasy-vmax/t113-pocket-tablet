// Minimal fake of the C ABI. Used only by the desktop integration test.
extern "C" {
using Callback = int (*)(void *, int, int, void *);
struct Player {
    Callback callback = nullptr;
    void *user = nullptr;
    int position = 0;
    int volume = 0;
    bool playing = false;
};
Player *TPlayerCreate(int) { return new Player; }
void TPlayerDestroy(Player *p) { delete p; }
int TPlayerSetNotifyCallback(Player *p, Callback cb, void *user) { p->callback=cb; p->user=user; return 0; }
int TPlayerSetDataSource(Player *, const char *, const void *) { return 0; }
int TPlayerPrepareAsync(Player *p) { p->callback(p->user,0,0,nullptr); return 0; }
int TPlayerStart(Player *p) { p->playing=true; return 0; }
int TPlayerPause(Player *p) { p->playing=false; return 0; }
int TPlayerSeekTo(Player *p, int ms) { p->position=ms; return 0; }
int TPlayerGetCurrentPosition(Player *p, int *ms) { *ms=p->position; return 0; }
int TPlayerGetDuration(Player *, int *ms) { *ms=60000; return 0; }
int TPlayerSetVolume(Player *p, int volume) { p->volume=volume; return 0; }
void TPlayerSetDisplayRect(Player *, int, int, unsigned, unsigned) {}
}
