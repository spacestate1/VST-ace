// tracker -- the standalone binary: a thin shell around TrackerWidget, which
// lives in qt/trackerwidget.h so the studio window can host the same widget in
// a tab. This file is only the QMainWindow behind the widget's TrackerHost --
// a menu bar and a status line -- plus main() and, under TRACKER_UITEST, the
// scripted offscreen drive.
#include "trackerwidget.h"

#include <QApplication>
#include <QMainWindow>
#include <QMenuBar>
#include <QStatusBar>

#include <QElapsedTimer>

namespace {

// --------------------------------------------------- the standalone window --
//
// The tracker binary's shell: a menu bar and a status line behind the
// widget's TrackerHost, the window title following the song's, and closing
// the window ends the song session.

class TrackerWindow : public QMainWindow, public TrackerHost {
public:
    explicit TrackerWindow(trk_engine *e)
    {
        tracker_ = new TrackerWidget(e, this, this);
        setCentralWidget(tracker_);
        connect(tracker_, &QWidget::windowTitleChanged, this, &QWidget::setWindowTitle);
        setWindowTitle(tracker_->windowTitle());   // set before the connect above
        resize(tracker_->preferredWidth(), 760);
    }

    TrackerWidget *tracker() const { return tracker_; }

    QMenu *addMenu(const QString &title) override { return menuBar()->addMenu(title); }
    void showStatus(const QString &msg, int ms) override { statusBar()->showMessage(msg, ms); }
    void requestQuit() override { close(); }

#ifdef TRACKER_UITEST
    // A stand-in for a studio's recorder: Rec's button and dialog appear, and
    // what it was asked to do is kept for the checks. No file is written.
    bool canRecordAudio() override { return true; }
    bool startAudioRecord(const QString &p, QString *) override
    {
        recPath = p;
        recStarts++;
        recClock.start();
        return true;
    }
    QString stopAudioRecord() override
    {
        recStops++;
        recSecs = recClock.isValid() ? recClock.elapsed() / 1000.0 : -1;
        recClock.invalidate();
        return "wrote " + recPath;
    }
    double audioRecordSeconds() override { return recClock.isValid() ? recClock.elapsed() / 1000.0 : -1; }
    QString recPath;
    int recStarts = 0, recStops = 0;
    double recSecs = 0;
    QElapsedTimer recClock;
#endif

protected:
    void closeEvent(QCloseEvent *ev) override
    {
        if (tracker_->confirmClose()) ev->accept();
        else ev->ignore();
    }

private:
    TrackerWidget *tracker_;
};

#ifdef TRACKER_UITEST
// The window driven by real key events, offscreen, with a picture taken at
// each step. Run it with QT_QPA_PLATFORM=offscreen; argv: song, output dir.
// Exit status is the number of failed checks.
int g_fail = 0;

void check(bool ok, const char *what)
{
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_fail++;
}

void press(QWidget *w, int key, const QString &text = QString(), Qt::KeyboardModifiers m = Qt::NoModifier)
{
    QKeyEvent down(QEvent::KeyPress, key, m, text);
    QKeyEvent up(QEvent::KeyRelease, key, m, text);
    QApplication::sendEvent(w, &down);
    QApplication::sendEvent(w, &up);
}

void wait(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10);
}

