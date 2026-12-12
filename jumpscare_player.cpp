// jumpscare_player - transparent fullscreen overlay player (single run).
//
// Loads pre-cropped RGBA frames for a named jumpscare, picks a random
// monitor (unless told otherwise), and plays the frames for the clip's
// duration inside a window that:
//   * never takes keyboard focus (layer-shell surface with keyboard
//     interactivity None + activateOnShow=false; on non-Wayland a
//     WA_ShowWithoutActivating frameless tool window),
//   * is always on top (layer-shell Overlay layer on Wayland; Qt
//     WindowStaysOnTopHint elsewhere),
//   * is click-through (WindowTransparentForInput / empty input mask;
//     mouse events are also ignored defensively).
// The desktop shows through everywhere except where the subject is.
//
// Build (KDE Wayland):
//   g++ -O2 -std=c++17 -fPIC -Wall -o jumpscare_player jumpscare_player.cpp \
//       $(pkg-config --cflags --libs Qt6Widgets Qt6Gui Qt6Core) \
//       -I/usr/include/LayerShellQt -lLayerShellQtInterface
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QShowEvent>
#include <QWheelEvent>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <random>
#include <string>
#include <vector>
#include <chrono>

#include <LayerShellQt/Shell>
#include <LayerShellQt/Window>

namespace {

QString baseDir()
{
    // The binary lives in ~/.local/share/jumpscare/ next to jumpscares/.
    return QCoreApplication::applicationDirPath();
}

bool debugEnabled()
{
    static const bool on = [] {
        const std::string v = qEnvironmentVariable("JUMPSCARE_DEBUG").toStdString();
        return v == "1" || v == "true" || v == "yes";
    }();
    return on;
}

void dbg(const std::string &msg)
{
    if (debugEnabled())
        std::fprintf(stderr, "[jumpscare-player] %s\n", msg.c_str());
}

QCoreApplication *g_app = nullptr;
void onSignal(int)
{
    if (g_app)
        g_app->quit();
}

struct FrameInfo {
    QImage image; // null when the frame is empty (subject off-screen)
    bool valid = false;
    int x = 0, y = 0, w = 0, h = 0;
};

class Overlay : public QWidget {
public:
    Overlay(std::vector<FrameInfo> frames, int sourceW, int sourceH, bool flip)
        : frames_(std::move(frames)), sourceW_(sourceW), sourceH_(sourceH), flip_(flip)
    {
    }

    int index = -1;
    int frameCount() const { return static_cast<int>(frames_.size()); }

    void setLayerScreen(QScreen *screen) { layerScreen_ = screen; }

protected:
    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        if (layerDone_ || !layerScreen_)
            return;
        layerDone_ = true;
        // Now that the platform window exists, LayerShellQt::Window::get
        // can attach: OVERLAY layer (above every toplevel), keyboard
        // interactivity None + activateOnShow=false (never takes focus),
        // anchored to the chosen output, empty input mask (click-through).
        auto *layer = LayerShellQt::Window::get(windowHandle());
        dbg("LayerShellQt::Window::get returned "
            + std::to_string(reinterpret_cast<uintptr_t>(layer)));
        if (!layer) {
            dbg("WARNING: no layer-shell wrapper, keeping plain window");
            return;
        }
        layer->setLayer(LayerShellQt::Window::LayerOverlay);
        LayerShellQt::Window::Anchors anchors = LayerShellQt::Window::AnchorTop;
        anchors |= LayerShellQt::Window::AnchorBottom;
        anchors |= LayerShellQt::Window::AnchorLeft;
        anchors |= LayerShellQt::Window::AnchorRight;
        layer->setAnchors(anchors);
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layer->setActivateOnShow(false);
        layer->setScreen(layerScreen_);
        layer->setScope(QStringLiteral("jumpscare-overlay"));
        layer->setCloseOnDismissed(true);
        layer->setDesiredSize(layerScreen_->size());
        setMask(QRegion());
        dbg("layer-shell overlay configured (Overlay layer, keyboard none)");
    }

