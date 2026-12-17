// Console layout for wfview's main control panel.
//
// Rearranges the controls built by wfmain.ui into groups around a large
// tuning knob: Levels | Receive | Bands | knob | Mode | Transmit | Receivers.
//
// Nothing here talks to the radio directly except the band buttons. Every
// other control either IS the original widget, moved into the new layout, or
// a "mirror": a button that clicks the original widget, which stays alive in a
// hidden holder. Because the originals keep running, wfview's own logic for
// enabling, hiding and updating them keeps working, and the mirrors simply
// follow their state on a short timer.

#include "wfmain.h"
#include "ui_wfmain.h"
#include "receiverwidget.h"
#include "freqctrl.h"

#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QSlider>

#include <algorithm>
#include <memory>

namespace {

QGroupBox* makeGroup(const QString& title)
{
    auto* g = new QGroupBox(title);
    g->setProperty("consoleGroup", true);
    return g;
}

// Remove a widget from whichever layout currently holds it.
void takeWidget(QObject* root, QWidget* w)
{
    const auto layouts = root->findChildren<QLayout*>();
    for (QLayout* l : layouts) {
        if (l->indexOf(w) >= 0) {
            l->removeWidget(w);
            return;
        }
    }
}

// Move every widget found anywhere inside a layout to a new parent.
void rehomeWidgets(QLayout* layout, QWidget* newParent)
{
    for (int i = 0; i < layout->count(); i++) {
        QLayoutItem* item = layout->itemAt(i);
        if (item->widget()) {
            item->widget()->setParent(newParent);
        } else if (item->layout()) {
            rehomeWidgets(item->layout(), newParent);
        }
    }
}

QStringList itemTexts(QComboBox* c)
{
    QStringList t;
    if (c)
        for (int i = 0; i < c->count(); i++)
            t << c->itemText(i);
    return t;
}

// Shorter button labels for the radio's own item names.
QString choiceLabel(const QString& t)
{
    bool num = false;
    if (t.startsWith("Filter ")) {
        const QString rest = t.mid(7);
        rest.toInt(&num);
        if (num) return "FIL" + rest;
    }
    if (t.startsWith("Data ")) {
        const QString rest = t.mid(5);
        rest.toInt(&num);
        return num ? "D" + rest : "Data " + rest.toLower();
    }
    return t;
}

// Show modes in the radio's front-panel order; anything unknown goes last.
int choiceRank(const QString& t)
{
    static const QStringList order = {"LSB", "USB", "CW", "CW-R", "RTTY", "RTTY-R",
                                      "PSK", "PSK-R", "AM", "FM"};
    const int i = order.indexOf(t);
    return i < 0 ? 1000 : i;
}

struct BandDef { availableBands band; const char* label; };

const BandDef kBands[] = {
    {band160m, "160 m"}, {band80m, "80 m"}, {band60m, "60 m"}, {band40m, "40 m"},
    {band30m,  "30 m"},  {band20m, "20 m"}, {band17m, "17 m"}, {band15m, "15 m"},
    {band12m,  "12 m"},  {band10m, "10 m"}, {band6m,  "6 m"},  {bandGen, "GEN"},
};

// A band can have several entries in a rig file, one per ITU region, with
// different edges (80 m ends at 3.8 MHz in Region 1, 4.0 MHz in Region 2).
// Prefer the entry for the user's region; fall back to any.
const bandType* findBandDef(rigCapabilities* caps, const QString& region, int band)
{
    if (caps == Q_NULLPTR) return Q_NULLPTR;
    const bandType* any = Q_NULLPTR;
    for (auto& b : caps->bands) {
        if (b.band != band) continue;
        if (b.region == region || b.region.isEmpty()) return &b;
        if (any == Q_NULLPTR) any = &b;
    }
    return any;
}

// True if hz falls inside the band in ANY region, so the buttons work no
// matter which region is set in wfview's settings.
bool inBandAnyRegion(rigCapabilities* caps, int band, quint64 hz)
{
    if (caps == Q_NULLPTR || hz == 0) return false;
    for (auto& b : caps->bands)
        if (b.band == band && hz >= b.lowFreq && hz <= b.highFreq)
            return true;
    return false;
}

// A row that splits at the horizontal centre of an anchor widget (the tuning
// knob): one widget sits just left of that line, the other just right of it.
class CenterSplitRow : public QWidget
{
public:
    explicit CenterSplitRow(QWidget* anchor) : m_anchor(anchor)
    {
        anchor->installEventFilter(this);
    }
    void setSides(QWidget* left, QWidget* right)
    {
        m_left = left;
        m_right = right;
        left->setParent(this);
        right->setParent(this);
    }
    void place()
    {
        if (!m_anchor || !m_left || !m_right || !window()) return;
        const QSize ls = m_left->sizeHint().expandedTo(m_left->minimumSize()).boundedTo(m_left->maximumSize());
        const QSize rs = m_right->sizeHint().expandedTo(m_right->minimumSize()).boundedTo(m_right->maximumSize());
        const int h = qMax(ls.height(), rs.height());
        if (minimumHeight() != h) setFixedHeight(h);
        const int cx = m_anchor->mapTo(window(), QPoint(m_anchor->width() / 2, 0)).x()
                     - mapTo(window(), QPoint(0, 0)).x();
        const int gap = 10;
        m_left->setGeometry(cx - gap - ls.width(), (h - ls.height()) / 2, ls.width(), ls.height());
        m_right->setGeometry(cx + gap, (h - rs.height()) / 2, rs.width(), rs.height());
    }
protected:
    void resizeEvent(QResizeEvent* e) override { QWidget::resizeEvent(e); place(); }
    void showEvent(QShowEvent* e) override { QWidget::showEvent(e); place(); }
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (o == m_anchor && (e->type() == QEvent::Move || e->type() == QEvent::Resize))
            place();
        return false;
    }
private:
    QPointer<QWidget> m_anchor, m_left, m_right;
};

} // namespace

