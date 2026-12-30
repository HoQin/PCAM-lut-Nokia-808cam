#ifndef PCAM_RESOURCES_P_H
#define PCAM_RESOURCES_P_H
#include <QtCore/QAtomicInt>
#include <QtCore/QDateTime>

// Shared by the single camera instance, its Qt workers and the cache pool.
// No QObject, allocation, timer or filesystem operation on an admission path.
// A foreground job never waits for a permit. The counters record actual
// execution including a retired worker which has not yet closed its files.
class PcamResources
{
public:
    enum Work {
        Capture, Preview, Develop, PickSave, PickPrime, QuickLut, Detail,
        Visible, Thumb, Index, Rail, Settings, Export, Log, Auxiliary,
        Painting, SpareRead, LastTouch, LastSlow, SlowSpan, LastTile, LastGalleryRead, PlannedKiB, Count
    };
    static int active(Work kind) { return cells()[kind].fetchAndAddAcquire(0); }
    class Active {
        Q_DISABLE_COPY(Active)
        Work kind;
    public:
        explicit Active(Work k) : kind(k) { add(k,1); }
        ~Active() {
            // Publish before releasing the counter. The GUI dispatches
            // the next visible reader on a later event-loop turn.
            if (kind==Thumb || kind==Index || kind==Rail || kind==Visible)
                cells()[LastGalleryRead].fetchAndStoreRelease(int(now()|1u));
            add(kind,-1);
        }
    };
    // The tap hint is short-lived. A clock correction can only expire it.
    // Nothing here controls a gesture, command deadline or file commit.
    static void input() { cells()[LastTouch].fetchAndStoreRelease(int(now() | 1u)); }
    static bool touching() { return recent(LastTouch,120u); }
    // A real slow frame defers optional preparation for at most 180 ms.
    // These are hints only. IdleWork still owns the starvation deadline.
    static void paintCost(qint64 elapsed) {
        if (elapsed<42) return;
        cells()[SlowSpan].fetchAndStoreRelease(elapsed<90 ? int(elapsed)*2 : 180);
        cells()[LastSlow].fetchAndStoreRelease(int(now() | 1u));
    }
    static bool slowFrame() {
        const unsigned at=unsigned(active(LastSlow));
        return at && unsigned((now() | 1u)-at)<unsigned(active(SlowSpan));
    }
    template<class Clock> class PaintSample {
        Q_DISABLE_COPY(PaintSample)
        Active painting;
        Clock clock;
    public:
        PaintSample() : painting(Painting) { clock.start(); }
        ~PaintSample() { PcamResources::paintCost(clock.elapsed()); }
    };
    static bool saving() { return active(Capture)||active(Develop)||active(PickSave); }
    static bool large() { return saving() || active(Detail) || active(PickPrime) || active(SpareRead); }
    static bool interactive() {
        return active(Preview)||active(Visible)||active(QuickLut)||active(Detail);
    }
    static bool backlogged() {
        return interactive() || active(Thumb) || active(Index) || active(Rail) ||
            active(Export) || active(Settings) || active(Auxiliary);
    }
    static bool cachePressure() {
        return large() || interactive() || active(Settings) || active(Export);
    }
    // Sweep already has the auxiliary writer. Recheck between directory
    // batches, never interrupt an atomic rename, a required save or decode.
    static bool interruptSweep() {
        return cachePressure() || touching() || active(Painting) || slowFrame();
    }
    // One best-effort storage writer at a time. No waits, including on failure
    // paths. The owner of a queued LUT table retains it until tryStart succeeds.
    enum Use { Table, Sweep, Tile };
    static bool canStart(Use use) {
        if (cachePressure()) return false;
        if (use==Tile) {
            // Only the optional disk copy. Visible pixels are already decoded.
            // A continuous drag still gets a write opportunity every 320 ms.
            const unsigned last=unsigned(active(LastTile));
            return !last || !(slowFrame() || touching() || active(Painting)) || unsigned((now()|1u)-last)>=320u;
        }
        // Paint, drag, index and file users share one admission policy. A
        // scheduled table stays queued if a draw or slow frame wins the slot.
        if (active(Thumb) || active(Index) || active(Rail) || active(Log) ||
            active(Painting) || touching() || slowFrame()) return false;
        // Cover two 50 ms gallery ticks plus a repaint. Only a queued
        // optional LUT write is deferred, never a photo or its thumbnail.
        return use!=Table || !recent(LastGalleryRead,160u);
    }
    class Storage {
        Q_DISABLE_COPY(Storage)
        bool held;
    public:
        explicit Storage(Use kind) : held(canStart(kind) && take(Auxiliary)) {
            if (held && !canStart(kind)) { give(Auxiliary); held=false; }
            if (held && kind==Tile) cells()[LastTile].fetchAndStoreRelease(int(now()|1u));
        }
        ~Storage() { if (held) give(Auxiliary); }
        bool granted() const { return held; }
    };
    // A speculative original and an opportunistic HD upgrade must not both
    // reserve a frame. The captured RAM JPEG can overlap its own raw writer.
    enum Read { CameraCopy, PickOriginal, ExtraDetail };
    class LargeRead {
        Q_DISABLE_COPY(LargeRead)
        bool held;
    public:
        explicit LargeRead(Read use) : held(allowed(use) && take(SpareRead)) {
            if (held && !allowed(use)) { give(SpareRead); held=false; }
        }
        ~LargeRead() { if (held) give(SpareRead); }
        bool granted() const { return held; }
    private:
        static bool allowed(Read use) {
            if (active(Detail) || active(PickSave)) return false;
            if (use==CameraCopy) return !active(PickPrime);
            if (active(Capture)) return false;
            if (use==ExtraDetail) return !active(PickPrime);
            return !active(Develop) && !active(Preview);
        }
    };
    // Only in-flight decoder allocations. Retained pixels are already counted
    // by the heap/RAM probes. No queue and no lock; required work is never gated.
    static int plannedKiB() { return active(PlannedKiB); }
    class FrameClaim {
        Q_DISABLE_COPY(FrameClaim)
        int kib;
    public:
        FrameClaim(int width,int height,int bytesPerPixel=4):kib(0) {
            if (width<=0 || height<=0 || bytesPerPixel<1 || bytesPerPixel>16) return;
            const qint64 pixels=qint64(width)*height;
            if (pixels>Q_INT64_C(12000000)) return;
            kib=int((pixels*bytesPerPixel+1023)/1024);
            add(PlannedKiB,kib);
        }
        ~FrameClaim() { if (kib) add(PlannedKiB,-kib); }
        qint64 competing() const { return qint64(plannedKiB()-kib)*1024; }
    };
    // Additional reserve only for optional copies, never a lower pixel limit.
    static qint64 reserve(int minimumMiB) {
        const int margin=(active(Export) || active(Index) || active(Visible) ||
                          active(QuickLut) || active(Auxiliary)) ? 8 : 0;
        return qint64(minimumMiB+margin)*1048576;
    }
private:
    static bool recent(Work stamp,unsigned span) {
        const unsigned at=unsigned(active(stamp));
        return at && unsigned((now()|1u)-at)<span;
    }
    static unsigned now() { return unsigned(QDateTime::currentMSecsSinceEpoch()); }
    // External linkage inline function: one constant-initialised POD bank in
    // the executable, no constructor/destructor race across translation units.
    static QBasicAtomicInt *cells() {
        static QBasicAtomicInt bank[Count]={ Q_BASIC_ATOMIC_INITIALIZER(0) };
        return bank;
    }
    static bool take(Work k) { return cells()[k].testAndSetOrdered(0,1); }
    static void give(Work k) { cells()[k].fetchAndStoreRelease(0); }
    static void add(Work k,int n) { cells()[k].fetchAndAddOrdered(n); }
};
#endif