    void paintEvent(QPaintEvent *) override
    {
        if (index < 0 || index >= static_cast<int>(frames_.size()))
            return;
        const FrameInfo &f = frames_[index];
        if (!f.valid || f.image.isNull())
            return;
        // Uniform (aspect-correct) fit, centred: a square source is
        // scaled by height and centred horizontally instead of being
        // stretched to the 16:9 screen. For a 16:9 source this is
        // effectively identical to filling the screen.
        const double scale = std::min(double(width()) / double(sourceW_),
                                      double(height()) / double(sourceH_));
        const double padX = (double(width()) - sourceW_ * scale) / 2.0;
        const double padY = (double(height()) - sourceH_ * scale) / 2.0;
        int x = f.x;
        if (flip_)
            x = sourceW_ - f.x - f.w;
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(QRectF(padX + x * scale, padY + f.y * scale,
                                 f.w * scale, f.h * scale), f.image,
                          QRectF(f.image.rect()));
    }

    // Click-through is done by the empty input region; ignore input anyway.
    void mousePressEvent(QMouseEvent *e) override
    {
        dbg("overlay received mousePress at (" + std::to_string(e->pos().x()) + ","
            + std::to_string(e->pos().y()) + ") - click-through FAILED");
        e->ignore();
    }
    void mouseReleaseEvent(QMouseEvent *e) override { e->ignore(); }
    void mouseMoveEvent(QMouseEvent *e) override { e->ignore(); }
    void mouseDoubleClickEvent(QMouseEvent *e) override { e->ignore(); }
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }

