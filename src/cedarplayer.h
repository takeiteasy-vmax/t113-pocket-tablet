#pragma once
#include <QObject>
#include <QLibrary>
#include <QRect>
#include <QTimer>

// Runtime adapter for the Tina SDK's libtplayer.so C ABI.
class CedarPlayer : public QObject {
    Q_OBJECT
public:
    explicit CedarPlayer(QObject *parent = nullptr);
    ~CedarPlayer() override;
public slots:
    void open(const QString &source, const QRect &rect, int resumeMs, int volume);
    void pause();
    void resume();
    void seek(int milliseconds);
    void volume(int percent);
    void setRect(const QRect &rect);
    void stop();
signals:
    void status(const QString &message);
    void progress(int position, int duration);
    void ended();
private:
    using Player = void;
    using Callback = int (*)(void *, int, int, void *);
    struct Context { CedarPlayer *owner; unsigned generation; };
    static int notify(void *user, int message, int extra, void *data);
    void handle(unsigned generation, int message, int extra);
    bool resolve();
    void tick();
    QLibrary library;
    Player *player = nullptr;
    Context *context = nullptr;
    QTimer *timer;
    QRect rectangle;
    int resumePosition = 0;
    int volumePercent = 70;
    bool prepared = false;
    unsigned generation = 0;
    Player *(*create)(int) = nullptr;
    void (*destroy)(Player *) = nullptr;
    int (*setCallback)(Player *, Callback, void *) = nullptr;
    int (*setSource)(Player *, const char *, const void *) = nullptr;
    int (*prepareAsync)(Player *) = nullptr;
    int (*startPlayer)(Player *) = nullptr;
    int (*pausePlayer)(Player *) = nullptr;
    int (*seekPlayer)(Player *, int) = nullptr;
    int (*position)(Player *, int *) = nullptr;
    int (*duration)(Player *, int *) = nullptr;
    int (*setVolume)(Player *, int) = nullptr;
    void (*displayRect)(Player *, int, int, unsigned, unsigned) = nullptr;
};
