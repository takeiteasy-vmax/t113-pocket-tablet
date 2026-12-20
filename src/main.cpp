#include "cedarplayer.h"
#include "wifi.h"
#include <QtWidgets>
#include <QtMultimedia/QMediaPlayer>
#include <QtMultimediaWidgets/QVideoWidget>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtMultimedia/QAudioOutput>
#endif
#include <QtConcurrent>
#include <QNetworkInterface>
#include <QStorageInfo>
#include <QCryptographicHash>
#include <climits>

static QPushButton *button(const QString &text, QWidget *parent = nullptr)
{
    auto *b = new QPushButton(text, parent);
    b->setMinimumHeight(42);
    return b;
}

static QLabel *heading(const QString &text)
{
    auto *label = new QLabel(text);
    label->setObjectName("heading");
    return label;
}

static QString touchInput(QWidget *parent, const QString &title, const QString &initial, bool secret)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *entry = new QLineEdit(initial);
    entry->setMinimumHeight(45);
    if (secret) entry->setEchoMode(QLineEdit::Password);
    layout->addWidget(entry);
    auto *keys = new QGridLayout;
    const QStringList rows = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm", ":/._-?&=@%", "!#$+*,;~"};
    QVector<QPushButton *> letters;
    bool uppercase = false;
    for (int row = 0; row < rows.size(); ++row) {
        for (int col = 0; col < rows[row].size(); ++col) {
            auto *key = button(QString(rows[row][col]));
            keys->addWidget(key, row, col);
            if (rows[row][col].isLetter()) letters.append(key);
            QObject::connect(key, &QPushButton::clicked, entry, [=]{ entry->insert(key->text()); });
        }
    }
    auto *shift = button("Shift"), *space = button("Space"), *back = button("Delete");
    keys->addWidget(shift, rows.size(), 0, 1, 2);
    keys->addWidget(space, rows.size(), 2, 1, 5);
    keys->addWidget(back, rows.size(), 7, 1, 3);
    QObject::connect(shift, &QPushButton::clicked, &dialog, [&] {
        uppercase = !uppercase;
        for (auto *key : letters) key->setText(uppercase ? key->text().toUpper() : key->text().toLower());
    });
    QObject::connect(space, &QPushButton::clicked, entry, [=]{ entry->insert(" "); });
    QObject::connect(back, &QPushButton::clicked, entry, &QLineEdit::backspace);
    layout->addLayout(keys);
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(actions);
    QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted ? entry->text() : QString();
}

static QString timeText(qint64 ms)
{
    const qint64 seconds = qMax<qint64>(0, ms / 1000);
    return QString("%1:%2").arg(seconds / 60, 2, 10, QChar('0')).arg(seconds % 60, 2, 10, QChar('0'));
}