int uitest(trk_engine *e, TrackerWindow &w, const QString &outdir)
{
    TrackerWidget *tw = w.tracker();
    PatternView *v = tw->view();
    trk_editor *ed = tw->editor();
    auto shot = [&](const char *name) {
        w.grab().save(outdir + "/" + name);
        std::printf("  picture: %s/%s\n", outdir.toLocal8Bit().constData(), name);
    };
    auto cell = [&](int p, int r, int t) {
        trk_lock(e);
        trk_cell c = trk_song_of(e)->pattern[p].cell[r][t];
        trk_unlock(e);
        return c;
    };

    wait(300);
    shot("01-loaded.png");
    {   // The set editor, as Samples > Edit Sample Set opens it.
        SetEditor se(e, "drum-singles", &w);
        se.show();
        wait(400);
        se.grab().save(outdir + "/05-editor.png");
        std::printf("  picture: %s/05-editor.png\n", outdir.toLocal8Bit().constData());
        {   // The keyboard scrolled to the empty top, and a key picked.
            auto *kb0 = se.findChild<KeyList *>();
            if (kb0) {
                kb0->scrollNear(110);
                wait(300);
                se.grab().save(outdir + "/05c-keymap-top.png");
                kb0->scrollNear(64);
                kb0->setCurrent(64, false);
                wait(300);
                se.grab().save(outdir + "/05d-keymap-picked.png");
            }
        }
        {   // Samples onto keys: a drop, a swap, and the key a drop lands on.
            auto *kb = se.findChild<KeyList *>();
            auto *tb = se.findChild<QTableWidget *>();
            check(kb && tb && tb->rowCount() >= 2, "the editor has a keyboard over its list");
            if (kb && tb && tb->rowCount() >= 2) {
                const QString a = tb->item(0, 0)->text(), b = tb->item(1, 0)->text();
                const QString n0 = tb->item(0, 1)->text();
                emit kb->dropped(0, drumkit_note_parse(b.toUtf8().constData()));
                check(tb->item(0, 0)->text() == b && tb->item(1, 0)->text() == a,
                      "dropping a sample on a taken key swaps the two");
                emit kb->dropped(1, 100);
                check(tb->item(1, 0)->text() == "E-7", "dropping on a free key moves the sample there");
                const QString f1 = tb->item(1, 1)->data(Qt::UserRole).toString();
                emit kb->chosen(90, f1);
                check(tb->item(1, 0)->text() == "F#6", "choosing a sample from a key's drop-down moves it there");
                const int rows = tb->rowCount();
                emit kb->chosen(90, QString());
                check(tb->rowCount() == rows - 1, "choosing none takes the sample off the key");
                se.resize(1180, 720);
                se.grab().save(outdir + "/05b-keymap.png");
                (void)n0;
            }
        }
        se.hide();
    }
    {   // A block selected -- and the cursor put back, for the steps after.
        const int row = ed->row, track = ed->track;
        trk_select(ed, 2, 0, 9, 2);
        v->update();
        wait(200);
        shot("07-selected.png");
        trk_select_none(ed);
        ed->row = row;
        ed->track = track;
        v->update();
    }
    {   // Help > Cheat Sheet.
        for (QAction *a : w.findChildren<QAction *>())
            if (a->text() == "&Cheat Sheet") a->trigger();
        wait(300);
        if (QDialog *d = w.findChild<QDialog *>()) {
            d->grab().save(outdir + "/06-cheat.png");
            std::printf("  picture: %s/06-cheat.png\n", outdir.toLocal8Bit().constData());
            d->hide();
        }
    }
    check(cell(0, 0, 0).note == 36, "song loaded: C-2 on track 1, row 0");
    check(tw->dest(0)->currentText().startsWith("aseqdump"), "track 1 shows its destination");
    check(tw->dest(2)->currentText().contains("(not open)"), "a closed destination is kept and marked");

    std::printf("typing\n");
    v->setFocus();
    press(v, Qt::Key_Home);
    press(v, Qt::Key_Tab);
    press(v, Qt::Key_Tab);                        // track 3
    check(ed->track == 2 && ed->row == 0, "Tab moves to track 3");
    press(v, Qt::Key_Z, "z");                     // C-4
    press(v, Qt::Key_C, "c");                     // E-4
    press(v, Qt::Key_B, "b");                     // G-4
    press(v, Qt::Key_1, "1");                     // off
    check(cell(0, 0, 2).note == 60 && cell(0, 1, 2).note == 64 &&
          cell(0, 2, 2).note == 67 && cell(0, 3, 2).note == TRK_NOTE_OFF,
          "z c b 1 wrote C-4 E-4 G-4 ===, one row each");
    check(ed->row == 4, "cursor advanced by the step");
    press(v, Qt::Key_Up);
    press(v, Qt::Key_Up);
    press(v, Qt::Key_Up);                         // row 1
    press(v, Qt::Key_Right);                      // velocity
    press(v, Qt::Key_4, "4");
    press(v, Qt::Key_0, "0");
    check(cell(0, 1, 2).vel == 0x40, "hex 4 0 into velocity");
    press(v, Qt::Key_Right);                      // cc
    press(v, Qt::Key_9, "9");
    press(v, Qt::Key_9, "9");                     // clamps to 79
    check(cell(0, 2, 2).cc == 0x79, "high digit above 7 clamps to 7");
    press(v, Qt::Key_BracketRight);
    check(ed->octave == 5, "] raises the octave");
    press(v, Qt::Key_Delete);
    check(cell(0, 3, 2).cc == TRK_EMPTY, "Delete clears the field under the cursor");
    shot("02-typed.png");

    std::printf("playing\n");
    press(v, Qt::Key_F6);
    wait(700);
    int o, p, r;
    trk_position(e, &o, &p, &r);
    check(trk_playing(e) && p == 0 && r > 0, "F6 plays the pattern and the position moves");
    shot("03-playing.png");
    wait(500);
    press(v, Qt::Key_F8);
    wait(100);
    check(!trk_playing(e), "F8 stops");

    press(v, Qt::Key_F5);
    wait(2300);                                   // into the second order entry
    trk_position(e, &o, &p, &r);
    check(trk_playing(e) && o >= 1, "F5 plays the song through the order list");
    check(ed->pattern == p, "the editor follows the pattern being played");
    shot("04-song.png");
    press(v, Qt::Key_Return);
    wait(100);
    check(!trk_playing(e), "Enter stops");
    {   // + Track / - Track: tracks are added after the cursor's and taken away again.
        QPushButton *add = nullptr, *del = nullptr;
        for (QPushButton *b : w.findChildren<QPushButton *>()) {
            if (b->text() == "+ Track") add = b;
            if (b->text() == "− Track") del = b;
        }
        check(add && del, "the toolbar has + Track and - Track");
        if (add && del) {
            const int before = trk_song_of(e)->ntracks;
            for (int i = 0; i < 4; i++) add->click();
            wait(100);
            check(trk_song_of(e)->ntracks == before + 4, "four tracks added");
            check(tw->headerVisible(before + 3) && !tw->headerVisible(before + 4), "a header over each, none over the room left");
            shot("08-tracks-added.png");
            ed->track = before + 1;                       // an empty one: no question asked
            del->click();
            wait(100);
            check(trk_song_of(e)->ntracks == before + 3, "a track taken away");
            trk_undo(e);                                  // back to before + 4 for the steps after
            for (int i = 0; i < 4 && trk_song_of(e)->ntracks > before; i++) { ed->track = trk_song_of(e)->ntracks - 1; del->click(); }
            ed->track = 0;
            wait(100);
            check(trk_song_of(e)->ntracks == before, "and back to where it was");
        }
    }
    {   // F7 records: the count-in first, then the take; Stop ends it.
        trk_rec_opts o;
        trk_record_get(e, &o);
        o.count_in = 0; o.metronome = 0;
        trk_record_set(e, &o);
        press(v, Qt::Key_F7);
        wait(150);
        check(trk_recording(e) == 1, "F7 starts a take");
        press(v, Qt::Key_F8);
        wait(100);
        check(trk_recording(e) == 0 && !trk_playing(e), "Stop ends it");
    }
    {   // Rec: the dialog asks what, how long and where; a counted recording ends
        // by itself, after its ring-out; one until Stop ends on Stop.
        QPushButton *rec = nullptr;
        for (QPushButton *b : tw->findChildren<QPushButton *>())
            if (b->text() == "● Rec") rec = b;
        check(rec && !rec->isHidden(), "a window with a recorder shows Rec");
        const QString wav = outdir + "/rec.wav";
        QString suggested;
        int listed = -1, pat = -1;
        QTimer::singleShot(300, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d) return;
            QRadioButton *one = nullptr;
            for (QRadioButton *r : d->findChildren<QRadioButton *>())
                if (r->text() == "One part:") one = r;
            auto *parts = d->findChild<QComboBox *>();
            auto *passes = d->findChild<QSpinBox *>();
            auto *tail = d->findChild<QDoubleSpinBox *>();
            auto *path = d->findChild<QLineEdit *>();
            if (!one || !parts || !passes || !tail || !path) { d->reject(); return; }
            listed = parts->count();
            one->setChecked(true);
            d->grab().save(outdir + "/rec-dialog.png");
            pat = parts->currentData().toInt();
            suggested = path->text();
            passes->setValue(2);
            tail->setValue(0.5);
            path->setText(wav);
            for (QPushButton *b : d->findChildren<QPushButton *>())
                if (b->text() == "● Record") b->click();
        });
        if (rec) rec->click();                  // the dialog runs until the lambda clicks Record
        check(listed == trk_song_of(e)->norder, "the dialog lists every part of the song");
        check(suggested.endsWith(".wav") && suggested.contains("-"),
              "it suggests a WAV named after the song and the part");
        check(tw->rendering() && w.recStarts == 1 && w.recPath == wav, "Record starts recording to the path chosen");
        double want = -1;
        if (pat >= 0) {
            const trk_song *s = trk_song_of(e);
            want = 2 * s->pattern[pat].rows * 60.0 / (s->bpm * (s->lpb > 0 ? s->lpb : 4)) + 0.5;
        }
        QElapsedTimer t;
        t.start();
        while (tw->rendering() && t.elapsed() < 30000) wait(20);
        std::printf("  the part twice and 0.5 s more: %.2f s, expected %.2f\n", w.recSecs, want);
        check(!tw->rendering() && w.recStops == 1 && !trk_playing(e), "it ends by itself, and stops the song");
        check(want > 0 && std::fabs(w.recSecs - want) < 0.35, "after two times through and the ring-out");
        check(rec && rec->text() == "● Rec", "and Rec says so");

        tw->startRender(-1, 0, 2.0, wav);       // the song, until Stop
        wait(400);
        check(tw->rendering() && trk_playing(e), "until Stop: it plays on");
        press(v, Qt::Key_F8);
        wait(300);
        check(!tw->rendering() && w.recStops == 2, "and Stop ends the recording at once");
    }
    {   // Space is edit mode now: it toggles, and with it off the note keys only play.
        const int was = ed->edit;
        press(v, Qt::Key_Space);
        check(ed->edit == !was, "Space toggles edit mode");
        press(v, Qt::Key_Space);
        check(ed->edit == was, "and back");
    }

    std::printf("saving\n");
    const QString path = outdir + "/saved.trk";
    check(tw->writeSong(path), "saved");
    {
        trk_song *back = (trk_song *)std::malloc(sizeof(trk_song));
        char err[256];
        const int rc = trk_song_load(back, path.toLocal8Bit().constData(), err, sizeof err);
        trk_lock(e);
        check(rc == 0 && std::memcmp(back, trk_song_of(e), sizeof(trk_song)) == 0,
              "what was saved loads back as the same song");
        trk_unlock(e);
        std::free(back);
    }
    {   // Playing into the next part shows that part. In a window too short for the
        // grid the jump back to the top scrolls, which happens to repaint it all; with
        // room for every row nothing scrolls, and the rows the playhead had not reached
        // stayed the old part's until it got to them.
        struct PaintSpy : QObject {
            QRegion seen;
            bool eventFilter(QObject *, QEvent *ev) override
            {
                if (ev->type() == QEvent::Paint) seen += static_cast<QPaintEvent *>(ev)->region();
                return false;
            }
        } spy;
        const QSize was = w.size();
        // A part of the same length: a different one resizes the view, which repaints
        // it all, and hides this as well.
        const int part = trk_pattern_new(e, 0);
        trk_lock(e);
        const int rows0 = trk_song_of(e)->pattern[0].rows;
        trk_unlock(e);
        w.resize(1800, rows0 * 24 + 900);
        wait(200);
        const int at = trk_order_insert(e, 1, part);
        ed->follow = 1;
        ed->pattern = 0;
        v->updateSize();
        v->update();
        wait(100);
        v->installEventFilter(&spy);
        const int rowPx = v->height() / rows0;
        trk_play(e, TRK_PLAY_SONG, 0, rows0 - 2);
        QElapsedTimer t;
        t.start();
        // Only what is painted as the part changes: until then, keep starting over.
        while (ed->pattern != part && t.elapsed() < 8000) { spy.seen = QRegion(); wait(5); }
        check(ed->pattern == part, "follow goes on into the next part");
        wait(60);                                // long enough to paint, not to reach it
        const int row = std::min(ed->row + 8, rows0 - 1);
        const QRect ahead(0, row * rowPx, 40, rowPx);
        check(row > ed->row && spy.seen.contains(ahead),
              "rows the playhead has not reached are repainted as the part changes");
        trk_stop(e);
        v->removeEventFilter(&spy);
        if (at >= 0) trk_order_remove(e, at);
        w.resize(was);
        wait(100);
    }
    std::printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail;
}
#endif

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("tracker");
    char err[256];
    trk_engine *e = trk_open(err, sizeof err);
    if (!e) {
        QMessageBox::critical(nullptr, "tracker", QString::fromLocal8Bit(err));
        return 1;
    }
    int rc;
    {
        TrackerWindow w(e);
        if (argc > 1) w.tracker()->openPath(QString::fromLocal8Bit(argv[1]));
        w.show();
#ifdef TRACKER_UITEST
        rc = uitest(e, w, argc > 2 ? QString::fromLocal8Bit(argv[2]) : QString("."));
#else
        rc = app.exec();
#endif
    }
    trk_close(e);       // releases anything still sounding
    return rc;
}
