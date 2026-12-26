// SPDX-License-Identifier: GPL-2.0-or-later
#include "panel.hpp"
#include "scope.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace tc {
// Measure after Qt has applied the OBS font, scale and layout. The full name
// remains available to assistive technology even if the visible text is shortened.
class FittedLabel final : public QLabel {
    QString original;
    bool twoLines;

    QFont detailFont() const
    {
        QFont detail = font();
        detail.setPixelSize(12);
        detail.setWeight(QFont::Normal);
        return detail;
    }

    QString qualifier(QString tail, int room) const
    {
        const QFontMetrics fm(detailFont(), this);
        if (fm.horizontalAdvance(tail) <= room) return tail;
        // Prefer complete words and the device number to fragments of a long USB name.
        if (tail.endsWith(')') && tail.contains(" (")) {
            tail.chop(1);
            tail.replace(" (", " ");
        }
        const auto words = tail.split(' ', Qt::SkipEmptyParts);
        if (words.size() >= 3) {
            for (int n : {2, 1}) {
                if (words.size() <= n + 1) continue;
                auto result = words.first() + " … " + tail.section(' ', -n);
                if (fm.horizontalAdvance(result) <= room) return result;
            }
        }
        return fm.elidedText(tail, Qt::ElideMiddle, room);
    }

    void paintEvent(QPaintEvent *event) override
    {
        if (!twoLines || !text().contains('\n')) { QLabel::paintEvent(event); return; }
        QPainter p(this);
        const auto small = detailFont();
        const int first = fontMetrics().height();
        const int second = QFontMetrics(small, this).height();
        const int y = (height() - first - second) / 2;
        const int align = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
        p.setPen(QColor(ui::paper));
        p.drawText(0, y, width(), first, align, text().section('\n', 0, 0));
        p.setFont(small);
        p.setPen(QColor(ui::secondary));
        p.drawText(0, y + first, width(), second, align, text().section('\n', 1));
    }

    void fit()
    {
        const auto text = original.simplified();
        const auto fm = fontMetrics();
        const int room = std::max(0, contentsRect().width() - 3);
        auto shorten = [&](const QString &s) { return fm.elidedText(s, Qt::ElideMiddle, room); };
        QString display = shorten(text);
        if (twoLines && fm.horizontalAdvance(text) > room) {
            qsizetype split = 0;
            for (auto i = text.indexOf(' '); i > 0; i = text.indexOf(' ', i + 1)) {
                if (fm.horizontalAdvance(text, int(i)) > room) break;
                split = i;
            }
            if (split) {
                auto head = text.left(split);
                auto tail = text.mid(split + 1);
                for (auto delimiter : {"•", "—", "–", "-", "|"}) {
                    if (head.endsWith(QString(" ") + delimiter)) head.chop(2);
                    if (tail.startsWith(QString(delimiter) + " ")) tail.remove(0, 2);
                }
                display = shorten(head) + '\n' + qualifier(tail, room);
            }
        }
        if (display != this->text()) setText(display);
    }

    void resizeEvent(QResizeEvent *event) override { QLabel::resizeEvent(event); fit(); }
    void showEvent(QShowEvent *event) override { QLabel::showEvent(event); fit(); }
    void changeEvent(QEvent *event) override
    {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange) fit();
    }

public:
    explicit FittedLabel(bool allowSecondLine) : twoLines(allowSecondLine)
    {
        setTextFormat(Qt::PlainText);
        setSizePolicy(twoLines ? QSizePolicy::Fixed : QSizePolicy::Ignored, QSizePolicy::Preferred);
        setObjectName(twoLines ? "sourceName" : "context");
        setStyleSheet(QString("background:transparent; padding:0; border:none; ") +
                      (twoLines ? "color:#edf0f6; font-size:14px; font-weight:500;" :
                                  "color:#a0a9be; font-size:13px;"));
    }
    void setFullText(const QString &value)
    {
        if (original == value) return;
        original = value;
        setAccessibleName(value);
        setToolTip(Qt::convertFromPlainText(value));
        fit();
    }
};

