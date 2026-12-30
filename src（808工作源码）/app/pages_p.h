#ifndef PCAM_PAGES_P_H
#define PCAM_PAGES_P_H
#include <QEvent>
#include <QDateTime>

// Only this class advances the active surface. Re-entering the same surface
// also invalidates input eligibility until a whole frame is acknowledged.
template <typename Page> class PcamNavigation {
    Q_DISABLE_COPY(PcamNavigation)
    Page page;
    unsigned generation;
    bool ready;
public:
    explicit PcamNavigation(Page first):page(first),generation(1),ready(false){}
    const Page &current() const { return page; }
    const bool &painted() const { return ready; }
    unsigned revision() const { return generation; }
    void enter(Page next) {
        if (++generation==0) ++generation;
        page=next; ready=false;
    }
    void acknowledge(unsigned expected, bool entire, bool enabled) {
        if (generation==expected && entire && enabled) ready=true;
    }
};

// No image or painter survives the paint pass. A nested update must not open
// a second painter or arm a confirmation timer on a half-painted page.
class PcamFrameState {
    Q_DISABLE_COPY(PcamFrameState)
    bool painting;
public:
    int layout, photo;
    bool repair;
    PcamFrameState():painting(false),layout(-1),photo(-1),repair(false){}
    class Pass {
        Q_DISABLE_COPY(Pass)
        PcamFrameState &owner;
        bool entered;
    public:
        explicit Pass(PcamFrameState &s):owner(s),entered(!s.painting){ if(entered)s.painting=true; }
        ~Pass(){if(entered)owner.painting=false;}
        bool active() const {return entered;}
    };
    static int key(int page,bool adjust,bool cancel,bool wheel,int pose){
        return page | (adjust ? 16 : 0) | (cancel ? 32 : 0) | (wheel ? 64 : 0) | (pose<<8);
    }
};

// A transition is a pure decision. A refused transition cannot clear the
// current finger, stop a retry or release the current detail image.
struct PcamPagePolicy {
    enum Screen { Viewfinder, Library, Develop, Gallery, Other };
    enum Decision { Allow, SaveBusy, DiscardBusy, AwaitCapture, WriterBusy };
    static Screen screen(bool main,bool lut,bool dev,bool gallery) {
        return main?Viewfinder:lut?Library:dev?Develop:gallery?Gallery:Other;
    }
    static Decision visit(Screen from,Screen to,bool saving,bool returnToGallery,
                          bool deleting,bool awaiting,bool capturing,bool finalizing) {
        if (saving && from!=to && (from==Gallery ||
            (from==Library && !(to==Gallery && returnToGallery)))) return SaveBusy;
        if (from==Develop && to!=Develop && deleting) return DiscardBusy;
        if (awaiting && to!=Viewfinder) return AwaitCapture;
        if ((to==Gallery && (capturing || finalizing)) ||
            (to==Library && capturing)) return WriterBusy;
        return Allow;
    }
    static bool canArm(bool foreground,bool gallery,bool loading,bool entering) {
        return foreground && (!gallery || !(loading || entering));
    }
    static bool canNavigate(bool painted,bool foreground,bool held,bool capturing,
                            bool pending,bool finalizing) {
        return painted && foreground && !held && !capturing && !pending && !finalizing;
    }
};

// The monotonic clock owns the transition deadline. Touch, native mouse
// mirrors and list gestures consume the same absolute time during one event.
template<class Clock> class PcamPageGuard {
    Q_DISABLE_COPY(PcamPageGuard)
    Clock age;
    qint64 until;
    int span;
public:
    PcamPageGuard() : until(0),span(0) {}
    void start(qint64 now,int ms) { span=ms; until=now+ms; age.start(); }
    void clear() { until=0; span=0; }
    qint64 deadline() const { return until; }
    bool active() const { return until && age.elapsed()<span; }
    void sample() {
        if (!until) return;
        const qint64 left=span-age.elapsed();
        if (left<=0) { clear(); return; }
        const qint64 end=QDateTime::currentMSecsSinceEpoch()+left;
        if (qAbs(end-until)>16) until=end;
    }
};

struct PcamInputRoute {
    enum Owner { Normal, Grid, Develop };
    static Owner owner(bool lut, bool gallery, int view, bool dev) {
        return dev ? Develop : lut || (gallery && view<0) ? Grid : Normal;
    }
    static bool contact(QEvent::Type t) {
        return t==QEvent::TouchBegin || t==QEvent::TouchEnd || t==QEvent::MouseButtonPress ||
               t==QEvent::MouseButtonRelease || t==QEvent::MouseButtonDblClick;
    }
    static bool interrupted(bool legacy,bool begin,int count,int samples,int first,int id,
                            bool ownedEnd,int button) {
        return legacy && !begin && count<2 &&
          (samples>1 || (count==1 && first!=id) || (count==0 && samples && !ownedEnd && button==32));
    }
    static int texture(int base,int dx) {
        return qBound(-50,base+qBound(-200,dx,200)/2,50);
    }
};
#endif