// ---------------------------------------------------------------------------
// Mirrors
// ---------------------------------------------------------------------------

QPushButton* wfmain::consoleMirrorButton(QAbstractButton* src, const QString& label)
{
    auto* b = new QPushButton(label);
    b->setCheckable(src->isCheckable());
    b->setToolTip(src->toolTip());
    QPointer<QAbstractButton> s(src);
    QPointer<QPushButton> me(b);

    connect(b, &QPushButton::clicked, this, [s, me]() {
        if (s) s->click();
        if (me && s && me->isCheckable()) me->setChecked(s->isChecked());
    });

    consoleSyncers << [this, s, me]() {
        if (!s || !me) return;
        me->setVisible(s->isVisibleTo(consoleHolder));
        me->setEnabled(s->isEnabled());
        if (me->isCheckable() != s->isCheckable()) me->setCheckable(s->isCheckable());
        if (me->isCheckable() && me->isChecked() != s->isChecked()) me->setChecked(s->isChecked());
    };
    return b;
}

// A row/grid of buttons, one per entry of a combo box. Rebuilds itself when
// the combo's entries change (they are filled in once a radio connects).
QWidget* wfmain::consoleMirrorChoices(std::function<QComboBox*()> source, int columns, bool emitActivated, QWidget* trailing)
{
    auto* w = new QWidget();
    auto* grid = new QGridLayout(w);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);

    struct State {
        QPointer<QComboBox> combo;
        QStringList items;
        QList<QPushButton*> buttons;
        QList<int> index;
    };
    auto st = std::make_shared<State>();
    QPointer<QWidget> me(w);
    QPointer<QWidget> tail(trailing);
    if (trailing) grid->addWidget(trailing, 0, 0);

    consoleSyncers << [this, source, columns, emitActivated, st, me, grid, tail]() {
        if (!me) return;
        QComboBox* c = source();
        const QStringList items = itemTexts(c);

        if (c != st->combo || items != st->items) {
            qDeleteAll(st->buttons);
            st->buttons.clear();
            st->index.clear();
            st->combo = c;
            st->items = items;
            QList<int> order;
            for (int i = 0; i < items.size(); i++) order << i;
            std::stable_sort(order.begin(), order.end(), [&items](int a, int b) {
                return choiceRank(items[a]) < choiceRank(items[b]);
            });
            int slot = 0;
            for (int i : order) {
                auto* b = new QPushButton(choiceLabel(items[i]));
                b->setCheckable(true);
                b->setProperty("consoleChoice", true);
                b->setToolTip(items[i]);
                connect(b, &QPushButton::clicked, this, [st, i, emitActivated]() {
                    if (!st->combo) return;
                    st->combo->setCurrentIndex(i);
                    if (emitActivated) emit st->combo->activated(i);
                });
                grid->addWidget(b, slot / columns, slot % columns);
                st->buttons << b;
                st->index << i;
                slot++;
            }
            // An extra button (e.g. Data) takes the next free cell.
            if (tail) grid->addWidget(tail, slot / columns, slot % columns);
        }

        const bool show = c && !c->isHidden() && c->count() > 1;
        me->setVisible(show);
        if (!c) return;
        for (int i = 0; i < st->buttons.size(); i++) {
            st->buttons[i]->setEnabled(c->isEnabled());
            st->buttons[i]->setChecked(st->index[i] == c->currentIndex());
        }
    };
    return w;
}