namespace {
constexpr int leftColumn = 184, rightColumn = 144;
const QString listenHint = "Click a waveform to listen from that point.";
const QString mono = "font-family: 'IBM Plex Mono', Consolas;";
const QString medium = "font-weight: 500;";

QLabel *label(QString value, QString color = ui::paper, int size = 14, QString extra = {}, bool wrap = false)
{
    auto *w = new QLabel;
    w->setTextFormat(Qt::PlainText);
    w->setText(value);
    w->setWordWrap(wrap);
    w->setStyleSheet(QString("background:transparent; padding:0; border:none; color:%1; font-size:%2px; ").arg(color).arg(size) + extra);
    return w;
}

FittedLabel *inputName(const QString &value)
{
    auto *w = new FittedLabel(true);
    w->setFixedWidth(leftColumn - 50);
    w->setFullText(value);
    return w;
}

QLabel *symbol(QString icon, QString color = ui::secondary, int size = 18)
{
    auto *i = label({});
    i->setFixedSize(size, size);
    i->setPixmap(ui::icon(icon, color).pixmap(QSize(size, size), i->devicePixelRatioF()));
    return i;
}

QPushButton *button(QString text, QString id, QString icon = {})
{
    auto *b = new QPushButton(text);
    b->setObjectName(id);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    b->setFixedHeight(36);
    if (!icon.isEmpty()) b->setIcon(ui::icon(icon));
    b->setIconSize(QSize(16, 16));
    return b;
}

QHBoxLayout *strip(QVBoxLayout *list, int h, QString color = ui::surface)
{
    auto *box = new QFrame;
    box->setFixedHeight(h);
    box->setStyleSheet("QFrame#strip { border:0; border-radius:0; background:" + color + "; }");
    box->setObjectName("strip");
    auto *line = new QHBoxLayout(box);
    line->setSpacing(0);
    line->setContentsMargins(0, 0, 0, 0);
    list->addWidget(box);
    return line;
}

QWidget *column(QHBoxLayout *line, int w)
{
    auto *block = new QWidget;
    block->setFixedWidth(w);
    line->addWidget(block);
    return block;
}

QVBoxLayout *stack(QWidget *box, bool right = false)
{
    auto *v = new QVBoxLayout(box);
    v->setAlignment(Qt::AlignVCenter);
    v->setContentsMargins(12, 0, 12, 0);
    v->setSpacing(2);
    if (right) v->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
    return v;
}

QString compact(const QString &s)
{
    QFont font("IBM Plex Sans");
    font.setPixelSize(14);
    return QFontMetrics(font).elidedText(s.simplified(), Qt::ElideMiddle, 440);
}

QString inputsKey(const QList<Input> &sources)
{
    QString key = QString::number(sources.size());
    for (const auto &s : sources) key += '|' + s.name + QString::number(s.muted) + QString::number(s.monitorOnly);
    return key;
}

QString inputIcon(const QString &name, bool muted)
{
    const bool mic = name.contains("mic", Qt::CaseInsensitive);
    if (mic) return muted ? "mic-off" : "mic";
    return muted ? "volume-x" : "volume-2";
}
} // namespace

