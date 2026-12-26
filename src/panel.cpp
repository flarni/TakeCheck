// SPDX-License-Identifier: GPL-2.0-or-later
#include "panel.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace tc {
namespace {
const QString replayNote = "Listen to each saved track to confirm the right sounds. A mixed track cannot prove which sources you hear.";
const QString mint = "#65e4c0", amber = "#ffca76", red = "#ff8c91", blue = "#9bb6ff";
QString colorFor(Level level)
{
    return level == Level::Good ? mint : level == Level::Review ? amber : red;
}

QPixmap glyph(const QString &name, const QString &color, int size)
{
    QPixmap img(size * 3, size * 3);
    img.setDevicePixelRatio(3);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(size / 32.0, size / 32.0);
    QColor ink(color), tint(ink);
    tint.setAlpha(25);
    p.setPen(Qt::NoPen);
    p.setBrush(name == "brand" ? ink : tint);
    p.drawRoundedRect(QRectF(0, 0, 32, 32), 9, 9);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(name == "brand" ? QColor("#0b2220") : ink, 2.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto line = [&](int x, int y, int a, int b) { p.drawLine(x, y, a, b); };
    if (name == "brand" || name == "wave") {
        line(6, 14, 6, 18); line(10, 9, 10, 23); line(14, 12, 14, 17);
        line(17, 18, 20, 21); line(20, 21, 26, 12);
    } else if (name == "good") {
        line(8, 16, 14, 22); line(14, 22, 24, 10);
    } else if (name == "review") {
        line(16, 8, 16, 17); line(16, 23, 16, 23);
    } else if (name == "bad") {
        line(10, 10, 22, 22); line(10, 22, 22, 10);
    } else if (name == "record") {
        p.setBrush(ink);
        p.drawEllipse(QPointF(16, 16), 6, 6);
    } else if (name == "screen") {
        p.drawRoundedRect(QRectF(6, 8, 20, 14), 2, 2);
        line(16, 22, 16, 25); line(12, 25, 20, 25);
    } else if (name == "disk") {
        p.drawRoundedRect(QRectF(6, 10, 20, 13), 2, 2);
        line(6, 17, 26, 17); line(21, 20, 22, 20);
    } else {
        p.drawEllipse(QPointF(16, 16), 9, 9);
        line(16, 11, 16, 16); line(16, 16, 20, 18);
    }
    return img;
}

QLabel *label(const QString &content, const QString &style, bool wrap = false)
{
    auto *w = new QLabel;
    w->setTextFormat(Qt::PlainText);
    w->setText(content);
    w->setWordWrap(wrap);
    w->setStyleSheet("background: transparent; padding: 0; border: 0; " + style);
    if (wrap) w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return w;
}

QPushButton *button(QString text, QString id)
{
    auto *b = new QPushButton(text);
    b->setObjectName(id);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    b->setMinimumHeight(38);
    return b;
}

class Meter final : public QWidget {
    double peak;
public:
    explicit Meter(double value) : peak(value) { setFixedSize(70, 8); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        for (int i = 0; i < 14; ++i) {
            bool lit = peak >= -60 + i * 4.5;
            p.fillRect(i * 5, 0, 3, 8, QColor(lit ? (i >= 13 ? red : i >= 11 ? amber : mint) : "#364354"));
        }
    }
};
} // namespace

Panel::Panel(QWidget *parent) : QDialog(parent)
{
    setObjectName("takecheckPanel");
    setAcceptDrops(true);
    setWindowTitle("TakeCheck");
    setWindowIcon(QIcon(glyph("brand", mint, 32)));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setStyleSheet(R"(
        QDialog#takecheckPanel { background: #10151e; }
        QWidget { font-family: "Segoe UI"; font-size: 13px; color: #eef4fa; }
        QScrollArea, QWidget#content, QWidget#qt_scrollarea_viewport { border: none; background: #10151e; }
        QFrame#card { background: #1a2230; border: 1px solid #293445; border-radius: 10px; }
        QPushButton { background: #202b3b; color: #e5ecf4; font-weight: 600; padding: 0 12px;
                      border: 1px solid #344256; border-radius: 8px; }
        QPushButton:hover { background: #2b3b51; }
        QPushButton:pressed { background: #182332; }
        QPushButton:disabled { background: #273344; color: #9daabe; }
        QPushButton#run { background: #65e4c0; color: #092822; border: 1px solid #65e4c0; }
        QPushButton#run:hover { background: #88f7d8; }
        QPushButton#run:pressed { background: #49c9a7; }
        QPushButton#run:disabled { background: #26443f; color: #a4c6c0; border: 1px solid #31554e; }
        QPushButton:focus { border: 2px solid #b2caff; }
        QPushButton#run:focus { border: 2px solid white; }
        QProgressBar { background: #273547; border-radius: 3px; border: 0; }
        QProgressBar::chunk { background: #65e4c0; border-radius: 3px; }
        QScrollBar:vertical { width: 7px; background: transparent; margin: 0; }
        QScrollBar::handle:vertical { background: #43536b; border-radius: 3px; min-height: 28px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
    )");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(23, 19, 23, 21);
    layout->setSpacing(12);
    auto *header = new QHBoxLayout;
    auto *mark = label("", "");
    mark->setPixmap(glyph("brand", mint, 31));
    header->addWidget(mark);
    header->addSpacing(3);
    header->addWidget(label("TakeCheck", "font-size: 18px; font-weight: 700;"));
    header->addStretch();
    header->addWidget(label("OBS STUDIO    /    v" TC_VERSION, "font-size: 11px; font-weight: 600; color: #9baac0; letter-spacing: 1px;"));
    layout->addLayout(header);
    layout->addSpacing(1);
    auto *status = new QHBoxLayout;
    status->setSpacing(14);
    symbol = label("", "");
    status->addWidget(symbol);
    auto *intro = new QVBoxLayout;
    intro->setSpacing(3);
    headline = label("", "font-size: 23px; font-weight: 700;", true);
    headline->setObjectName("headline");
    subtitle = label("", "font-size: 13px; color: #b6c4d7;", true);
    intro->addWidget(headline);
    intro->addWidget(subtitle);
    status->addLayout(intro, 1);
    layout->addLayout(status);
    bar = new QProgressBar;
    bar->setTextVisible(false);
    bar->setFixedHeight(6);
    layout->addWidget(bar);
    scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    content->setObjectName("content");
    list = new QVBoxLayout(content);
    list->setContentsMargins(0, 0, 4, 0);
    list->setSpacing(6);
    list->setAlignment(Qt::AlignTop);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);
    note = label("", "font-size: 12px; color: #aab9cd;", true);
    layout->addWidget(note);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    layout->addLayout(buttons);
    browse = button("Check file…", "browse");
    copy = button("Copy report", "copy");
    copy->setToolTip("Copy results without source names or file paths");
    folder = button("Folder", "folder");
    folder->setToolTip("Open the folder containing this recording");
    primary = button("Run 10 s test", "run");
    primary->setMinimumWidth(146);
    for (auto *b : {browse, copy, folder}) buttons->addWidget(b);
    buttons->addStretch();
    buttons->addWidget(primary);
    connect(primary, &QPushButton::clicked, this, [this] {
        if (activePreview) listen({}, 0);
        if (running) cancel();
        else start();
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        if (activePreview) listen({}, 0);
        auto path = QFileDialog::getOpenFileName(this, "Check a saved recording", {},
            "Recordings (*.mkv *.mp4 *.mov *.flv *.ts *.m4v *.avi *.webm)");
        if (!path.isEmpty()) inspect(path);
    });
    connect(folder, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(location).absolutePath()));
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(results);
        copy->setText("Copied");
        QTimer::singleShot(1500, this, [this] { copy->setText("Copy report"); });
    });
    setMinimumSize(524, 395);
    resize(594, std::min(500, parent->screen()->availableGeometry().height() - 70));
    ready();
}

void Panel::banner(QString title, QString sub, QString color, QString icon)
{
    symbol->setPixmap(glyph(icon, color, 48));
    headline->setText(title);
    subtitle->setText(sub);
}

void Panel::clear()
{
    while (auto *child = list->takeAt(0)) {
        delete child->widget();
        delete child;
    }
    scroll->verticalScrollBar()->setValue(0);
}

void Panel::actions(bool pending, bool canCancel)
{
    running = pending;
    primary->setEnabled(!pending || canCancel);
    primary->setText(pending ? (canCancel ? "Cancel" : "Please wait…") : "Run 10 s test");
    browse->setVisible(!pending);
    folder->setVisible(!pending && !location.isEmpty());
    copy->setVisible(!pending && !results.isEmpty());
    bar->setVisible(pending);
}

void Panel::section(QString title)
{
    auto *heading = label(title, "color: #a5b6d0; font-size: 11px; font-weight: 700; letter-spacing: 1.3px; padding-top: 5px;");
    list->addWidget(heading);
}

void Panel::item(QString name, QString detail, QString tag, QString color, QString icon, double peak, int preview)
{
    auto *box = new QFrame;
    box->setObjectName("card");
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(13, 10, 14, 10);
    row->setSpacing(12);
    auto *mark = label("", "");
    mark->setPixmap(glyph(icon, color, 28));
    row->addWidget(mark);
    auto *words = new QVBoxLayout;
    words->setSpacing(2);
    auto *title = label("", "font-weight: 600; font-size: 14px;");
    title->setText(title->fontMetrics().elidedText(name, Qt::ElideRight, 238));
    title->setToolTip(Qt::convertFromPlainText(name));
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    words->addWidget(title);
    words->addWidget(label(detail, "font-size: 12px; color: #b3c2d7;", true));
    row->addLayout(words, 1);
    if (preview) {
        auto *play = button("Listen", "play" + QString::number(preview));
        play->setAccessibleName("Listen to " + name);
        play->setToolTip("Play only this track on your Windows audio output at reduced volume");
        play->setFixedSize(62, 30);
        play->setStyleSheet("padding: 0; font-size: 12px;");
        row->addWidget(play);
        connect(play, &QPushButton::clicked, this, [this, play, preview, name] {
            bool same = activePreview == play;
            if (activePreview) listen({}, 0);
            if (same) return;
            activePreview = play;
            play->setText("Stop");
            note->setText("Previewing " + name + " at reduced volume on the default Windows output.");
            listen(location, preview);
        });
    }
    if (!tag.isEmpty()) {
        auto *right = new QVBoxLayout;
        right->setSpacing(5);
        auto *badge = label(tag, "font-weight: 600; color: " + color + ";");
        right->addWidget(badge, 0, Qt::AlignRight);
        if (peak >= -120) right->addWidget(new Meter(peak), 0, Qt::AlignRight);
        row->addLayout(right);
    }
    list->addWidget(box);
}

void Panel::ready()
{
    location.clear();
    results.clear();
    actions(false);
    banner("Check before you record", "Test the current scene and inspect the file OBS saves.", mint, "wave");
    clear();
    section("DURING THE 10-SECOND TEST");
    item("Speak into your mic", "Say a few words and play the game or desktop sounds you want to check.", {}, mint, "wave");
    item("Move something on screen", "Switch from a still image to moving content so the video check can detect motion.", {}, blue, "screen");
    item("Listen to each saved track", "Compare the recorded audio with the signals and routing in the mixer.", {}, mint, "disk");
    note->setText("OBS keeps the test clip in your recording folder. Nothing is uploaded. Drop a saved recording here to check its first 15 seconds.");
}

void Panel::busy(QString title, QString detail, bool canCancel)
{
    location.clear();
    results.clear();
    clear();
    actions(true, canCancel);
    banner(title, detail, mint, "clock");
    bar->setRange(0, 0);
    second = -1;
    note->setText("Analysis runs locally. Your recording settings and saved files stay intact.");
}

void Panel::progress(int ms, const QList<Input> &inputs)
{
    bar->setRange(0, 10000);
    bar->setValue(std::clamp(ms, 0, 10000));
    if (second == ms / 1000) return;
    second = ms / 1000;
    banner(QString("Recording  ·  %1 s left").arg(std::max(0, 10 - second)),
           "Speak, play audio and move something in the recorded scene.", red, "record");
    clear();
    section("LIVE INPUTS   /   PEAK SO FAR");
    for (const auto &v : inputs) {
        const bool quiet = v.peak < -60;
        auto tag = v.muted ? "Muted" : v.monitorOnly ? "Monitor only" : quiet ? "Listening" : "Signal";
        item(v.name, quiet ? "Waiting for audio" : QString::number(v.peak, 'f', 1) + " dBFS peak",
             tag, v.muted || v.monitorOnly ? amber : quiet ? blue : mint, "wave", v.muted ? -120 : v.peak);
    }
    if (inputs.isEmpty()) item("No active inputs", "Add audio sources in OBS to check their signals.", {}, amber, "review");
    note->setText("The test stops automatically. Cancel stops the test early and keeps the partial clip.");
}

void Panel::problem(QString message)
{
    location.clear();
    results.clear();
    actions(false);
    banner("Check incomplete", "No pass result was issued.", amber, "review");
    clear();
    section("NEXT STEP");
    item("Try again", message, {}, amber, "review");
    note->setText("You can also check a finished recording with Check file.");
}

void Panel::showReport(Report report, QString file)
{
    location = file;
    results = report.text();
    actions(false);
    auto icon = [](Level l) { return l == Level::Good ? "good" : l == Level::Review ? "review" : "bad"; };
    banner(report.title, report.summary, colorFor(report.level), icon(report.level));
    clear();
    for (auto group : {Group::Recording, Group::Inputs, Group::Storage}) {
        bool first = true;
        for (const auto &row : report.rows) {
            if (row.group != group) continue;
            if (first) section(group == Group::Recording ? "SAVED FILE" : group == Group::Inputs ? "OBS INPUTS   /   LIVE SIGNAL & ROUTING" : "STORAGE");
            first = false;
            item(row.title, row.detail, row.badge, colorFor(row.level), icon(row.level), row.peak, row.preview);
        }
    }
    note->setText(replayNote);
    note->setToolTip(Qt::convertFromPlainText(file));
    primary->setText("Run new test");
    const int preferred = std::min(780, 323 + 70 * int(report.rows.size()));
    if (height() < preferred) {
        auto bounds = screen()->availableGeometry();
        resize(width(), std::min(preferred, bounds.height() - 64));
        if (frameGeometry().bottom() > bounds.bottom()) move(x(), bounds.bottom() - frameGeometry().height() - 6);
    }
}

void Panel::playbackEnded(QString message)
{
    if (!activePreview) return;
    activePreview->setText("Listen");
    activePreview.clear();
    note->setText(message.isEmpty() ? replayNote : message);
}

void Panel::dragEnterEvent(QDragEnterEvent *event)
{
    const auto files = event->mimeData()->urls();
    if (!running && files.size() == 1 && files.front().isLocalFile())
        event->acceptProposedAction();
}

void Panel::dropEvent(QDropEvent *event)
{
    const auto files = event->mimeData()->urls();
    if (running || files.size() != 1 || !files.front().isLocalFile()) return;
    if (activePreview) listen({}, 0);
    inspect(files.front().toLocalFile());
    event->acceptProposedAction();
}

void Panel::reject()
{
    if (activePreview) listen({}, 0);
    if (running) {
        if (primary->isEnabled()) cancel();
        return;
    }
    QDialog::reject();
}
} // namespace tc
