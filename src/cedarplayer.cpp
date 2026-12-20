#include "cedarplayer.h"
#include <QMetaObject>

CedarPlayer::CedarPlayer(QObject *parent)
    : QObject(parent), library(QStringLiteral("libtplayer.so")), timer(new QTimer(this))
{
    timer->setInterval(500);
    connect(timer, &QTimer::timeout, this, &CedarPlayer::tick);
}

CedarPlayer::~CedarPlayer() { stop(); }

bool CedarPlayer::resolve()
{
    if (create) return true;
    if (!library.load()) return false;
#define LOAD(member, symbol) member = reinterpret_cast<decltype(member)>(library.resolve(symbol)); if (!member) { create = nullptr; return false; }
    LOAD(create, "TPlayerCreate")
    LOAD(destroy, "TPlayerDestroy")
    LOAD(setCallback, "TPlayerSetNotifyCallback")
    LOAD(setSource, "TPlayerSetDataSource")
    LOAD(prepareAsync, "TPlayerPrepareAsync")
    LOAD(startPlayer, "TPlayerStart")
    LOAD(pausePlayer, "TPlayerPause")
    LOAD(seekPlayer, "TPlayerSeekTo")
    LOAD(position, "TPlayerGetCurrentPosition")
    LOAD(duration, "TPlayerGetDuration")
    LOAD(setVolume, "TPlayerSetVolume")
    LOAD(displayRect, "TPlayerSetDisplayRect")
#undef LOAD
    return true;
}

void CedarPlayer::open(const QString &source, const QRect &rect, int resumeMs, int volume)
{
    stop();
    if (!resolve() || !(player = create(0))) {
        emit status(tr("Tina playback library unavailable"));
        return;
    }
    rectangle = rect;
    resumePosition = qMax(0, resumeMs);
    volumePercent = qBound(0, volume, 100);
    context = new Context{this, generation};
    const QByteArray url = source.toUtf8();
    if (setCallback(player, &CedarPlayer::notify, context) != 0 ||
        setSource(player, url.constData(), nullptr) != 0 || prepareAsync(player) != 0) {
        stop();
        emit status(tr("Could not open media"));
        return;
    }
    emit status(tr("Opening media…"));
}

int CedarPlayer::notify(void *user, int message, int extra, void *)
{
    auto *ctx = static_cast<Context *>(user);
    if (!ctx) return 0;
    auto *owner = ctx->owner;
    const unsigned id = ctx->generation;
    QMetaObject::invokeMethod(owner, [owner, id, message, extra] {
        owner->handle(id, message, extra);
    }, Qt::QueuedConnection);
    return 0;
}

void CedarPlayer::handle(unsigned id, int message, int extra)
{
    if (id != generation || !player) return;
    switch (message) {
    case 0: // TPLAYER_NOTIFY_PREPARED
        prepared = true;
        setRect(rectangle);
        volume(volumePercent);
        if (startPlayer(player) != 0) {
            stop(); emit status(tr("Playback could not start")); return;
        }
        if (resumePosition > 0) seek(resumePosition);
        timer->start();
        emit status(tr("Playing"));
        break;
    case 1: stop(); emit status(tr("Finished")); emit ended(); break;
    case 3: stop(); emit status(tr("Playback error (%1)").arg(extra)); break;
    case 4: emit status(tr("Stream does not support seeking")); break;
    case 5: emit status(tr("Buffering…")); break;
    case 6: emit status(tr("Playing")); break;
    case 10: setRect(rectangle); break;
    default: break;
    }
}

void CedarPlayer::tick()
{
    if (!prepared || !player) return;
    int current = 0, total = 0;
    if (position(player, &current) == 0) {
        duration(player, &total);
        emit progress(qMax(0, current), qMax(0, total));
    }
}

void CedarPlayer::pause()
{
    if (prepared && player && pausePlayer(player) == 0) emit status(tr("Paused"));
}

void CedarPlayer::resume()
{
    if (prepared && player && startPlayer(player) == 0) emit status(tr("Playing"));
}

void CedarPlayer::seek(int milliseconds)
{
    if (prepared && player && seekPlayer(player, qMax(0, milliseconds)) != 0)
        emit status(tr("Seek unavailable"));
}

void CedarPlayer::volume(int percent)
{
    volumePercent = qBound(0, percent, 100);
    if (prepared && player) setVolume(player, volumePercent * 40 / 100);
}

void CedarPlayer::setRect(const QRect &rect)
{
    rectangle = rect;
    if (prepared && player && rect.isValid())
        displayRect(player, rect.x(), rect.y(), unsigned(rect.width()), unsigned(rect.height()));
}

void CedarPlayer::stop()
{
    ++generation;
    timer->stop();
    prepared = false;
    if (player) {
        // The SDK destroy call releases playback resources and joins its callbacks.
        destroy(player);
        player = nullptr;
    }
    delete context;
    context = nullptr;
}