Panel::Panel(QWidget *parent) : QDialog(parent)
{
    ui::fonts();
    setObjectName("takecheckPanel");
    setAcceptDrops(true);
    setWindowTitle("TakeCheck");
    setWindowIcon(ui::icon("audio-lines", ui::audio));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setStyleSheet(R"(
        QDialog#takecheckPanel { background:#1d1f26; }
        QWidget { font-family:"IBM Plex Sans","Segoe UI"; font-size:14px; color:#edf0f6; }
        QScrollArea, QWidget#content, QWidget#qt_scrollarea_viewport { border:0; background:#1d1f26; }
        QFrame#header { border:0; border-bottom:1px solid #3c404d; background:#272a33; }
        QFrame#footer { border:0; border-top:1px solid #3c404d; background:#272a33; }
        QPushButton { background:#3c404d; color:#edf0f6; font-weight:500; padding:0 12px;
                      border:1px solid transparent; border-radius:6px; }
        QPushButton:hover { background:#4e5566; }
        QPushButton:pressed { background:#323540; }
        QPushButton:disabled { background:#323540; color:#a0a9be; }
        QPushButton#run { background:#284cb8; color:white; padding:0 16px; }
        QPushButton#run:hover { background:#385ecb; }
        QPushButton#run:pressed { background:#213e97; }
        QPushButton#run:disabled { background:#323540; color:#a0a9be; }
        QPushButton[flat="true"] { background:transparent; padding:0 8px; color:#d5d9e3; font-size:13px; }
        QPushButton[flat="true"]:hover { background:#3c404d; }
        QPushButton:focus, QPushButton#run:focus { border:1px solid #9bb9ff; }
        QProgressBar { background:#323540; border:0; }
        QProgressBar::chunk { background:#718cdc; }
        QScrollBar:vertical { width:8px; background:transparent; margin:0; }
        QScrollBar::handle:vertical { background:#565e70; border-radius:4px; min-height:28px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }
    )");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QFrame;
    header->setObjectName("header");
    header->setFixedHeight(49);
    auto *tools = new QHBoxLayout(header);
    tools->setContentsMargins(20, 8, 12, 8);
    tools->setSpacing(8);
    tools->addWidget(symbol("audio-lines", ui::paper, 24));
    tools->addWidget(label("TakeCheck", ui::paper, 18, "font-weight:600;"));
    tools->addSpacing(4);
    context = new FittedLabel(false);
    tools->addWidget(context, 1);
    browse = button("Check file…", "browse", "file-audio");
    browse->setToolTip("Open a recording to inspect its first 15 seconds");
    folder = button("Show folder", "folder", "folder-open");
    copy = button("Copy report", "copy", "copy");
    copy->setToolTip("Copy results without source names or file paths");
    for (auto *b : {browse, folder, copy}) {
        b->setFlat(true);
        b->setFixedHeight(32);
        tools->addWidget(b);
    }
    layout->addWidget(header);

    auto *summary = new QHBoxLayout;
    summary->setContentsMargins(20, 16, 20, 16);
    summary->setSpacing(20);
    auto *title = new QVBoxLayout;
    title->setSpacing(4);
    headline = label("", ui::paper, 23, "font-weight:500;");
    headline->setWordWrap(true);
    headline->setObjectName("headline");
    subtitle = label("", ui::secondary, 14);
    subtitle->setWordWrap(true);
    title->addWidget(headline);
    title->addWidget(subtitle);
    summary->addLayout(title, 1);
    clock = label("", ui::paper, 30, mono);
    clock->setObjectName("timecode");
    clock->setAccessibleName("Time in minutes, seconds and tenths");
    summary->addWidget(clock);
    layout->addLayout(summary);

    bar = new QProgressBar;
    bar->setTextVisible(false);
    bar->setFixedHeight(3);
    bar->setRange(0, 0);
    layout->addWidget(bar);
    scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget;
    content->setObjectName("content");
    list = new QVBoxLayout(content);
    list->setContentsMargins(20, 0, 20, 16);
    list->setSpacing(2);
    list->setAlignment(Qt::AlignTop);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);

    auto *foot = new QFrame;
    foot->setObjectName("footer");
    auto *actionsBar = new QHBoxLayout(foot);
    actionsBar->setContentsMargins(20, 12, 20, 12);
    actionsBar->setSpacing(12);
    note = label("", ui::secondary, 13);
    note->setWordWrap(true);
    actionsBar->addWidget(note, 1);
    primary = button("Run 10-second test", "run");
    primary->setMinimumWidth(148);
    back = button("Live inputs", "monitor", "audio-lines");
    actionsBar->addWidget(back);
    actionsBar->addWidget(primary);
    layout->addWidget(foot);
    connect(primary, &QPushButton::clicked, this, [this] {
        if (activePreview) listen({}, 0, 0);
        if (running) cancel();
        else start();
    });
    connect(back, &QPushButton::clicked, this, [this] {
        if (activePreview) listen({}, 0, 0);
        ready();
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        if (activePreview) listen({}, 0, 0);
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
        copy->setIcon(ui::icon("check"));
        QTimer::singleShot(1500, this, [this] { copy->setText("Copy report"); copy->setIcon(ui::icon("copy")); });
    });
    playback.setInterval(32);
    connect(&playback, &QTimer::timeout, this, [this] {
        setTime(std::min(length, (offsetMs + double(since.elapsed())) / 1000), true);
    });
    setMinimumSize(608, 292);
    resize(std::min(816, parent->screen()->availableGeometry().width() - 48), 400);
    ready();
}

void Panel::banner(QString title, QString sub, QString color)
{
    headline->setText(title);
    subtitle->setText(sub);
    headline->setStyleSheet("background:transparent; padding:0; border:0; font-size:23px; font-weight:500; color:" +
                            (color.isEmpty() ? QString(ui::paper) : color) + ";");
}

void Panel::clear()
{
    timeline.clear();
    lanes.clear();
    configuration.clear();
    while (auto *child = list->takeAt(0)) {
        delete child->widget();
        delete child;
    }
    scroll->verticalScrollBar()->setValue(0);
}

void Panel::actions(bool pending, bool canCancel)
{
    running = pending;
    const bool hasFile = !pending && !location.isEmpty();
    primary->setEnabled(!pending || canCancel);
    primary->setText(pending ? (canCancel ? "Cancel" : "Please wait…") : hasFile ? "Run new test" : "Run 10-second test");
    primary->setIcon(ui::icon(pending ? "square" : hasFile ? "rotate-ccw" : "circle", "#ffffff"));
    browse->setVisible(!pending);
    back->setVisible(!pending && !standby);
    folder->setVisible(hasFile);
    copy->setVisible(hasFile);
    bar->setVisible(pending);
}

void Panel::fitContent()
{
    // Measure wrapped rows after Qt has applied the OBS theme and font metrics.
    QTimer::singleShot(0, this, [this] {
        if (lastFit && height() != lastFit) preferredHeight = height();
        layout()->activate();
        auto bounds = screen()->availableGeometry();
        int contentHeight = list->hasHeightForWidth() ? list->totalHeightForWidth(scroll->width()) : list->sizeHint().height();
        int requested = std::max(preferredHeight, height() - scroll->height() + contentHeight + 4);
        int target = std::clamp(requested, minimumHeight(), std::max(minimumHeight(), bounds.height() - 64));
        if (height() != target) resize(width(), target);
        lastFit = height();
        if (frameGeometry().bottom() > bounds.bottom())
            move(x(), std::max(bounds.top(), bounds.bottom() - frameGeometry().height() - 8));
    });
}

void Panel::setHint(QString text)
{
    hint = text;
    note->setText(text);
}

void Panel::setTime(double t, bool cursor)
{
    clock->setText(ui::timecode(t));
    for (auto *plot : timeline) plot->setCursorTime(cursor ? t : -1);
}

void Panel::row(QString title, QString detail, QString tag, QString color, QString icon)
{
    auto *box = new QFrame;
    box->setObjectName("entry");
    box->setStyleSheet("QFrame#entry{background:#272a33; border:0; border-radius:0;}");
    auto *line = new QHBoxLayout(box);
    line->setContentsMargins(12, 10, 12, 10);
    line->setSpacing(8);
    if (!icon.isEmpty()) line->addWidget(symbol(icon));
    line->addWidget(inputName(title));
    auto *desc = label(detail, ui::secondary, 13);
    desc->setWordWrap(true);
    line->addWidget(desc, 1);
    line->addWidget(label(tag, color, 13, medium));
    list->addWidget(box);
}

void Panel::ruler(QString name, double duration, bool meter)
{
    auto *line = strip(list, 32, ui::ground);
    auto *lab = label(name, ui::secondary, 13, medium);
    lab->setFixedWidth(leftColumn);
    line->addWidget(lab);
    auto *scale = new Scope(meter ? Scope::Scale : Scope::Ruler, duration);
    line->addWidget(scale, 1);
    if (!meter) timeline << scale;
    auto *end = label(meter ? "Level / dBFS" : "Peak / dBFS", ui::muted, 12);
    end->setFixedWidth(rightColumn);
    end->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    line->addWidget(end);
}

void Panel::track(const Row &r, double duration, const Report &report)
{
    bool video = r.title == "Video";
    auto *line = strip(list, 60);
    auto *head = new QHBoxLayout(column(line, leftColumn));
    head->setContentsMargins(12, 0, 8, 0);
    head->setSpacing(8);
    auto *plot = new Scope(video ? Scope::Filmstrip : Scope::Waveform, duration);
    timeline << plot;
    if (video) {
        head->addWidget(symbol("video"));
        plot->setFrames(report);
        plot->setAccessibleName("Video samples");
    } else {
        auto *listenButton = button({}, "play" + QString::number(r.preview), "play");
        listenButton->setFixedSize(32, 32);
        listenButton->setStyleSheet("padding:0;");
        listenButton->setAccessibleName("Listen to " + r.title);
        listenButton->setProperty("playLabel", listenButton->accessibleName());
        listenButton->setToolTip("Listen to " + r.title + " on your Windows audio output");
        head->addWidget(listenButton);
        const auto startFrom = [this, listenButton, n = r.preview, name = r.title](int ms, bool restart) {
            play(listenButton, n, ms, name, restart);
        };
        connect(listenButton, &QPushButton::clicked, this, [startFrom] { startFrom(0, false); });
        plot->seek = [startFrom](int ms) { startFrom(ms, true); };
        plot->setObjectName("wave" + QString::number(r.preview));
        plot->setWaveform(r);
        plot->setAccessibleName(r.title + " waveform");
    }
    auto *titles = new QVBoxLayout;
    titles->setAlignment(Qt::AlignVCenter);
    titles->setSpacing(2);
    titles->addWidget(label(r.title, ui::paper, 14, medium));
    titles->addWidget(label(r.format, ui::muted, 12));
    head->addLayout(titles, 1);
    line->addWidget(plot, 1);
    auto *meta = stack(column(line, rightColumn), true);
    auto *status = label(r.badge, ui::color(r.level), 14, medium);
    meta->addWidget(status, 0, Qt::AlignRight);
    QString value = video ? r.detail.section("  ·  ", 1, 2).replace("  ·  ", " ") : ui::level(r.peak);
    if (!value.isEmpty()) meta->addWidget(label(value, ui::secondary, 12, mono), 0, Qt::AlignRight);
    plot->setToolTip(Qt::convertFromPlainText(r.detail));
    if (r.level != Level::Good && !r.detail.isEmpty())
        list->addWidget(label(r.detail, ui::secondary, 13, "padding:4px 12px 8px 12px; background:#272a33;", true));
}

void Panel::liveRows(const QList<Input> &inputs, bool meter, const QString &format)
{
    const auto key = inputsKey(inputs) + "|" + format;
    if (configuration == key) return;
    clear();
    configuration = key;
    ruler(meter ? "Live inputs" : "Input history", 10, meter);
    for (const auto &input : inputs) {
        auto *line = strip(list, meter ? 44 : 60);
        auto *left = new QHBoxLayout(column(line, leftColumn));
        left->setContentsMargins(12, 0, 12, 0);
        left->setSpacing(8);
        left->addWidget(symbol(inputIcon(input.name, input.muted)));
        left->addWidget(inputName(input.name));
        auto *plot = new Scope(meter ? Scope::Meter : Scope::Waveform, 10);
        plot->setAccessibleName(input.name + " level");
        line->addWidget(plot, 1);
        auto *right = stack(column(line, rightColumn), true);
        auto *badge = label("", input.muted || input.monitorOnly ? ui::warning : ui::secondary, 13, medium);
        auto *value = label("", ui::paper, 13, mono);
        right->addWidget(badge, 0, Qt::AlignRight);
        right->addWidget(value, 0, Qt::AlignRight);
        lanes << LiveLane{plot, value, badge};
    }
    if (inputs.isEmpty()) row("No audio inputs", "Enable an audio source in the current scene to see its level.", "", ui::warning, "volume-x");
    if (meter) {
        list->addSpacing(12);
        row("Recording", format, "10 s", ui::secondary, "video");
    }
    fitContent();
}

void Panel::ready()
{
    location.clear();
    results.clear();
    standby = true;
    clear();
    actions(false);
    context->setFullText("OBS Studio");
    context->setToolTip({});
    banner("Recording test", "Keep the scene moving and make sound on each input during the test.");
    setTime(10, false);
    setHint("OBS saves the clip in your recording folder. You can also drop a file here.");
    primary->setFocus(Qt::OtherFocusReason);
}

void Panel::monitor(const QList<Input> &inputs, const QString &scene, const QString &format)
{
    if (!standby) return;
    context->setFullText(scene);
    liveRows(inputs, true, format);
    for (int i = 0; i < inputs.size(); ++i) {
        auto &lane = lanes[i];
        const auto &v = inputs[i];
        const double current = v.muted ? -120 : v.recent;
        const auto displayed = lane.graph->setLevel(current);
        lane.state->setText(v.muted ? "Muted" : v.monitorOnly ? "Monitor only" : "");
        lane.state->setVisible(v.muted || v.monitorOnly);
        lane.value->setVisible(!v.muted && !v.monitorOnly);
        lane.value->setText(ui::level(displayed));
    }
}

void Panel::busy(QString title, QString detail, bool canCancel)
{
    if (!standby && !running) {
        context->setFullText("OBS Studio");
        context->setToolTip({});
    }
    location.clear();
    results.clear();
    standby = false;
    const bool preserveHistory = !lanes.isEmpty() && running;
    if (!preserveHistory) clear();
    actions(true, canCancel);
    banner(title, detail);
    if (!preserveHistory) setTime(0, false);
    setHint("TakeCheck reads the clip locally and leaves the original file in place.");
}

void Panel::progress(int ms, const QList<Input> &inputs)
{
    if (ms == 0) {
        bar->hide();
        banner("Recording test in progress", "Speak into your mic and play the audio you want to check.");
        setHint("Stops after 10 seconds. Cancel ends the test early and keeps the partial clip.");
    }
    liveRows(inputs, false);
    double time = ms / 1000.0;
    setTime(time, true);
    for (int i = 0; i < inputs.size(); ++i) {
        auto &lane = lanes[i];
        const auto &v = inputs[i];
        lane.graph->sample(time, v.muted ? -120 : v.recent);
        lane.state->setText(v.muted ? "Muted" : v.monitorOnly ? "Monitor only" : v.peak < -60 ? "No signal" : "Peak");
        lane.value->setText(v.muted ? "" : ui::level(v.peak));
    }
}

void Panel::problem(QString message)
{
    location.clear();
    results.clear();
    standby = false;
    actions(false);
    context->setFullText("OBS Studio");
    context->setToolTip({});
    banner("Check incomplete", "TakeCheck could not verify this recording.", ui::warning);
    clear();
    clock->clear();
    row("Next step", message, {}, ui::warning, "circle-alert");
    setHint("You can still inspect a finished recording with Check file.");
    fitContent();
}

void Panel::showReport(Report report, QString file)
{
    location = file;
    results = report.text();
    standby = false;
    actions(false);
    clear();
    context->setFullText(QFileInfo(file).fileName());
    context->setToolTip(Qt::convertFromPlainText(file));
    QString title = report.title;
    QString advice = report.summary;
    for (auto &r : report.rows) {
        if (r.level == Level::Good || r.level != report.level) continue;
        if (r.badge == "Silent") {
            title = r.title + " is silent";
            advice = r.detail;
            for (const auto &input : std::as_const(report.rows)) {
                if (input.group == Group::Inputs && input.badge == "Muted" && input.mapped.contains(r.mapped.first())) {
                    advice = "Unmute " + compact(input.title) + " in the Audio Mixer, then run another test.";
                    break;
                }
            }
            r.detail.clear();
        } else if (r.badge == "Black screen") {
            title = "The video is black";
            advice = r.detail;
            r.detail.clear();
        } else if (r.group == Group::Inputs && r.badge == "Muted") {
            title = compact(r.title) + " is muted";
            advice = "Unmute it in the Audio Mixer if you want to record it.";
        } else if (r.group == Group::Inputs && r.badge == "Not routed") {
            title = compact(r.title) + " isn't routed to a recorded track";
            advice = "Assign this input to a saved track in Advanced Audio Properties.";
        } else if (r.badge == "Missing") {
            title = r.title + " is missing";
            advice = r.detail;
        }
        break;
    }
    banner(title, advice, report.level == Level::Good ? QString{} : ui::color(report.level));
    length = report.duration;
    setTime(length, false);
    ruler("Saved recording", length, false);
    bool inputs = false;
    for (const auto &r : report.rows) {
        if (r.group == Group::Recording && (r.preview || (r.title == "Video" && !report.frames.isEmpty()))) {
            track(r, length, report);
        } else {
            if (r.group == Group::Inputs && !inputs) {
                list->addWidget(label("OBS inputs", ui::secondary, 13, medium + " padding:12px 0 4px;"));
                inputs = true;
            }
            if (r.group == Group::Storage) {
                list->addSpacing(12);
            }
            QString icon = r.group == Group::Inputs ? inputIcon(r.title, r.badge == "Muted") :
                           r.group == Group::Storage ? "hard-drive" : "triangle-alert";
            row(r.title, r.badge == "Muted" && !r.mapped.isEmpty() ? r.detail.section("  ·  ", 0, 0) : r.detail,
                r.badge, ui::color(r.level), icon);
        }
    }
    bool shared = false;
    QList<int> assigned;
    for (const auto &r : std::as_const(report.rows)) {
        if (r.group != Group::Inputs) continue;
        for (auto id : r.mapped) {
            if (assigned.contains(id)) shared = true;
            assigned << id;
        }
    }
    setHint(timeline.size() < 2 ? "Check another file or run a new test." :
            shared ? "Click a waveform to listen. Shared tracks can mix several inputs." : listenHint);
    fitContent();
}

void Panel::play(QPushButton *b, int trackIndex, int offset, QString name, bool restart)
{
    bool same = activePreview == b;
    if (activePreview) listen({}, 0, 0);
    if (same && !restart) return;
    activePreview = b;
    offsetMs = offset;
    b->setIcon(ui::icon("square", ui::paper));
    b->setAccessibleName("Stop playback");
    b->setToolTip("Stop playback");
    note->setText("Listening to " + name + " on the default Windows output at reduced volume");
    listen(location, trackIndex, offsetMs);
}

void Panel::playbackStarted()
{
    if (!activePreview) return;
    since.start();
    playback.start();
}

void Panel::playbackEnded(QString message)
{
    playback.stop();
    if (!activePreview) return;
    activePreview->setIcon(ui::icon("play"));
    activePreview->setAccessibleName(activePreview->property("playLabel").toString());
    activePreview->setToolTip(activePreview->accessibleName());
    activePreview.clear();
    setTime(length, false);
    note->setText(message.isEmpty() ? hint : message);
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
    if (activePreview) listen({}, 0, 0);
    inspect(files.front().toLocalFile());
    event->acceptProposedAction();
}

void Panel::reject()
{
    if (activePreview) listen({}, 0, 0);
    if (running) {
        if (primary->isEnabled()) cancel();
        return;
    }
    QDialog::reject();
}
} // namespace tc