private:
    std::vector<FrameInfo> frames_;
    int sourceW_, sourceH_;
    bool flip_;
    QScreen *layerScreen_ = nullptr;
    bool layerDone_ = false;
};

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    g_app = &app;
    LayerShellQt::Shell::useLayerShell();
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    const QString base = baseDir();

    std::string name, screenshot;
    int screenIndex = -1;
    int screenshotAtMs = 900;
    std::string direction = "random";
    const QStringList args = QCoreApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString a = args.at(i);
        auto next = [&]() -> QString { return i + 1 < args.size() ? args.at(++i) : QString(); };
        if (a == QLatin1String("--name"))
            name = next().toStdString();
        else if (a == QLatin1String("--screen"))
            screenIndex = next().toInt();
        else if (a == QLatin1String("--direction"))
            direction = next().toStdString();
        else if (a == QLatin1String("--screenshot"))
            screenshot = next().toStdString();
        else if (a == QLatin1String("--screenshot-at-ms"))
            screenshotAtMs = next().toInt();
    }
    if (name.empty()) {
        std::fprintf(stderr, "jumpscare player: --name is required\n");
        return 2;
    }

    const QString folderPath = base + QStringLiteral("/jumpscares/") + QString::fromStdString(name);
    QFile metaFile(folderPath + QStringLiteral("/meta.json"));
    if (!metaFile.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "jumpscare player: no such jumpscare: %s\n", name.c_str());
        return 2;
    }
    QJsonDocument metaDoc = QJsonDocument::fromJson(metaFile.readAll());
    const QJsonObject meta = metaDoc.object();
    const double fps = meta.value(QStringLiteral("fps")).toDouble(30.0);
    const int sourceW = meta.value(QStringLiteral("source_width")).toInt();
    const int sourceH = meta.value(QStringLiteral("source_height")).toInt();
    const QJsonArray framesArr = meta.value(QStringLiteral("frames")).toArray();

    std::mt19937 rng(std::random_device{}());
    const bool flip = direction == "right"
        || (direction == "random" && std::uniform_real_distribution<double>(0.0, 1.0)(rng) < 0.5);
    int loopMin = meta.value(QStringLiteral("loop_min")).toInt(1);
    int loopMax = meta.value(QStringLiteral("loop_max")).toInt(1);
    if (loopMin < 1)
        loopMin = 1;
    if (loopMax < loopMin)
        loopMax = loopMin;
    const int loops = std::uniform_int_distribution<int>(loopMin, loopMax)(rng);
    dbg("loops chosen: " + std::to_string(loops) + " (range "
        + std::to_string(loopMin) + "-" + std::to_string(loopMax) + ")");

    std::vector<FrameInfo> frames;
    frames.reserve(framesArr.size());
    for (const QJsonValue &v : framesArr) {
        FrameInfo f;
        if (v.isObject()) {
            const QJsonObject o = v.toObject();
            QImage img(folderPath + QLatin1Char('/') + o.value(QStringLiteral("file")).toString());
            if (!img.isNull()) {
                if (flip)
                    img = img.flipped(Qt::Horizontal);
                f.image = std::move(img);
                f.valid = true;
                f.x = o.value(QStringLiteral("x")).toInt();
                f.y = o.value(QStringLiteral("y")).toInt();
                f.w = o.value(QStringLiteral("w")).toInt();
                f.h = o.value(QStringLiteral("h")).toInt();
            }
        }
        frames.push_back(std::move(f));
    }

    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty()) {
        std::fprintf(stderr, "jumpscare player: no screens found\n");
        return 2;
    }
    QScreen *screen = screens.first();
    if (screenIndex >= 0 && screenIndex < screens.size())
        screen = screens.at(screenIndex);
    else
        screen = screens.at(std::uniform_int_distribution<int>(0, screens.size() - 1)(rng));

    Overlay window(std::move(frames), sourceW, sourceH, flip);
    window.setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                          | Qt::Tool | Qt::WindowTransparentForInput);
    window.setAttribute(Qt::WA_TranslucentBackground);
    window.setAttribute(Qt::WA_NoSystemBackground);
    window.setAttribute(Qt::WA_ShowWithoutActivating, true);
    window.setFocusPolicy(Qt::NoFocus);
    window.setWindowTitle(QStringLiteral("jumpscare-overlay-%1").arg(QCoreApplication::applicationPid()));
    window.setGeometry(screen->geometry());

    const bool isWayland = QGuiApplication::platformName() == QLatin1String("wayland");
    if (isWayland)
        window.setLayerScreen(screen); // configured in Overlay::showEvent()

    const QString pidPath = base + QStringLiteral("/player.pid");
    {
        QFile pidFile(pidPath);
        if (pidFile.open(QIODevice::WriteOnly))
            pidFile.write(QByteArray::number(QCoreApplication::applicationPid()));
    }
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&]() {
        QFile pidFile(pidPath);
        if (pidFile.open(QIODevice::ReadOnly)
            && pidFile.readAll().trimmed() == QByteArray::number(QCoreApplication::applicationPid()))
            pidFile.remove();
    });

    const auto started = std::chrono::steady_clock::now();
    const int intervalMs = std::max(1, int(std::lround(1000.0 / fps)));
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - started).count();
        const int idx = int(elapsed * fps);
        const int total = window.frameCount() * loops;
        if (idx >= total) {
            app.quit();
            return;
        }
        const int frameIdx = idx % window.frameCount();
        if (frameIdx != window.index) {
            window.index = frameIdx;
            window.update();
        }
    });

    window.show();
    {
        const QRect g = screen->geometry();
        dbg("overlay shown, screen geometry=(" + std::to_string(g.x()) + ","
            + std::to_string(g.y()) + "," + std::to_string(g.width()) + ","
            + std::to_string(g.height()) + ") layerShell=" + (isWayland ? "yes" : "no"));
    }
    timer.start(intervalMs);
    QTimer::singleShot(int(window.frameCount() * loops / fps * 1000) + 3000,
                       [&]() { app.quit(); });

    if (!screenshot.empty()) {
        const std::string shotPath = screenshot;
        const int atMs = screenshotAtMs;
        QTimer::singleShot(atMs, [&, shotPath, atMs]() {
            const int idx = std::min(int(atMs / 1000.0 * fps), window.frameCount() - 1);
            window.index = idx;
            window.update();
            QCoreApplication::processEvents();
            const QPixmap pix = window.grab();
            dbg("screenshot grab: null=" + std::to_string(pix.isNull())
                + " size=" + std::to_string(pix.width()) + "x"
                + std::to_string(pix.height()));
            const QString p = QString::fromStdString(shotPath);
            dbg("screenshot save(PNG): " + std::to_string(pix.save(p, "PNG"))
                + " path=" + p.toStdString()
                + " exists=" + std::to_string(QFileInfo::exists(p))
                + " size=" + std::to_string(QFileInfo(p).size()));
        });
    }

    return app.exec();
}