QComboBox* wfmain::consoleMirrorDropdown(QComboBox* src)
{
    auto* d = new QComboBox();
    d->setToolTip(src->toolTip());
    QPointer<QComboBox> s(src);
    QPointer<QComboBox> me(d);

    connect(d, QOverload<int>::of(&QComboBox::activated), this, [s](int i) {
        if (!s) return;
        s->setCurrentIndex(i);
        emit s->activated(i);
    });

    consoleSyncers << [this, s, me]() {
        if (!s || !me) return;
        const QStringList items = itemTexts(s);
        if (items != itemTexts(me)) {
            me->blockSignals(true);
            me->clear();
            me->addItems(items);
            me->blockSignals(false);
        }
        if (me->currentIndex() != s->currentIndex()) {
            me->blockSignals(true);
            me->setCurrentIndex(s->currentIndex());
            me->blockSignals(false);
        }
        me->setEnabled(s->isEnabled());
        me->setVisible(s->isVisibleTo(consoleHolder));
    };
    return d;
}

// ---------------------------------------------------------------------------
// Band buttons: like the radio's band keys, a press recalls the band's most
// recent band-stack register; pressing the same band again steps 1 -> 2 -> 3.
// ---------------------------------------------------------------------------

void wfmain::consoleBandPressed(int band)
{
    if (rigCaps == Q_NULLPTR)
        return;

    const bandType* def = findBandDef(rigCaps, prefs.region, band);
    if (def == Q_NULLPTR)
        return;

    // Only cycle if we are still on the band we last recalled.
    quint64 hz = 0;
    if (!receivers.isEmpty() && currentReceiver < receivers.size())
        hz = receivers[currentReceiver]->getFrequency().Hz;
    const bool stillOnBand = inBandAnyRegion(rigCaps, band, hz);
    // Like the radio's band key: from another band, recall register 1 (the
    // band's latest settings). On the band already, step to the next one.
    int reg = 1;
    if (stillOnBand)
        reg = (band == consoleLastBand) ? (consoleLastReg % 3) + 1 : 2;

    if (def->bsr != 0) {
        queue->add(priorityImmediate, queueItem(funcBandStackReg,
            QVariant::fromValue<bandStackType>(bandStackType(def->bsr, reg)), false, uchar(0)));
    } else {
        // Bands without a stacking register (60 m on some rigs): go to mid-band.
        freqt f;
        f.Hz = (def->lowFreq + def->highFreq) / 2;
        f.MHzDouble = f.Hz / 1000000.0;
        f.VFO = activeVFO;
        vfoCommandType t = queue->getVfoCommand(vfoA, false, true);
        queue->add(priorityImmediate, queueItem(t.freqFunc, QVariant::fromValue<freqt>(f), false, t.receiver));
    }

    consoleLastBand = band;
    consoleLastReg = (def->bsr != 0) ? reg : 1;
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

void wfmain::setupConsoleLayout()
{
    // Originals that are replaced by mirrors live here, hidden but working.
    consoleHolder = new QWidget(this);
    consoleHolder->setObjectName("consoleHolder");
    consoleHolder->hide();

    auto park = [this](QWidget* w) {
        takeWidget(this, w);
        const bool wasHidden = w->isHidden();
        w->setParent(consoleHolder);
        w->setVisible(!wasHidden);
    };

    auto* panel = new QWidget();
    panel->setObjectName("consolePanel");
    auto* outer = new QVBoxLayout(panel);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(4);
    auto* row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);
    row->addStretch(1);

    // Above the knob: meters just left of centre, frequency just right of it.
    auto* splitRow = new CenterSplitRow(ui->freqDial);
    auto* meterSide = new QWidget();
    meterSide->setObjectName("consoleMeters");
    auto* meterBox = new QVBoxLayout(meterSide);
    meterBox->setContentsMargins(0, 0, 0, 0);
    meterBox->setSpacing(2);
    for (QWidget* m : {static_cast<QWidget*>(ui->meterSPoWidget),
                       static_cast<QWidget*>(ui->meter2Widget),
                       static_cast<QWidget*>(ui->meter3Widget)}) {
        takeWidget(this, m);
        m->setMinimumSize(420, 34);
        m->setMaximumSize(420, 34);
        meterBox->addWidget(m);
    }
    auto* freqSide = new QWidget();
    freqSide->setObjectName("consoleFrequency");
    auto* freqBox = new QHBoxLayout(freqSide);
    freqBox->setContentsMargins(0, 0, 0, 0);
    freqBox->setSpacing(12);
    splitRow->setSides(meterSide, freqSide);
    outer->addWidget(splitRow);
    outer->addLayout(row);
    consoleSyncers << [splitRow]() { splitRow->place(); };

    // Every group is at most four rows of buttons tall, so the whole panel
    // stays short and the scope gets the height.

    // --- Levels -------------------------------------------------------------
    auto* levels = makeGroup(tr("Levels"));
    auto* levelsBox = new QVBoxLayout(levels);
    ui->controlsLayout->removeItem(ui->levelsHorizontalLayout);
    ui->levelsHorizontalLayout->setParent(Q_NULLPTR);
    levelsBox->addLayout(ui->levelsHorizontalLayout);
    for (QSlider* sl : levels->findChildren<QSlider*>()) {
        sl->setMinimumHeight(100);
        sl->setMaximumHeight(116);
    }
    row->addWidget(levels);

    // --- Receive ------------------------------------------------------------
    auto* receive = makeGroup(tr("Receive"));
    auto* recvBox = new QVBoxLayout(receive);
    auto* recvGrid = new QGridLayout();
    recvGrid->setSpacing(6);
    recvGrid->addWidget(consoleMirrorButton(ui->nbEnableChk, tr("NB")), 0, 0);
    recvGrid->addWidget(consoleMirrorButton(ui->nrEnableChk, tr("NR")), 0, 1);
    recvGrid->addWidget(consoleMirrorButton(ui->ipPlusEnableChk, tr("IP+")), 0, 2);
    recvGrid->addWidget(consoleMirrorButton(ui->digiselEnableChk, tr("DIGI-SEL")), 1, 0, 1, 2);
    recvGrid->addWidget(consoleMirrorButton(ui->rxAntennaCheck, tr("RX ANT")), 1, 2);
    recvBox->addLayout(recvGrid);
    QPointer<QComboBox> preamp(ui->preampSelCombo);
    auto* preampChoices = consoleMirrorChoices([preamp]() { return preamp.data(); }, 3, true);
    preampChoices->setToolTip(tr("Preamp"));
    recvBox->addWidget(preampChoices);
    auto* attAntRow = new QHBoxLayout();
    attAntRow->setSpacing(6);
    auto* attMirror = consoleMirrorDropdown(ui->attSelCombo);
    attMirror->setToolTip(tr("Attenuator"));
    auto* antMirror = consoleMirrorDropdown(ui->antennaSelCombo);
    antMirror->setToolTip(tr("Antenna"));
    attAntRow->addWidget(attMirror, 1);
    attAntRow->addWidget(antMirror, 1);
    recvBox->addLayout(attAntRow);
    recvBox->addStretch(1);
    row->addWidget(receive);

    // --- Bands --------------------------------------------------------------
    auto* bands = makeGroup(tr("Bands"));
    auto* bandsBox = new QVBoxLayout(bands);
    auto* bandGrid = new QGridLayout();
    bandGrid->setSpacing(6);
    int n = 0;
    for (const BandDef& d : kBands) {
        auto* b = new QPushButton(QString::fromUtf8(d.label));
        b->setCheckable(true);
        b->setProperty("consoleBand", true);
        const int band = d.band;
        connect(b, &QPushButton::clicked, this, [this, band]() { consoleBandPressed(band); });
        consoleBandButtons.insert(band, b);
        bandGrid->addWidget(b, n / 4, n % 4);
        n++;
    }
    bandsBox->addLayout(bandGrid);
    bandsBox->addStretch(1);
    row->addWidget(bands);

    consoleSyncers << [this]() {
        quint64 hz = 0;
        if (!receivers.isEmpty() && currentReceiver < receivers.size())
            hz = receivers[currentReceiver]->getFrequency().Hz;
        const bool connected = ui->meterSPoWidget->isEnabled();
        // GEN covers the whole receiver range, so it only lights up when no
        // amateur band does.
        bool onHamBand = false;
        for (auto it = consoleBandButtons.begin(); it != consoleBandButtons.end(); ++it)
            if (it.key() != bandGen && inBandAnyRegion(rigCaps, it.key(), hz))
                onHamBand = true;
        for (auto it = consoleBandButtons.begin(); it != consoleBandButtons.end(); ++it) {
            const bandType* def = findBandDef(rigCaps, prefs.region, it.key());
            const bool inRange = inBandAnyRegion(rigCaps, it.key(), hz);
            const bool here = inRange && (it.key() != bandGen || !onHamBand);
            QPushButton* b = it.value();
            b->setEnabled(connected && def != Q_NULLPTR);
            b->setChecked(here);
        }
    };

    // --- Tuning knob ----------------------------------------------------------
    auto* tuning = new QWidget();
    tuning->setObjectName("consoleTuning");
    auto* tuneBox = new QVBoxLayout(tuning);
    tuneBox->setContentsMargins(0, 0, 0, 0);
    tuneBox->setSpacing(4);
    takeWidget(this, ui->freqDial);
    ui->freqDial->setMinimumSize(144, 144);
    ui->freqDial->setMaximumSize(144, 144);
    tuneBox->addWidget(ui->freqDial, 0, Qt::AlignHCenter);
    auto* stepRow = new QHBoxLayout();
    stepRow->setSpacing(6);
    takeWidget(this, ui->tuningStepCombo);
    ui->tuningStepCombo->setToolTip(tr("Tuning step"));
    stepRow->addWidget(ui->tuningStepCombo, 1);
    stepRow->addWidget(consoleMirrorButton(ui->tuneLockChk, tr("Lock")));
    stepRow->addWidget(consoleMirrorButton(ui->ritEnableChk, tr("RIT")));
    takeWidget(this, ui->ritTuneDial);
    stepRow->addWidget(ui->ritTuneDial);
    tuneBox->addLayout(stepRow);
    tuneBox->addStretch(1);
    row->addWidget(tuning);

    // --- Mode ---------------------------------------------------------------
    auto rx = [this]() -> receiverWidget* {
        if (receivers.isEmpty() || currentReceiver >= receivers.size()) return Q_NULLPTR;
        return receivers[currentReceiver];
    };
    auto* mode = makeGroup(tr("Mode"));
    auto* modeBox = new QVBoxLayout(mode);
    // Data is one button that steps through the radio's data settings
    // (off, D1, D2, D3), sitting with the modes it modifies.
    std::function<QComboBox*()> dataSrc = [rx]() { auto r = rx(); return r ? r->dataSelector() : Q_NULLPTR; };
    auto* dataBtn = new QPushButton(tr("DATA"));
    dataBtn->setCheckable(true);
    dataBtn->setProperty("consoleChoice", true);
    dataBtn->setToolTip(tr("Data mode: each press steps to the next setting"));
    connect(dataBtn, &QPushButton::clicked, this, [dataSrc, dataBtn]() {
        QComboBox* c = dataSrc();
        if (c && c->count() > 0)
            c->setCurrentIndex((c->currentIndex() + 1) % c->count());
        if (c) dataBtn->setChecked(c->currentIndex() > 0);
    });
    QPointer<QPushButton> dataPtr(dataBtn);
    consoleSyncers << [dataSrc, dataPtr]() {
        if (!dataPtr) return;
        QComboBox* c = dataSrc();
        const bool show = c && !c->isHidden() && c->count() > 1;
        dataPtr->setVisible(show);
        if (!show) return;
        const int i = c->currentIndex();
        const QString item = c->itemText(i);
        QString label = QStringLiteral("DATA");
        bool num = false;
        const QString last = item.section(' ', -1);
        last.toInt(&num);
        if (i > 0 && num && c->count() > 2) label += " " + last;
        if (dataPtr->text() != label) dataPtr->setText(label);
        dataPtr->setChecked(i > 0);
        dataPtr->setEnabled(c->isEnabled());
    };
    modeBox->addWidget(consoleMirrorChoices([rx]() { auto r = rx(); return r ? r->modeSelector() : Q_NULLPTR; }, 6, false, dataBtn));
    auto* filterRow = new QHBoxLayout();
    filterRow->setSpacing(12);
    filterRow->addWidget(consoleMirrorChoices([rx]() { auto r = rx(); return r ? r->filterSelector() : Q_NULLPTR; }, 3, false), 3);
    filterRow->addWidget(consoleMirrorChoices([rx]() { auto r = rx(); return r ? r->filterShapeSelector() : Q_NULLPTR; }, 3, false), 2);
    modeBox->addLayout(filterRow);
    modeBox->addStretch(1);
    row->addWidget(mode);

    // --- Transmit -------------------------------------------------------------
    auto* transmit = makeGroup(tr("Transmit"));
    auto* txGrid = new QGridLayout(transmit);
    txGrid->setSpacing(6);
    takeWidget(this, ui->transmitBtn);
    ui->transmitBtn->setMinimumHeight(0);
    txGrid->addWidget(ui->transmitBtn, 0, 0, 1, 3);
    takeWidget(this, ui->tuneNowBtn);
    txGrid->addWidget(ui->tuneNowBtn, 1, 0);
    txGrid->addWidget(consoleMirrorButton(ui->tuneEnableChk, tr("ATU")), 1, 1);
    txGrid->addWidget(consoleMirrorButton(ui->compEnableChk, tr("COMP")), 1, 2);
    txGrid->addWidget(consoleMirrorButton(ui->voxEnableChk, tr("VOX")), 2, 0);
    takeWidget(this, ui->cwButton);
    txGrid->addWidget(ui->cwButton, 2, 1);
    takeWidget(this, ui->rptSetupBtn);
    txGrid->addWidget(ui->rptSetupBtn, 2, 2);
    takeWidget(this, ui->memoriesBtn);
    txGrid->addWidget(ui->memoriesBtn, 3, 0, 1, 3);
    txGrid->setRowStretch(4, 1);
    row->addWidget(transmit);

    // --- Receivers + power ----------------------------------------------------
    auto* rxGroup = makeGroup(tr("Receivers"));
    auto* rxGrid = new QGridLayout(rxGroup);
    rxGrid->setSpacing(6);
    rxGrid->addWidget(consoleMirrorButton(ui->scopeDualBtn, tr("Dual scope")), 0, 0);
    rxGrid->addWidget(consoleMirrorButton(ui->dualWatchBtn, tr("Dual watch")), 0, 1);
    rxGrid->addWidget(consoleMirrorButton(ui->splitBtn, tr("Split")), 1, 0);
    rxGrid->addWidget(consoleMirrorButton(ui->scopeMainSubBtn, ui->scopeMainSubBtn->text()), 1, 1);
    rxGrid->addWidget(consoleMirrorButton(ui->swapMainSubBtn, ui->swapMainSubBtn->text()), 2, 0);
    rxGrid->addWidget(consoleMirrorButton(ui->mainEqualsSubBtn, ui->mainEqualsSubBtn->text()), 2, 1);
    takeWidget(this, ui->rigPowerOnBtn);
    takeWidget(this, ui->rigPowerOffBtn);
    ui->rigPowerOnBtn->setText(tr("Power on"));
    ui->rigPowerOffBtn->setText(tr("Power off"));
    rxGrid->addWidget(ui->rigPowerOnBtn, 3, 0);
    rxGrid->addWidget(ui->rigPowerOffBtn, 3, 1);
    rxGrid->setRowStretch(4, 1);
    row->addWidget(rxGroup);

    row->addStretch(1);

    // Park the originals that now have mirrors.
    for (QWidget* w : {static_cast<QWidget*>(ui->OtherControlsGrp),
                       static_cast<QWidget*>(ui->scopeSettingsGroup),
                       static_cast<QWidget*>(ui->preampAttGroup),
                       static_cast<QWidget*>(ui->antennaGroup),
                       static_cast<QWidget*>(ui->tuneEnableChk),
                       static_cast<QWidget*>(ui->tuneLockChk),
                       static_cast<QWidget*>(ui->ritEnableChk)}) {
        park(w);
    }

    // Swap the old panel layout for the new one.
    const int at = ui->verticalLayout_2->indexOf(ui->horizontalLayout_2);
    ui->verticalLayout_2->removeItem(ui->horizontalLayout_2);
    rehomeWidgets(ui->horizontalLayout_2, consoleHolder);
    delete ui->horizontalLayout_2;
    ui->horizontalLayout_2 = Q_NULLPTR;
    ui->verticalLayout_2->insertWidget(at < 0 ? 0 : at, panel);

    // --- Menu bar replaces the bottom row of buttons --------------------------
    ui->lowerButtonsFrame->hide();
    QMenuBar* bar = menuBar();
    auto addItem = [this](QMenu* menu, QPushButton* btn, const QString& text) {
        QPointer<QPushButton> b(btn);
        QAction* a = menu->addAction(text, this, [b]() { if (b) b->click(); });
        connect(menu, &QMenu::aboutToShow, a, [a, b, text]() {
            if (!b) return;
            a->setEnabled(b->isEnabled());
            // The connect button changes its own label (Connect / Disconnect).
            if (b->objectName() == QLatin1String("connectBtn")) a->setText(b->text());
        });
        return a;
    };
    QMenu* radioMenu = bar->addMenu(tr("&Radio"));
    addItem(radioMenu, ui->connectBtn, ui->connectBtn->text());
    addItem(radioMenu, ui->radioStatusBtn, tr("Radio status"));
    radioMenu->addSeparator();
    addItem(radioMenu, ui->exitBtn, tr("Exit"));
    QMenu* viewMenu = bar->addMenu(tr("&View"));
    addItem(viewMenu, ui->showBandsBtn, tr("Bands window"));
    addItem(viewMenu, ui->showFreqBtn, tr("Frequency entry"));
    addItem(viewMenu, ui->showLogBtn, tr("Log"));
    QMenu* toolsMenu = bar->addMenu(tr("&Tools"));
    addItem(toolsMenu, ui->TXaudioProcBtn, tr("TX audio processing"));
    addItem(toolsMenu, ui->RXaudioProcBtn, tr("RX audio processing"));
    addItem(toolsMenu, ui->rigCreatorBtn, tr("Rig creator"));
    QMenu* settingsMenu = bar->addMenu(tr("&Settings"));
    addItem(settingsMenu, ui->showSettingsBtn, tr("Settings..."));
    addItem(settingsMenu, ui->saveSettingsBtn, tr("Save settings"));
    QMenu* helpMenu = bar->addMenu(tr("&Help"));
    addItem(helpMenu, ui->aboutBtn, tr("About wfview"));

    // --- Scope toolbars ----------------------------------------------------------
    // Receivers (scopes) are created when a radio connects. For each one:
    // move its mode/data/filter/shape dropdowns out of the toolbar (the Mode
    // group drives them now), and give its frequency readout a larger,
    // modern face.
    struct Readout { QPointer<freqCtrl> display; QPointer<receiverWidget> owner; };
    auto readouts = std::make_shared<QList<Readout>>();
    consoleSyncers << [this, freqBox, readouts]() {
        // A readout we moved no longer belongs to its receiver, so remove it
        // ourselves when that receiver goes away (e.g. on disconnect).
        for (int i = readouts->size() - 1; i >= 0; i--) {
            const Readout& ro = readouts->at(i);
            if (!ro.owner || !receivers.contains(ro.owner.data())) {
                if (ro.display) ro.display->deleteLater();
                readouts->removeAt(i);
            }
        }
        for (receiverWidget* r : receivers) {
            if (r == Q_NULLPTR) continue;
            for (QComboBox* c : {r->modeSelector(), r->dataSelector(),
                                 r->filterSelector(), r->filterShapeSelector()}) {
                if (c == Q_NULLPTR || c->parentWidget() == consoleHolder) continue;
                takeWidget(r, c);
                const bool wasHidden = c->isHidden();
                c->setParent(consoleHolder);
                c->setVisible(!wasHidden);
            }
            const auto displays = r->findChildren<freqCtrl*>();
            for (freqCtrl* f : displays) {
                if (f->property("consoleStyled").toBool()) continue;
                f->setProperty("consoleStyled", true);
                f->setDisplayFont(QStringLiteral("IBM Plex Sans Condensed"), QFont::Medium);
                // The main readout is created at 280x30, secondary VFOs at 180x20.
                if (f->minimumWidth() >= 280) {
                    // Main receiver full size, sub receiver smaller beside
                    // it, both moved up next to the S-meter.
                    const bool first = readouts->isEmpty();
                    const QSize size = first ? QSize(420, 52) : QSize(280, 32);
                    f->setMinimumSize(size);
                    f->setMaximumSize(size);
                    takeWidget(r, f);
                    freqBox->addWidget(f, 0, Qt::AlignBottom);
                    readouts->append({QPointer<freqCtrl>(f), QPointer<receiverWidget>(r)});
                } else {
                    f->setMinimumSize(270, 32);
                    f->setMaximumSize(270, 32);
                }
            }
        }
    };

    // --- Keep mirrors in step with the originals ------------------------------
    consoleSyncTimer = new QTimer(this);
    connect(consoleSyncTimer, &QTimer::timeout, this, [this]() {
        for (auto& f : consoleSyncers) f();
    });
    consoleSyncTimer->start(150);
    for (auto& f : consoleSyncers) f();
}