class Tablet : public QWidget {
public:
    Tablet(bool tina, const QString &mediaRoot, const QString &controlPath)
        : native(tina), root(mediaRoot), socketPath(controlPath), settings("PocketTablet", "Shell")
    {
        setWindowTitle("Pocket Tablet");
        resize(1024, 600);
        setMinimumSize(800, 480);
        auto *outer = new QHBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        auto *rail = new QWidget; rail->setObjectName("rail"); rail->setFixedWidth(148);
        auto *nav = new QVBoxLayout(rail); nav->setContentsMargins(12, 20, 12, 14);
        auto *brand = new QLabel("POCKET\nTABLET"); brand->setObjectName("brand"); nav->addWidget(brand);
        nav->addSpacing(32);
        const QStringList names = {"Library", "Player", "Wi-Fi", "Device"};
        for (int i = 0; i < names.size(); ++i) {
            auto *item = button(names[i]); item->setCheckable(true); nav->addWidget(item);
            tabs.append(item);
            connect(item, &QPushButton::clicked, this, [this, i]{ showPage(i); });
        }
        nav->addStretch();
        auto *platform = new QLabel("T113-S3\nTina Linux"); platform->setObjectName("muted"); nav->addWidget(platform);
        outer->addWidget(rail);
        auto *body = new QVBoxLayout; body->setContentsMargins(20, 10, 20, 14);
        auto *top = new QHBoxLayout;
        auto *name = new QLabel("Pocket Tablet  /  Media terminal"); name->setObjectName("muted"); top->addWidget(name);
        top->addStretch(); clock = new QLabel; clock->setObjectName("brand"); top->addWidget(clock);
        body->addLayout(top);
        pages = new QStackedWidget; body->addWidget(pages, 1); outer->addLayout(body, 1);
        buildLibrary(); buildPlayer(); buildWifi(); buildDevice();
        auto *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this]{ updateClock(); }); timer->start(1000); updateClock();
        if (native) {
            cedar = new CedarPlayer;
            cedar->moveToThread(&playerThread);
            connect(&playerThread, &QThread::finished, cedar, &QObject::deleteLater);
            connect(cedar, &CedarPlayer::status, this, [this](const QString &s){ playerStatus->setText(s); });
            connect(cedar, &CedarPlayer::progress, this, [this](int p,int d){ updateProgress(p,d); });
            connect(cedar, &CedarPlayer::ended, this, [this]{ completed(); });
            playerThread.start();
        } else {
            media = new QMediaPlayer(this); media->setVideoOutput(video);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            audio = new QAudioOutput(this); media->setAudioOutput(audio);
#endif
            connect(media, &QMediaPlayer::positionChanged, this, [this](qint64 p){ updateProgress(p, media->duration()); });
            connect(media, &QMediaPlayer::durationChanged, this, [this](qint64 d){ updateProgress(media->position(), d); });
            connect(media, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus state){
                if (state == QMediaPlayer::EndOfMedia) completed();
                else if (state == QMediaPlayer::LoadedMedia && pendingResume > 0) {
                    media->setPosition(pendingResume); pendingResume = 0;
                } else if (state == QMediaPlayer::BufferingMedia) playerStatus->setText("Buffering…");
            });
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            connect(media, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error e, const QString &){
#else
            connect(media, QOverload<QMediaPlayer::Error>::of(&QMediaPlayer::error), this, [this](QMediaPlayer::Error e){
#endif
                if (e != QMediaPlayer::NoError) playerStatus->setText(media->errorString());
            });
        }
        refreshLibrary(); showPage(0);
    }
    ~Tablet() override
    {
        savePosition();
        if (cedar) {
            QMetaObject::invokeMethod(cedar, &CedarPlayer::stop, Qt::BlockingQueuedConnection);
            playerThread.quit(); playerThread.wait();
        }
    }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (cedar && pages && pages->currentIndex() == 1)
            QTimer::singleShot(0, this, [this]{ updateRect(); });
    }
private:
    bool native;
    QString root, socketPath, source;
    QSettings settings;
    QStackedWidget *pages = nullptr;
    QVector<QPushButton *> tabs;
    QLabel *clock, *playerStatus, *nowPlaying, *positionLabel, *networkStatus, *deviceInfo;
    QListWidget *library, *wifiList;
    QPushButton *scanButton, *connectButton, *continueButton;
    QVideoWidget *video;
    QWidget *surface;
    QSlider *seekBar, *volumeBar, *brightness;
    QMediaPlayer *media = nullptr;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QAudioOutput *audio = nullptr;
