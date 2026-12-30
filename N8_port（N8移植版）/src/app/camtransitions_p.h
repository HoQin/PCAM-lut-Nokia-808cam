#ifndef PCAM_CAMTRANSITIONS_P_H
#define PCAM_CAMTRANSITIONS_P_H

#include <QList>
#include <QSize>

// Camera-thread only. Each platform still selects its own supported size order.
// No camera pointers survive a retry. A new open owns a fresh plan.
class PcamPreparePlan
{
public:
    PcamPreparePlan() { reset(); }
    void reset() { active = false; count = pos = tries = error = generation = 0; }
    void begin(int serial, const QList<int> &order, int missing)
    {
        reset();
        generation = serial;
        active = true;
        error = missing;
        while (count < 4 && count < order.size()) {
            choices[count] = order.at(count);
            ++count;
        }
    }
    bool current(int serial) const { return active && serial == generation; }
    int index() const { return pos < count ? choices[pos] : -1; }
    int attempt() const { return tries; }
    int lastError() const { return error; }

    // Preserve the five attempts and the 500 ms yield on *every* temporary
    // error, including the hand-off to a fallback size.
    void failed(int code, bool temporary)
    {
        error = code;
        if (!temporary || ++tries >= 5) { tries = 0; ++pos; }
    }
private:
    bool active;
    int generation, choices[4], count, pos, tries, error;
};

// Once ECam has been taken away the JPEG writer still owns one completion.
// A close/open arriving during that gap may supersede an earlier intent,
// but must neither abandon the JPEG nor fail the next camera session.
class PcamDetachedWrite
{
public:
    enum Action { Live, ReportLoss, StayClosed, Reopen };
    PcamDetachedWrite() : action(Live) {}
    void reset() { action = Live; }
    bool pending() const { return action != Live; }
    void detach() { action = ReportLoss; }
    bool deferClose()
    {
        if (!pending()) return false;
        action = StayClosed;
        return true;
    }
    bool deferOpen(const QSize &want)
    {
        if (!pending()) return false;
        size = want;
        action = Reopen;
        return true;
    }
    Action take(QSize &want)
    {
        const Action next = action;
        if (next == Reopen) want = size;
        reset();
        return next;
    }
private:
    Action action;
    QSize size;
};

#endif