#endif
    CedarPlayer *cedar = nullptr;
    QThread playerThread;
    QVector<WifiNetwork> networks;
    qint64 lastPosition = 0, totalDuration = 0, pendingResume = 0;
    QString backlightPath;
    int backlightMaximum = 0;
    bool played = false, leaving = false;

    void updateClock() { clock->setText(QDateTime::currentDateTime().toString("hh:mm  •  MMM d")); }
    QWidget *page(QVBoxLayout **layout)
    {
        auto *widget = new QWidget; *layout = new QVBoxLayout(widget);
        (*layout)->setContentsMargins(0, 7, 0, 0); (*layout)->setSpacing(10);
        pages->addWidget(widget); return widget;
    }
    void buildLibrary()
    {
        QVBoxLayout *layout; page(&layout);
        layout->addWidget(heading("Your media"));
        auto *sub = new QLabel("Local videos, music and direct network streams"); sub->setObjectName("muted"); layout->addWidget(sub);
        auto *row = new QHBoxLayout;
        auto *refresh = button("Refresh library"), *open = button("Open file"), *stream = button("Open URL");
        stream->setObjectName("primary"); row->addWidget(refresh); row->addWidget(open); row->addWidget(stream); layout->addLayout(row);
        library = new QListWidget; library->setAlternatingRowColors(true); layout->addWidget(library,1);
        auto *play = button("Play selected");
        continueButton = button("Continue last video");
        continueButton->setEnabled(QFileInfo::exists(settings.value("lastLocalMedia").toString()));
        row = new QHBoxLayout; row->addWidget(continueButton); row->addStretch(); row->addWidget(play); layout->addLayout(row);
        connect(refresh,&QPushButton::clicked,this,[this]{refreshLibrary();});
        connect(open,&QPushButton::clicked,this,[this]{
            const QString file = QFileDialog::getOpenFileName(this,"Open media",root,"Media (*.mp4 *.mkv *.avi *.mov *.ts *.mp3 *.aac *.flac *.wav);;All files (*)");
            if (!file.isEmpty()) playSource(file);
        });
        connect(stream,&QPushButton::clicked,this,[this]{
            const QString value = touchInput(this,"Direct media URL","https://",false).trimmed();
            if (value.isEmpty()) return;
            const QUrl url(value);
            if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty()) {
                QMessageBox::warning(this,"URL","Enter an HTTP or HTTPS media URL."); return;
            }
            playSource(url.toString(QUrl::FullyEncoded));
        });
        connect(play,&QPushButton::clicked,this,[this]{if(library->currentItem()) playSource(library->currentItem()->data(Qt::UserRole).toString());});
        connect(continueButton,&QPushButton::clicked,this,[this]{
            const QString file = settings.value("lastLocalMedia").toString();
            if (QFileInfo::exists(file)) playSource(file);
            else continueButton->setEnabled(false);
        });
        connect(library,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem *item){playSource(item->data(Qt::UserRole).toString());});
    }
    void refreshLibrary()
    {
        library->clear();
        QDirIterator files(root, {"*.mp4","*.mkv","*.avi","*.mov","*.ts","*.mp3","*.aac","*.flac","*.wav"}, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
        while (files.hasNext() && library->count() < 1000) {
            const QString file = files.next();
            auto *item = new QListWidgetItem(QFileInfo(file).fileName(),library); item->setData(Qt::UserRole,file); item->setToolTip(file);
        }
        library->sortItems();
    }
    void buildPlayer()
    {
        QVBoxLayout *layout; page(&layout);
        nowPlaying = heading("Select media"); nowPlaying->setWordWrap(true); layout->addWidget(nowPlaying);
        surface = new QWidget; surface->setObjectName("videoSurface"); auto *container = new QVBoxLayout(surface); container->setContentsMargins(0,0,0,0);
        video = new QVideoWidget; container->addWidget(video);
        if (native) video->hide();
        layout->addWidget(surface,1);
        playerStatus = new QLabel("Ready"); playerStatus->setObjectName("muted"); layout->addWidget(playerStatus);
        auto *timeline = new QHBoxLayout;
        positionLabel = new QLabel("00:00 / 00:00"); seekBar = new QSlider(Qt::Horizontal); seekBar->setRange(0,1000); seekBar->setEnabled(false);
        timeline->addWidget(positionLabel); timeline->addWidget(seekBar,1); layout->addLayout(timeline);
        auto *controls = new QHBoxLayout;
        auto *play = button("Play"), *pause = button("Pause"), *stop = button("Stop"), *next = button("Next");
        play->setObjectName("primary"); controls->addWidget(play); controls->addWidget(pause); controls->addWidget(stop); controls->addWidget(next);
        controls->addStretch(); controls->addWidget(new QLabel("Volume")); volumeBar = new QSlider(Qt::Horizontal); volumeBar->setRange(0,100); volumeBar->setValue(settings.value("volume",70).toInt()); volumeBar->setMaximumWidth(160); controls->addWidget(volumeBar); layout->addLayout(controls);
        connect(play,&QPushButton::clicked,this,[this]{if(source.isEmpty())return; if(!played)playSource(source); else if(cedar) QMetaObject::invokeMethod(cedar,&CedarPlayer::resume,Qt::QueuedConnection); else media->play();});
        connect(pause,&QPushButton::clicked,this,[this]{if(cedar)QMetaObject::invokeMethod(cedar,&CedarPlayer::pause,Qt::QueuedConnection); else if(media)media->pause(); savePosition();});
        connect(stop,&QPushButton::clicked,this,[this]{stopPlayback();});
        connect(next,&QPushButton::clicked,this,[this]{playNext();});
        connect(seekBar,&QSlider::sliderReleased,this,[this]{const int ms=int(totalDuration*seekBar->value()/1000);if(cedar) QMetaObject::invokeMethod(cedar,"seek",Qt::QueuedConnection,Q_ARG(int,ms)); else media->setPosition(ms);});
        connect(volumeBar,&QSlider::valueChanged,this,[this](int v){settings.setValue("volume",v);if(cedar)QMetaObject::invokeMethod(cedar,"volume",Qt::QueuedConnection,Q_ARG(int,v)); else if(media)setDesktopVolume(v);});
    }
    void setDesktopVolume(int v)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        audio->setVolume(float(v)/100.0f);
#else
        media->setVolume(v);
#endif
    }
    QString positionKey() const {return "resume/"+QString::fromLatin1(QCryptographicHash::hash(source.toUtf8(),QCryptographicHash::Sha256).toHex());}
    void savePosition() {if(!source.isEmpty() && lastPosition>0)settings.setValue(positionKey(),lastPosition);}
    void updateProgress(qint64 pos,qint64 dur)
    {
        if (!played || leaving) return;
        lastPosition=pos; totalDuration=dur; positionLabel->setText(timeText(pos)+" / "+timeText(dur));
        seekBar->setEnabled(dur>0 && dur<=INT_MAX); if(!seekBar->isSliderDown() && dur>0)seekBar->setValue(int(pos*1000/dur));
        if(pos>0 && (pos/1000)%5==0) savePosition();
    }
    void completed() {played=false; settings.remove(positionKey()); lastPosition=0; playerStatus->setText("Finished");}
    void playNext()
    {
        for (int i=0; i<library->count(); ++i) {
            if (library->item(i)->data(Qt::UserRole).toString()==source && i+1<library->count()) {
                library->setCurrentRow(i+1);
                playSource(library->item(i+1)->data(Qt::UserRole).toString());
                return;
            }
        }
        playerStatus->setText("No next item in the media library");
    }
    void stopPlayback()
    {
        savePosition(); played=false; leaving=true;
        if(cedar)QMetaObject::invokeMethod(cedar,&CedarPlayer::stop,Qt::QueuedConnection); else if(media)media->stop();
        leaving=false; playerStatus->setText("Stopped"); seekBar->setEnabled(false);
    }
    void updateRect()
    {
        if (!cedar) return;
        const QRect rect(surface->mapToGlobal(QPoint(0,0)), surface->size());
        QMetaObject::invokeMethod(cedar,"setRect",Qt::QueuedConnection,Q_ARG(QRect,rect));
    }
    void playSource(const QString &value)
    {
        if(value.isEmpty())return;
        if (played) stopPlayback();
        source=value;
        lastPosition=settings.value(positionKey(),0).toLongLong();
        totalDuration=0;
        const QUrl url(value); nowPlaying->setText(url.scheme().startsWith("http") ? url.fileName() : QFileInfo(value).fileName());
        if (QFileInfo(value).isFile()) {
            settings.setValue("lastLocalMedia",value);
            continueButton->setEnabled(true);
        }
        if(nowPlaying->text().isEmpty())nowPlaying->setText("Network stream");
        showPage(1); played=true; playerStatus->setText("Opening media…");
        if(cedar) {
            const QRect rect(surface->mapToGlobal(QPoint(0,0)),surface->size());
            QMetaObject::invokeMethod(cedar,"open",Qt::QueuedConnection,Q_ARG(QString,value),Q_ARG(QRect,rect),Q_ARG(int,int(qMin<qint64>(lastPosition,INT_MAX))),Q_ARG(int,volumeBar->value()));
        } else {
            pendingResume=lastPosition; setDesktopVolume(volumeBar->value());
            const QUrl target = url.scheme().startsWith("http") ? url : QUrl::fromLocalFile(value);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            media->setSource(target);
#else
            media->setMedia(target);
#endif
            media->play();
        }
    }
    void buildWifi()
    {
        QVBoxLayout *layout; page(&layout); layout->addWidget(heading("Wi-Fi"));
        networkStatus=new QLabel("Scan to discover available networks"); networkStatus->setObjectName("muted"); layout->addWidget(networkStatus);
        wifiList=new QListWidget; layout->addWidget(wifiList,1); auto *row=new QHBoxLayout;
        scanButton=button("Scan"); connectButton=button("Connect selected"); connectButton->setObjectName("primary");
        row->addWidget(scanButton);row->addStretch();row->addWidget(connectButton);layout->addLayout(row);
        connect(scanButton,&QPushButton::clicked,this,[this]{
            scanButton->setEnabled(false);connectButton->setEnabled(false);networkStatus->setText("Scanning…");
            auto *watcher=new QFutureWatcher<WifiResult>(this);
            connect(watcher,&QFutureWatcher<WifiResult>::finished,this,[this,watcher]{
                const auto result=watcher->result();networks=result.networks;wifiList->clear();
                for(const auto &n:networks)wifiList->addItem(QString("%1    %2    %3 dBm").arg(QString::fromUtf8(n.ssid),n.security).arg(n.signal));
                networkStatus->setText(result.message);scanButton->setEnabled(true);connectButton->setEnabled(true);watcher->deleteLater();
            });
            const QString path=socketPath;watcher->setFuture(QtConcurrent::run([path]{return scanWifi(path);}));
        });
        connect(connectButton,&QPushButton::clicked,this,[this]{
            const int row=wifiList->currentRow();if(row<0||row>=networks.size())return;
            const auto network=networks[row];QString password;
            if(network.security=="Unsupported"){networkStatus->setText("Unsupported security");return;}
            if(network.security!="Open"){password=touchInput(this,"Wi-Fi password",QString(),true);if(password.isEmpty())return;}
            scanButton->setEnabled(false);connectButton->setEnabled(false);networkStatus->setText("Connecting…");
            auto *watcher=new QFutureWatcher<QString>(this);
            connect(watcher,&QFutureWatcher<QString>::finished,this,[this,watcher]{networkStatus->setText(watcher->result());scanButton->setEnabled(true);connectButton->setEnabled(true);watcher->deleteLater();});
            const QString path=socketPath;watcher->setFuture(QtConcurrent::run([path,network,password]{return connectWifi(path,network,password);}));
        });
    }
    void buildDevice()
    {
        QVBoxLayout *layout; page(&layout); layout->addWidget(heading("Device settings"));
        deviceInfo=new QLabel; deviceInfo->setWordWrap(true); layout->addWidget(deviceInfo);
        auto *refresh=button("Refresh system information");layout->addWidget(refresh);connect(refresh,&QPushButton::clicked,this,[this]{refreshDevice();});
        layout->addWidget(new QLabel("Display brightness")); brightness=new QSlider(Qt::Horizontal);brightness->setRange(5,100);layout->addWidget(brightness);
        const QString configured=qEnvironmentVariable("POCKET_BACKLIGHT");
        QDir backlights("/sys/class/backlight");const auto list=backlights.entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        backlightPath=!configured.isEmpty()?configured:(list.isEmpty()?QString():backlights.filePath(list.first()));
        QFile maxFile(backlightPath+"/max_brightness"), current(backlightPath+"/brightness");
        if(!backlightPath.isEmpty()&&maxFile.open(QIODevice::ReadOnly)&&current.open(QIODevice::ReadOnly)){
            backlightMaximum=maxFile.readAll().trimmed().toInt();if(backlightMaximum>0)brightness->setValue(current.readAll().trimmed().toInt()*100/backlightMaximum);
        }
        brightness->setEnabled(backlightMaximum>0);
        auto *hint=new QLabel(backlightMaximum>0?"Changes apply to the current backlight device":"Backlight interface unavailable");hint->setObjectName("muted");layout->addWidget(hint);
        connect(brightness,&QSlider::sliderReleased,this,[this,hint]{
            QFile file(backlightPath+"/brightness");const QByteArray value=QByteArray::number(qMax(1,int(qint64(brightness->value())*backlightMaximum/100)));
            if(!file.open(QIODevice::WriteOnly)||file.write(value)!=value.size())hint->setText("Brightness write failed; check device permissions");else hint->setText("Brightness updated");
        });
        layout->addStretch();refreshDevice();
    }
    void refreshDevice()
    {
        QStringList ips;for(const auto &address:QNetworkInterface::allAddresses())if(!address.isLoopback()&&address.protocol()==QAbstractSocket::IPv4Protocol)ips<<address.toString();
        QStorageInfo disk(root);if(!disk.isValid())disk=QStorageInfo::root();
        deviceInfo->setText(QString("Platform: %1  /  %2\nDisplay: %3 × %4\nMedia folder: %5\nFree storage: %6 MiB\nIP address: %7\nPlayback: %8")
            .arg(QSysInfo::prettyProductName(),QSysInfo::currentCpuArchitecture()).arg(width()).arg(height()).arg(root).arg(disk.bytesAvailable()/1048576).arg(ips.join(", "),native?"Tina CedarX / TPlayer":"Qt Multimedia"));
    }
    void showPage(int index)
    {
        if(pages->currentIndex()==1&&index!=1&&played)stopPlayback();
        pages->setCurrentIndex(index);for(int i=0;i<tabs.size();++i)tabs[i]->setChecked(i==index);
        if(index==1)QTimer::singleShot(0,this,[this]{updateRect();});
        if(index==3)refreshDevice();
    }
};

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    app.setStyle("Fusion");
    const QString fontFile = qEnvironmentVariable("POCKET_FONT_FILE");
    if (!fontFile.isEmpty()) {
        const int fontId = QFontDatabase::addApplicationFont(fontFile);
        const auto families = QFontDatabase::applicationFontFamilies(fontId);
        if (!families.isEmpty()) app.setFont(QFont(families.first()));
    }
    app.setStyleSheet(R"(
        QWidget { background:#101823; color:#e8eef7; font-size:15px; }
        QWidget#rail { background:#172332; }
        QLabel#brand { font-size:16px; font-weight:700; color:#9de5d7; }
        QLabel#heading { font-size:27px; font-weight:700; }
        QLabel#muted { color:#a4b4c6; }
        QPushButton { background:#243447; border:1px solid #35495f; border-radius:8px; padding:7px 12px; font-weight:600; }
        QPushButton:checked, QPushButton#primary { background:#79d9c4; color:#10232b; border:1px solid #79d9c4; }
        QPushButton:disabled { color:#718196; background:#1b2837; }
        QListWidget,QLineEdit { background:#172332; border:1px solid #35495f; border-radius:8px; padding:6px; }
        QListWidget::item { min-height:48px; padding:4px 10px; }
        QListWidget::item:alternate { background:#1c2b3c; }
        QListWidget::item:selected { background:#315e66; color:white; }
        QWidget#videoSurface { background:#05080d; border:1px solid #35495f; }
        QSlider::groove:horizontal { height:7px; background:#314359; border-radius:3px; }
        QSlider::handle:horizontal { background:#79d9c4; width:22px; height:22px; margin:-8px 0; border-radius:11px; }
    )");
    QCommandLineParser parser;parser.addHelpOption();
    QCommandLineOption tina("tina","Use the Tina TPlayer backend"), windowed("windowed","Run in a desktop window"),
        root("media-dir","Media folder","path","/mnt/UDISK"), socket("wifi-socket","wpa_supplicant control socket","path","/var/sockets/wlan0"),
        screenshot("screenshot","Capture the shell and exit","path");
    parser.addOptions({tina,windowed,root,socket,screenshot});parser.process(app);
    Tablet tablet(parser.isSet(tina),parser.value(root),parser.value(socket));
    if(parser.isSet(windowed)||parser.isSet(screenshot))tablet.show();else tablet.showFullScreen();
    if(parser.isSet(screenshot))QTimer::singleShot(300,&app,[&]{app.exit(tablet.grab().save(parser.value(screenshot))?0:1);});
    return app.exec();
}
