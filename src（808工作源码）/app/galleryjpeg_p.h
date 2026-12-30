#ifndef PCAM_GALLERYJPEG_P_H
#define PCAM_GALLERYJPEG_P_H
#include <QFile>
#include <QImage>
#include <QAtomicInt>
#include <QScopedPointer>
#include <cstring>
#include "jpegmeta.h"
#ifdef Q_OS_SYMBIAN
#include <f32file.h>
#include "gosclock.h"
#include <QMutex>
#include <QWaitCondition>
// Shared with the GUI. Only the decoder thread touches the source, the
// retained JPEG state and the file server. The lock never covers I/O.
class GalleryPause {
    Q_DISABLE_COPY(GalleryPause)
    QMutex mutex;
    QWaitCondition wake;
    QAtomicInt pending;
    bool active,held;
    GosClock age;
    QAtomicInt *stop;
    QString path,key;
    QByteArray sample;
public:
    // True only while waiting for an outstanding request, including its
    // cancellation drain. Never classify later CPU work as file I/O.
    QAtomicInt waitingRead;
    GalleryPause() :pending(0),active(false),held(false),stop(0),waitingRead(0) {}
    void source(const QString &file,const QString &stamp,QAtomicInt &flag,const QByteArray &prior) {
        path=file; key=stamp; stop=&flag; sample=prior;
    }
    void begin() {
        QMutexLocker lock(&mutex);
        active=stop && !int(*stop) && !key.isEmpty();
    }
    void end() {
        QMutexLocker lock(&mutex);
        active=false;
        if (int(pending)) reject();
    }
    void reject() { if (stop) stop->fetchAndStoreRelease(1); }
    bool pause() {
        QMutexLocker lock(&mutex);
        if (!active || held || int(*stop)) return false;
        age.start(); held=true; pending.fetchAndStoreRelease(1);
        return true;
    }
    bool resume() {
        QMutexLocker lock(&mutex);
        if (!active || !held || int(*stop)) return false;
        if (age.elapsed()>=2200) reject();
        held=false; wake.wakeAll();
        return !int(*stop);
    }
    void cancel() {
        if (!int(pending)) return;
        QMutexLocker lock(&mutex);
        wake.wakeAll();
    }
    bool requested() { return pending.fetchAndAddAcquire(0)!=0; }
    bool awaitForeground() {
        QMutexLocker lock(&mutex);
        while (held && !int(*stop)) {
            const qint64 left=2200-age.elapsed();
            if (left<=0 || !wake.wait(&mutex,(unsigned long)left)) { reject(); break; }
        }
        pending.fetchAndStoreRelease(0);
        return !int(*stop);
    }
    bool sameSource() const {
        return !int(*stop) && key==PcamPhotoPixels::fileStamp(path);
    }
    // The parked decoder still holds the old header and entropy state.
    // A replacement can preserve both length and timestamp.
    bool verifyResume() const {
        return sameSource() && !sample.isEmpty() && PcamPhoto::Frame::unchanged(path,sample);
    }
};

// Single consumer, one file-server request at a time. The owner is a heap
// object and keeps the RFs session and filename alive through destruction.
class GalleryInput {
    Q_DISABLE_COPY(GalleryInput)
    enum { Window=256*1024 };
    RFs &fs;
    TPtrC name;
    RFile file;
    quint32 windows[2][Window/sizeof(quint32)];
    TPtr8 dest;
    TRequestStatus status;
    TInt size,offset,count,slot;
    bool opened,pending;
    bool openFile() {
        if (opened) return false;
        // A second cache competes with our two windows on the 808. Retry
        // only an unsupported mode, never a missing file or a busy card.
        const TInt flags=EFileRead|EFileShareAny;
        TInt rc=file.Open(fs,name,flags|EFileReadDirectIO);
        if (rc==KErrNotSupported || rc==KErrArgument) rc=file.Open(fs,name,flags);
        opened=rc==KErrNone;
        return opened;
    }
    void issue() {
        count=qMin(int(Window),int(size-offset));
        dest.Set(reinterpret_cast<TUint8*>(windows[slot]),0,count);
        pending=true;
        file.Read(offset,dest,count,status);
    }
    void close() {
        if (pending) {
            if (status==KRequestPending) file.ReadCancel(status);
            // Consume the completion even if it beat the cancellation.
            User::WaitForRequest(status);
            pending=false;
        }
        if (opened) { file.Close(); opened=false; }
    }
    // Most prefetched reads have finished. Only outstanding requests
    // need a timer. Keep the request and descriptor alive until drained.
    bool awaitRead(const QAtomicInt *stop,QAtomicInt &waiting) {
        if (status!=KRequestPending) { User::WaitForRequest(status); return true; }
        waiting.fetchAndStoreRelease(1);
        RTimer timer;
        if (timer.CreateLocal()!=KErrNone) return false;
        GosClock clock; clock.start();
        bool done=false;
        for (int n=0;n<40 && !(stop && int(*stop));++n) {
            TRequestStatus wake;
            timer.After(wake,50000);
            User::WaitForRequest(status,wake);
            if (status!=KRequestPending) {
                // The two-request wait consumes one signal, even if both fired.
                if (wake==KRequestPending) timer.Cancel();
                User::WaitForRequest(wake);
                done=true; break;
            }
            if (wake.Int()!=KErrNone || clock.elapsed()>=2000) break;
        }
        timer.Close();
        return done;
    }
public:
    bool blocked;
    qint64 waitMs,bytes;
    GalleryInput(RFs &session,const TDesC &path)
        :fs(session),name(path),dest(reinterpret_cast<TUint8*>(windows[0]),0,Window),
         size(0),offset(0),count(0),slot(0),opened(false),pending(false),blocked(false),waitMs(0),bytes(0) {}
    ~GalleryInput() { close(); }
    bool open() {
        if (!openFile()) return false;
        if (file.Size(size)!=KErrNone || size<=0 || size>32*1048576) { close(); return false; }
        offset=slot=0;
        waitMs=bytes=0;
        issue();
        return true;
    }
    // Both windows belong to the job. Closing the file preserves the
    // currently consumed span and slot always points at the other window.
    void park() { close(); }
    bool reopen() {
        if (!openFile()) return false;
        TInt current=0;
        if (file.Size(current)!=KErrNone || current!=size) { close(); return false; }
        if (offset<size) issue();
        return true;
    }
    // The returned span stays valid until the next call. The exact size
    // of the last read is known, so a short read indicates truncation.
    bool atEnd() const { return size>0 && offset==size; }
    // A Qt validation job never opens this native stream.
    uchar *scratch() { return reinterpret_cast<uchar*>(windows[0]); }
    int next(const uchar *&buf,const QAtomicInt *stop,QAtomicInt &waiting) {
        buf=0;
        if (!pending) return 0;
        GosClock wait; wait.start();
        const bool done=awaitRead(stop,waiting);
        if (!done) {
            blocked=!(stop && int(*stop));
            close();
        }
        if (int(waiting)) waiting.fetchAndStoreRelease(0);
        waitMs+=wait.elapsed();
        if (!done) return -1;
        pending=false;
        if (status.Int()!=KErrNone || dest.Length()!=count) { close(); return -1; }
        const int n=count;
        buf=reinterpret_cast<const uchar*>(windows[slot]);
        offset+=n;
        bytes=offset;
        slot^=1;
        if (offset<size) issue();
        return n;
    }
};

#endif

// Full source pixels in one pass, without an intermediate system bitmap.
// Interleaved 8-bit baseline YCbCr only. Decode straight into the final RGB32
// buffer, including orientation. The file decoder owns every other case.
class GalleryJpeg {
    Q_DISABLE_COPY(GalleryJpeg)
    enum { Look=10, Window=65536, EarlyEOI=-2 };
    struct Code {
        // Low bits: total bit count, zero run, direct-value flag. The
        // upper half holds either the signed value or its magnitude mask.
        quint32 quick[1<<Look];
        int first[17],limit[17],base[17];
        uchar symbols[256];
        bool valid;
    };
    struct Plane { int q,dc,ac,previous; };
    Code codes[2][2];
    Plane plane[3];
    quint32 quant[4][64];
#ifdef Q_OS_SYMBIAN
    const uchar *buf;
#else
    uchar buf[Window];
#endif
    bool haveQ[4];
    int pos,end,marker,available,rx,ry,interval;
    quint32 word;
#ifdef Q_OS_SYMBIAN
    GalleryInput input;
    GalleryPause &pause;
    PcamPhotoRegion *region;
#else
    QFile input;
#endif
    const QAtomicInt *stop;
    QIODevice *review;
    bool stopped() {
#ifdef Q_OS_SYMBIAN
        while (pause.requested()) {
            input.park();
            if (region) region->reset();
            GLOG(QString("GAL JPEG paused bytes=%1").arg(input.bytes));
            if (!pause.awaitForeground() || !pause.verifyResume() || !input.reopen() || !pause.sameSource()) {
                pause.reject();
                GLOG("GAL JPEG resume refused");
                return true;
            }
            GLOG(QString("GAL JPEG resumed bytes=%1").arg(input.bytes));
        }
#endif
        return stop && int(*stop);
    }
    bool refill() {
        if (stopped()) return false;
        pos=0;
        if (review) {
#ifdef Q_OS_SYMBIAN
            uchar *dest=input.scratch();
            buf=dest;
#else
            uchar *dest=buf;
#endif
            end=int(review->read(reinterpret_cast<char*>(dest),Window));
            return end>0;
        }
#ifdef Q_OS_SYMBIAN
        end=input.next(buf,stop,pause.waitingRead);
        return end>0;
#else
        end=int(input.read(reinterpret_cast<char*>(buf),Window));
        return end>0 && input.error()==QFile::NoError;
#endif
    }
    inline int byte() { return pos<end || refill() ? buf[pos++] : -1; }
    int pair() { int a=byte(), b=byte(); return a<0 || b<0 ? -1 : a*256+b; }
    int nextMarker() {
        if (byte()!=255) return -1;
        int m;
        do { m=byte(); } while (m==255);
        return m;
    }
    static inline int signedBits(unsigned raw,int n) {
        const int bound=1<<n;
        return int(raw) - (int(raw)<(bound>>1) ? bound-1 : 0);
    }
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    bool tables(int len) {
        while (len>0) {
            const int id=byte();
            if (len<17 || (id!=0 && id!=1 && id!=16 && id!=17)) return false;
            Code &c=codes[id>>4][id&1];
            memset(&c,0,sizeof(c));
            int total=0,code=0;
            for (int k=1;k<=16;++k) {
                int count=byte();
                if (count<0 || code+count>=(1<<k)) return false;
                c.first[k]=code; c.limit[k]=code+count; c.base[k]=total-code;
                total+=count; code=(code+count)*2;
            }
            if (total<=0 || total>256 || len<17+total) return false;
            len-=17+total;
            for (int k=1;k<=16;++k) for (int j=c.first[k];j<c.limit[k];++j) {
                const int s=byte(),n=s&15;
                if (s<0 || (id<16 ? s>11 : (n>10 || (!n && s && s!=240)))) return false;
                c.symbols[j+c.base[k]]=uchar(s);
                if (k>Look) continue;
                const int span=1<<(Look-k);
                const unsigned tag=(k+n) | ((s>>4)<<6);
                for (int i=0;i<span;++i) {
                    quint32 value=tag;
                    if (k+n<=Look)
                        value|=8192u | (quint32(signedBits(i>>(Look-k-n),n))<<16);
                    else value|=((1u<<n)-1)<<16;
                    c.quick[j*span+i]=value;
                }
            }
            c.valid=true;
        }
        return len==0;
    }
    bool header(int w,int h) {
        static const uchar map[64]={
            0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,
            12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
            35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
            58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
        if (pair()!=0xffd8) return false;
        bool frame=false;
        for (int part=0;part<128 && !stopped();++part) {
            const int m=nextMarker();
            int len=pair()-2;
            if (m<0 || len<0) return false;
            if (m==0xc0) {
                if (frame || len!=15 || byte()!=8 || pair()!=h || pair()!=w || byte()!=3) return false;
                for (int i=0;i<3;++i) {
                    if (byte()!=i+1) return false;
                    const int samp=byte(),q=byte();
                    if (q<0 || q>3 || (i && samp!=17)) return false;
                    if (!i) {
                        if (samp!=0x22 && samp!=0x21 && samp!=0x11) return false;
                        rx=samp>>4; ry=samp&15;
                    }
                    plane[i].q=q;
                }
                frame=true;
            } else if (m==0xdb) {
                if (len%65) return false;
                for (;len;len-=65) {
                    const int q=byte();
                    if (q<0 || q>3) return false;
                    for (int i=0;i<64;++i) {
                        const int a=byte();
                        if (a<1) return false;
                        // Quantizer, non-DC column mask and coefficient
                        // offset in one load for the AC loop.
                        const int offset=map[i];
                        quant[q][i]=(quint32(a)<<16)|(offset<8?0u:256u<<(offset&7))|offset;
                    }
                    haveQ[q]=true;
                }
            } else if (m==0xc4) {
                if (!tables(len)) return false;
            } else if (m==0xdd) {
                if (len!=2 || (interval=pair())<0) return false;
            } else if (m==0xda) {
                if (!frame || len!=10 || byte()!=3) return false;
                for (int i=0;i<3;++i) {
                    if (byte()!=i+1) return false;
                    int s=byte();
                    if (s<0 || (s&~17)) return false;
                    Plane &p=plane[i];
                    p.dc=s>>4; p.ac=s&1; p.previous=0;
                    if (!haveQ[p.q] || !codes[0][p.dc].valid || !codes[1][p.ac].valid) return false;
                }
                // For zero-run AC entries, the high half is a value or an
                // amplitude mask bounding either sign. Prove the range for
                // every quantizer attached to that Huffman table.
                for (int t=0;t<2;++t) {
                    int maxQ=0;
                    for (int ch=0;ch<3;++ch) if (plane[ch].ac==t)
                        for (int k=1;k<64;++k) {
                            const int weight=int(quant[plane[ch].q][k]>>16);
                            if (weight>maxQ) maxQ=weight;
                        }
                    if(!maxQ) continue;
                    for (int z=0;z<(1<<Look);++z) {
                        quint32 &entry=codes[1][t].quick[z];
                        if (entry&0x3c0u) continue;
                        int v=(int(entry)>>16)*maxQ;
                        if (v && v>=-1100 && v<=1100) entry|=32u;
                    }
                }
                return byte()==0 && byte()==63 && byte()==0;
            } else if ((m>=0xe0 && m<=0xef) || m==0xfe) {
                if (m==0xee) return false; // Adobe colour transforms belong to ICL
                while (len) {
                    if (pos>=end && !refill()) return false;
                    const int n=qMin(len,end-pos);
                    pos+=n;len-=n;
                }
            } else return false;
        }
        return false;
    }
    // Left aligned reservoir. Stuffed bytes are data. Markers are held
    // separately and never count towards the available bits.
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    void more() {
        while (available<=24 && !marker) {
            int b=byte();
            if (b<0) { marker=-1; return; }
            if (b==255) {
                int c=byte();
                while (c==255) c=byte();
                if (c) { marker=c; return; }
            }
            word|=quint32(b)<<(24-available);
            available+=8;
        }
    }
    bool boundary(int want) {
        if (available>7) return false;
        word=0;available=0;
        const int m=marker ? marker : nextMarker();
        marker=(m==217 && want!=217) ? EarlyEOI : 0;
        return m==want;
    }
    // Lookahead may legally see EOI before the final symbol. Reject
    // only a missing code/payload, never a marker held behind valid bits.
    int shortSymbol() {
        if (marker==217) marker=EarlyEOI;
        return -1;
    }
    inline void topUp() {
        if (available>=Look) return;
        // The common case can refill two bytes at once. No unaligned
        // word reads on ARM11, no speculative load beyond the window.
        if (pos+2<=end && !marker) {
            const int hi=buf[pos],lo=buf[pos+1];
            if (hi!=255 && lo!=255) {
                word|=unsigned(hi*256+lo)<<(16-available);
                pos+=2; available+=16;
                return;
            }
        }
        more();
    }
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    int extended(const Code &c,int &value) {
        if (available<16) more();
        for (int k=Look+1;k<=16 && k<=available;++k) {
            const int v=int(word>>(32-k));
            if (v<c.first[k] || v>=c.limit[k]) continue;
            const int s=c.symbols[v+c.base[k]],n=s&15;
            word<<=k; available-=k;
            if (n>available) more();
            if (n>available) return shortSymbol();
            value=n ? signedBits(word>>(32-n),n) : 0;
            word<<=n;available-=n;
            return s>>4;
        }
        return available<16 ? shortSymbol() : -1;
    }
    inline int symbol(const Code &c,int &value) {
        topUp();
        const quint32 item=c.quick[word>>(32-Look)];
        const int take=item&31;
        if (!item) return extended(c,value);
        if (take>available) {
            more();
            if (take>available) return shortSymbol();
        }
        if (item&8192u) value=int(item)>>16;
        else {
            const int mask=item>>16;
            const int payload=(word>>(32-take))&mask;
            value=payload>(mask>>1) ? payload : payload-mask;
        }
        word<<=take; available-=take;
        return (item>>6)&15;
    }
    // A suspicious Qt recovery needs only symbol counts, never a second
    // pixel buffer, dequantization or IDCT. Reuse the checked bit reader.
    bool countBlock(const Plane &p) {
        int value;
        if (symbol(codes[0][p.dc],value)!=0) return false;
        int k=1;
        while (k<64) {
            const int run=symbol(codes[1][p.ac],value);
            if (run<0) return false;
            if (!(value|run)) return true;
            k+=1+run;
        }
        return k==64;
    }
    void countScan(int w,int h) {
        if (!header(w,h)) return; // unsupported layouts stay with Qt
        int left=interval,restart=0;
        for (int y=0;y<h;y+=8*ry) {
            if (stopped()) return;
            for (int x=0;x<w;x+=8*rx) {
                if (interval && !left) {
                    if (!boundary(208+(restart++&7))) return;
                    left=interval;
                }
                --left;
                for (int i=0;i<rx*ry;++i) if (!countBlock(plane[0])) return;
                if (!countBlock(plane[1]) || !countBlock(plane[2])) return;
            }
        }
    }
    static inline int clip(int x) {
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        int result;
        __asm__("usat %0, #8, %1" : "=r"(result) : "r"(x) : "cc");
        return result;
#else
        return x<0?0:x>255?255:x;
#endif
    }
    // 8-point separable transform in symmetric pairs. Keep two fractional
    // bits between passes. The 13-bit weights match Qt's accurate IDCT.
    template<int Step,int Shift>
    static inline void transform(const int *p,int *out,int stride) {
        const int a=p[0],b=p[Step],c=p[2*Step],d=p[3*Step];
        const int e=p[4*Step],f=p[5*Step],g=p[6*Step],h=p[7*Step];
        const int bias=1<<(Shift-1);
        const int x=(a+e)*8192+bias,y=(a-e)*8192+bias;
        // Factor the integer matrix without changing its rounding.
        const int even=4433*(c+g),u=even+6270*c,v=even-15137*g;
        const int r=b+f,s=d+h,t=9633*(r+s);
        const int l=-7373*(b+h),m=-20995*(f+d);
        const int i=t-3196*r,j=t-16069*s;
        const int z0=12299*b+l+i,z1=25172*d+m+j;
        const int z2=16819*f+m+i,z3=2446*h+l+j;
        out[0]=(x+u+z0)>>Shift;out[7*stride]=(x+u-z0)>>Shift;
        out[stride]=(y+v+z1)>>Shift;out[6*stride]=(y+v-z1)>>Shift;
        out[2*stride]=(y-v+z2)>>Shift;out[5*stride]=(y-v-z2)>>Shift;
        out[3*stride]=(x-u+z3)>>Shift;out[4*stride]=(x-u-z3)>>Shift;
    }
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
    static inline int pair16(int a,int b) {
        int out;
        __asm__("pkhbt %0, %1, %2, lsl #16" : "=r"(out) : "r"(a), "r"(b));
        return out;
    }
    template<int A,int B> static inline int mul2(int pair) {
        const quint32 weights=(quint32(A)&65535u)|(quint32(B)<<16);
        int result;
        __asm__("smuad %0, %1, %2" : "=r"(result) : "r"(pair), "r"(weights) : "cc");
        return result;
    }
    template<int A,int B> static inline int add2(int pair,int sum) {
        const quint32 weights=(quint32(A)&65535u)|(quint32(B)<<16);
        int result;
        __asm__("smlad %0, %1, %2, %3" : "=r"(result) : "r"(pair), "r"(weights), "r"(sum) : "cc");
        return result;
    }
    __attribute__((noinline)) static void column(const int *p,int *out) {
        const int a=p[0],e=p[32];
        const int x=(a+e)*8192+1024,y=(a-e)*8192+1024;
        const int cg=pair16(p[16],p[48]);
        const int bd=pair16(p[8],p[24]),fh=pair16(p[40],p[56]);
        const int u=mul2<10703,4433>(cg),v=mul2<4433,-10704>(cg);
        const int z0=add2<6437,2260>(fh,mul2<11363,9633>(bd));
        const int z1=add2<-11362,-6436>(fh,mul2<9633,-2259>(bd));
        const int z2=add2<2261,9633>(fh,mul2<6437,-11362>(bd));
        const int z3=add2<9633,-11363>(fh,mul2<2260,-6436>(bd));
        out[0]=(x+u+z0)>>11;out[56]=(x+u-z0)>>11;
        out[8]=(y+v+z1)>>11;out[48]=(y+v-z1)>>11;
        out[16]=(y-v+z2)>>11;out[40]=(y-v-z2)>>11;
        out[24]=(x-u+z3)>>11;out[32]=(x-u-z3)>>11;
    }
    static inline uchar sample18(int x) {
        int out;
        __asm__("usat %0, #8, %1, asr #18" : "=r"(out) : "r"(x) : "cc");
        return uchar(out);
    }
    __attribute__((noinline)) static void line(const int *p,uchar *out) {
        const int a=p[0],e=p[4];
        // Fold the level shift into the rounding bias. With |coeff| <= 1100
        // and row L1 norm <= 61214 the biased sum stays below 2046500000.
        const int bias=131072+(128<<18);
        const int x=(a+e)*8192+bias,y=(a-e)*8192+bias;
        const int cg=pair16(p[2],p[6]);
        const int bd=pair16(p[1],p[3]),fh=pair16(p[5],p[7]);
        const int u=mul2<10703,4433>(cg),v=mul2<4433,-10704>(cg);
        const int z0=add2<6437,2260>(fh,mul2<11363,9633>(bd));
        const int z1=add2<-11362,-6436>(fh,mul2<9633,-2259>(bd));
        const int z2=add2<2261,9633>(fh,mul2<6437,-11362>(bd));
        const int z3=add2<9633,-11363>(fh,mul2<2260,-6436>(bd));
        out[0]=sample18(x+u+z0);out[7]=sample18(x+u-z0);
        out[1]=sample18(y+v+z1);out[6]=sample18(y+v-z1);
        out[2]=sample18(y-v+z2);out[5]=sample18(y-v-z2);
        out[3]=sample18(x-u+z3);out[4]=sample18(x-u-z3);
    }
#else
    static inline void column(const int *p,int *out) { transform<8,11>(p,out,8); }
#endif
    static inline void solid(uchar *dst,int pitch,int dc) {
        // MCU storage, block starts and row strides are word-aligned.
        const quint32 fill=quint32(clip(((dc+4)>>3)+128))*0x01010101u;
        for(int j=0;j<8;++j) {
            quint32 *row=reinterpret_cast<quint32*>(dst+j*pitch);
            row[0]=row[1]=fill;
        }
    }

    // Qt 4.8 expands subsampled chroma before RGB conversion. In the
    // 16-point cosine matrix, opposite outputs differ only by
    // the sign of odd frequencies. Preserve Q13 rounding after EACH pass.
    template<int B,int D,int F,int H>
    static inline int odd16(int b,int d,int f,int h) {
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        return add2<F,H>(pair16(f,h),mul2<B,D>(pair16(b,d)));
#else
        return b*B+d*D+f*F+h*H;
#endif
    }
    template<int Step,int Shift,class T>
    static inline void finish16(T *out,int index,int even,int odd) {
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        if (Shift==18) {
            int lo,hi;
            __asm__("ssat %0, #8, %1, asr #18" : "=r"(lo) : "r"(even+odd) : "cc");
            __asm__("ssat %0, #8, %1, asr #18" : "=r"(hi) : "r"(even-odd) : "cc");
            out[index*Step]=T(lo+128); out[(15-index)*Step]=T(hi+128);
            return;
        }
#endif
        const int lo=(even+odd)>>Shift,hi=(even-odd)>>Shift;
        out[index*Step]=T(Shift==18 ? clip(lo+128) : lo);
        out[(15-index)*Step]=T(Shift==18 ? clip(hi+128) : hi);
    }
    // Keep the 16-point passes separate to limit register spills on ARM.
    template<int Step,int Shift,class T>
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    static bool expand16(const int *p,T *out) {
        const int a=p[0],b=p[Step],c=p[2*Step],d=p[3*Step];
        const int e=p[4*Step],f=p[5*Step],g=p[6*Step],h=p[7*Step];
        if (Shift==18) {
            // L1 <= 81678. First stage inputs are bounded by 1100.
            const unsigned large=(16384u+a)|(16384u+b)|(16384u+c)|(16384u+d)|
                                 (16384u+e)|(16384u+f)|(16384u+g)|(16384u+h);
            if (large>>15)
                for (int i=0;i<8;++i) if (unsigned(p[i*Step]+26000)>52000u) return false;
        }
        const int dc=a*8192+(1<<(Shift-1));
        const int u=dc+10703*e, v=dc+4433*e, w=dc-4433*e, z=dc-10703*e;
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        const int cg=pair16(c,g);
        const int j=mul2<11363,9632>(cg), k=mul2<9633,-2260>(cg);
        const int l=mul2<6437,-11363>(cg), n=mul2<2260,-6436>(cg);
#else
        const int j=11363*c+9632*g, k=9633*c-2260*g;
        const int l=6437*c-11363*g, n=2260*c-6436*g;
#endif
        finish16<Step,Shift>(out,0,u+j,odd16<11529,11086,10217,8956>(b,d,f,h));
        finish16<Step,Shift>(out,7,u-j,odd16<1136,-3363,5461,-7350>(b,d,f,h));
        finish16<Step,Shift>(out,1,v+k,odd16<11086,7350,1136,-5461>(b,d,f,h));
        finish16<Step,Shift>(out,6,v-k,odd16<3363,-8955,11529,-10217>(b,d,f,h));
        finish16<Step,Shift>(out,2,w+l,odd16<10217,1136,-8955,-11086>(b,d,f,h));
        finish16<Step,Shift>(out,5,w-l,odd16<5461,-11529,7349,3363>(b,d,f,h));
        finish16<Step,Shift>(out,3,z+n,odd16<8956,-5461,-11086,1137>(b,d,f,h));
        finish16<Step,Shift>(out,4,z-n,odd16<7350,-10217,-3363,11529>(b,d,f,h));
        return true;
    }
    static inline void flat16(uchar *dst,int pitch,int rows,int dc) {
        const int value=clip(((dc+4)>>3)+128);
        for (int y=0;y<rows;++y) memset(dst+y*pitch,value,16);
    }
    static bool expandChroma(const int *c,int mask,int rows,uchar *dst,int pitch) {
        int t[16*8];
        if (!mask) {
            for (int i=0;i<8;++i) t[i]=c[i]*4;
            if (!expand16<1,18>(t,dst)) return false;
            for (int y=1;y<rows;++y) memcpy(dst+y*pitch,dst,16);
            return true;
        }
        for (int i=0;i<8;++i) {
            if (!(mask&(1<<i))) {
                for (int y=0;y<rows;++y) t[y*8+i]=c[i]*4;
            } else if (rows==16) expand16<8,11>(c+i,t+i);
            else column(c+i,t+i);
        }
        for (int y=0;y<rows;++y) if (!expand16<1,18>(t+y*8,dst+y*pitch)) return false;
        return true;
    }
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    int acRun(const Code &ac,const quint32 *q,int *coeff) {
        quint32 columns=0;
        int k=1;
        // Keep the entropy state local for the common short AC codes.
        // Hand long codes, FF escapes and window boundaries to the
        // checked scalar reader with the exact current bit position.
        quint32 bits=word;
        int n=available,at=pos;
        const uchar *data=buf;
        int limit=marker?0:end-1;
        while (k<64) {
            // A short Huffman code and its magnitude can exceed Look.
            // Refill when 16 bits fit, without crossing an FF or window.
            if (n<=16 && at<limit) {
                const int hi=data[at],lo=data[at+1];
                if(hi!=255 && lo!=255) {
                    bits|=unsigned(hi*256+lo)<<(16-n);
                    at+=2;n+=16;
                }
            }
            const quint32 entry=ac.quick[bits>>(32-Look)];
            int val,skip;
            const int used=entry&31;
            // Bit 5 sets the fast range to 33..52. Every unmarked
            // symbol, including an empty table entry, fails by underflow.
            if (unsigned((entry&63u)-33u)<unsigned(n)) {
                const quint32 item=q[k++];
                quint32 encoded=entry;
                if (!(entry&8192u)) {
                    const int mask=entry>>16;
                    const int payload=(bits>>(32-used))&mask;
                    encoded=quint32(payload>(mask>>1) ? payload : payload-mask)<<16;
                }
                int scaled;
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
                __asm__("smultt %0, %1, %2" : "=r"(scaled) : "r"(encoded), "r"(item));
#else
                scaled=(int(encoded)>>16)*int(item>>16);
#endif
                columns|=item;
                coeff[uchar(item)]=scaled;
                bits<<=used;n-=used;
                continue;
            }
            if (unsigned(used-1)<unsigned(n)) { // 1..n, excluding empty entries
                if(entry&8192u) val=int(entry)>>16;
                else {
                    const int mask=entry>>16;
                    const int payload=(bits>>(32-used))&mask;
                    val=payload>(mask>>1) ? payload : payload-mask;
                }
                bits<<=used;n-=used;
                skip=(entry>>6)&15;
            } else {
                word=bits;available=n;pos=at;
                int decoded;
                skip=symbol(ac,decoded);
                if (skip<0) return -1;
                val=decoded;
                bits=word;n=available;at=pos;
                data=buf;limit=marker?0:end-1;
            }
            if (!(val|skip)) break;
            k+=skip;
            if (k>=64) return -1;
            const quint32 item=q[k];
            const int scaled=val*int(item>>16);
            if (scaled < -1100 || scaled>1100) return -1;
            columns|=item;
            coeff[uchar(item)]=scaled;
            ++k;
        }
        word=bits;available=n;pos=at;
        return (columns>>8)&255;
    }
    bool block(Plane &p,uchar *dst,int pitch,bool wideChroma=false) {
        const quint32 *q=quant[p.q];
        int delta;
        if (symbol(codes[0][p.dc],delta)!=0) return false;
        p.previous+=delta;
        const int dc=p.previous*int(q[0]>>16);
        if (dc < -1100 || dc>1100) return false;
        const Code &ac=codes[1][p.ac];
        // A complete EOB already in the reservoir needs no coefficient
        // clear or transform. A split code still takes the checked path.
        const quint32 eob=ac.quick[word>>(32-Look)];
        if ((eob&~31u)==8192u && int(eob&31u)<=available) {
            word<<=eob&31u;available-=int(eob&31u);
            if (wideChroma) flat16(dst,pitch,8*ry,dc); else solid(dst,pitch,dc);
            return true;
        }
        int coeff[64]={0},tmp[64];
        coeff[0]=dc;
        const int columns=acRun(ac,q,coeff);
        if (columns<0) return false;
        if (wideChroma) return expandChroma(coeff,columns,8*ry,dst,pitch);
        if (!columns) {
            // No vertical AC. The eight output rows are identical.
            if (!(coeff[1]|coeff[2]|coeff[3]|coeff[4]|coeff[5]|coeff[6]|coeff[7])) {
                solid(dst,pitch,dc);
            } else {
                transform<1,16>(coeff,tmp,1);
                for(int j=0;j<8;++j) dst[j]=uchar(clip(tmp[j]+128));
                const quint32 *first=reinterpret_cast<const quint32*>(dst);
                const quint32 left=first[0],right=first[1];
                for(int j=1;j<8;++j) {
                    quint32 *row=reinterpret_cast<quint32*>(dst+j*pitch);
                    row[0]=left;row[1]=right;
                }
            }
            return true;
        }
        for(int j=0;j<8;++j) {
            if (columns&(1<<j)) column(coeff+j,tmp+j);
            else for(int i=0;i<64;i+=8) tmp[i+j]=coeff[j]*4;
        }
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        // A column can produce a 17-bit intermediate only if
        // its first coefficient is also large. Preserve the scalar
        // path when the conservative 16-bit bound does not hold.
        const unsigned wide=(1024u+coeff[1])|(1024u+coeff[2])|(1024u+coeff[3])|
                            (1024u+coeff[5])|(1024u+coeff[6])|(1024u+coeff[7]);
        if (!(wide>>11)) {
            for(int i=0;i<8;++i) line(tmp+i*8,dst+i*pitch);
            return true;
        }
#endif
        for(int i=0;i<8;++i) {
            int row[8];
            transform<1,18>(tmp+i*8,row,1);
            for(int j=0;j<8;++j) dst[i*pitch+j]=uchar(clip(row[j]+128));
        }
        return true;
    }
    // Build two constant tables at compile time. Round the red and
    // blue offsets here, but only round green after adding both terms.
#define PCAM_TABLE4(F,x) F((x)),F((x)+1),F((x)+2),F((x)+3)
#define PCAM_TABLE16(F,x) PCAM_TABLE4(F,x),PCAM_TABLE4(F,x+4),PCAM_TABLE4(F,x+8),PCAM_TABLE4(F,x+12)
#define PCAM_TABLE64(F,x) PCAM_TABLE16(F,x),PCAM_TABLE16(F,x+16),PCAM_TABLE16(F,x+32),PCAM_TABLE16(F,x+48)
#define PCAM_TABLE256(F) PCAM_TABLE64(F,-128),PCAM_TABLE64(F,-64),PCAM_TABLE64(F,0),PCAM_TABLE64(F,64)
#define PCAM_U_ENTRY(x) (((116130*(x)+32768)>>16)*(1<<23)+((-11277*(x)+16384)&0x7fffff))
#define PCAM_V_ENTRY(x) (((91881*(x)+32768)>>16)*(1<<23)+((-23401*(x))&0x7fffff))
    static inline const int *blue() {
        static const int u[256]={PCAM_TABLE256(PCAM_U_ENTRY)};
        return u;
    }
    static inline const int *red() {
        static const int v[256]={PCAM_TABLE256(PCAM_V_ENTRY)};
        return v;
    }
    static inline QRgb rgb(int lum,int cb,int cr) {
        const int a=blue()[cb],b=red()[cr];
        // Sign-extend both 23-bit green terms. Leave seven fractional
        // bits in place for ARM's shifted add, with room for their sum.
        const int green=((int(quint32(a)<<9)>>2)+(int(quint32(b)<<9)>>2))>>22;
        return 0xff000000u|(quint32(clip(lum+(b>>23)))<<16)|
               (quint32(clip(lum+green))<<8)|quint32(clip(lum+(a>>23)));
    }
#undef PCAM_V_ENTRY
#undef PCAM_U_ENTRY
#undef PCAM_TABLE256
#undef PCAM_TABLE64
#undef PCAM_TABLE16
#undef PCAM_TABLE4

#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    static void colorTile(const quint32 tile[3][64],QRgb *first,int stride,int step,int runs,int length) {
        const uchar *l=reinterpret_cast<const uchar*>(tile[0]);
        const uchar *u=reinterpret_cast<const uchar*>(tile[1]);
        const uchar *v=reinterpret_cast<const uchar*>(tile[2]);
        const bool turn=step==16 || step==-16;
        for(int i=0;i<runs;++i) {
            QRgb *dst=first+i*stride;
            int k=(turn?i:i*16)-(step<0?(length-1)*step:0);
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
            // A run contains 1..16 pixels. Each plane occupies exactly
            // 256 bytes, and k addresses the first displayed sample.
            const uchar *src=l+k;
            int n=length,a,b,y,g,t;
            __asm__ volatile(
                "1: ldrb %3,[%0,#256]\n\t"
                "ldrb %4,[%0,#512]\n\t"
                "ldrb %5,[%0],%8\n\t"
                "ldr %3,[%9,%3,lsl #2]\n\t"
                "ldr %4,[%10,%4,lsl #2]\n\t"
                "subs %2,%2,#1\n\t"
                "mov %6,%3,lsl #9\n\t"
                "mov %7,%4,lsl #9\n\t"
                "mov %6,%6,asr #2\n\t"
                "add %6,%6,%7,asr #2\n\t"
                "add %3,%5,%3,asr #23\n\t"
                "add %4,%5,%4,asr #23\n\t"
                "add %6,%5,%6,asr #22\n\t"
                "usat %3,#8,%3\n\t"
                "usat %4,#8,%4\n\t"
                "usat %6,#8,%6\n\t"
                "orr %3,%3,#0xff000000\n\t"
                "orr %3,%3,%4,lsl #16\n\t"
                "orr %3,%3,%6,lsl #8\n\t"
                "str %3,[%1],#4\n\t"
                "bne 1b"
                : "+&r"(src), "+&r"(dst), "+&r"(n), "=&r"(a), "=&r"(b), "=&r"(y), "=&r"(g), "=&r"(t)
                : "r"(step), "r"(blue()), "r"(red())
                : "cc","memory");
#else
            for(int j=0;j<length;++j,k+=step)
                dst[j]=rgb(l[k],u[k],v[k]);
#endif
        }
    }
    bool pixels(QImage &result,int w,int h,int orientation) {
        const bool turn=orientation>=5;
        const bool fx=orientation==2 || orientation==3 || orientation==6 || orientation==7;
        const bool fy=orientation==3 || orientation==4 || orientation==7 || orientation==8;
        const int pitch=result.bytesPerLine()/4;
        const int dx=turn?(fy?-pitch:pitch):(fx?-1:1);
        const int dy=turn?(fx?-1:1):(fy?-pitch:pitch);
        QRgb *base=reinterpret_cast<QRgb*>(result.bits())+(fx?result.width()-1:0)+(fy?result.height()-1:0)*pitch;
        const int mw=8*rx, mh=8*ry;
        // All three components are now at the same resolution. Rotate in
        // the small, aligned MCU and write each RGB run in address order.
        // No full-width RGB band or second pass through the frame.
        quint32 tile[3][64];
        uchar *l=reinterpret_cast<uchar*>(tile[0]);
        uchar *u=reinterpret_cast<uchar*>(tile[1]);
        uchar *v=reinterpret_cast<uchar*>(tile[2]);
        const int step=turn ? (dy<0?-16:16) : (dx<0?-1:1);
        int left=interval,restart=0;
        for(int y=0;y<h;y+=mh) {
            if(stopped()) return false;
            const int rows=qMin(mh,h-y);
            for(int x=0;x<w;x+=mw) {
                if(interval && !left) {
                    if(!boundary(208+(restart++&7))) return false;
                    plane[0].previous=plane[1].previous=plane[2].previous=0;
                    left=interval;
                }
                --left;
                for(int i=0;i<mh;i+=8) for(int j=0;j<mw;j+=8)
                    if(!block(plane[0],l+i*16+j,16)) return false;
                if(!block(plane[1],u,16,rx==2) || !block(plane[2],v,16,rx==2)) return false;
                const int cols=qMin(mw,w-x);
                const int runs=turn?cols:rows, length=turn?rows:cols;
                QRgb *first=base+y*dy+x*dx-(step<0?length-1:0);
                colorTile(tile,first,turn?dx:dy,step,runs,length);
            }
#ifdef Q_OS_SYMBIAN
            // Offer only completed MCU rows, including any short final row.
            if (region && !pause.requested() && !(stop && int(*stop)))
                region->offer(result,orientation,y+rows);
#endif
        }
        return !stopped() && boundary(217);
    }
#ifdef Q_OS_SYMBIAN
    GalleryJpeg(RFs &fs,const TDesC &path,const QAtomicInt *flag,GalleryPause &hold)
        :buf(0),pos(0),end(0),marker(0),available(0),rx(0),ry(0),interval(0),word(0),input(fs,path),pause(hold),region(0),stop(flag) {
#else
    explicit GalleryJpeg(const QString &path,const QAtomicInt *flag)
        :pos(0),end(0),marker(0),available(0),rx(0),ry(0),interval(0),word(0),input(path),stop(flag) {
#endif
        review=0;
        memset(codes,0,sizeof(codes));memset(haveQ,0,sizeof(haveQ));
    }
    QImage read(int w,int h,int orientation) {
#ifdef Q_OS_SYMBIAN
        if (!review && !input.open()) return QImage();
#else
        if (!input.open(QIODevice::ReadOnly) || input.size()>32*1048576) return QImage();
#endif
        if (!header(w,h)) return QImage();
        const bool turn=orientation>=5;
        QImage result(turn?h:w,turn?w:h,QImage::Format_RGB32);
        if (result.isNull()) return QImage();
#ifdef Q_OS_SYMBIAN
        if (!review) pause.begin();
#endif
        const bool ok=pixels(result,w,h,orientation);
        return ok ? result : QImage();
    }
public:
#ifdef Q_OS_SYMBIAN
    // An immutable camera buffer, in sensor order. The writer keeps EXIF
    // separately. Do not turn the pixels here or reopen the pending file.
    static QImage capture(QIODevice &source,const QSize &size,const QAtomicInt *cancel) {
        if (size!=QSize(4000,3000) || source.pos()!=0 || (cancel && int(*cancel))) return QImage();
        try {
            RFs unused;
            GalleryPause idle;
            QScopedPointer<GalleryJpeg> job(new GalleryJpeg(unused,TPtrC(),cancel,idle));
            if (!job) return QImage();
            job->review=&source;
            const QImage image=job->read(size.width(),size.height(),1);
            if (job->pos!=job->end || source.pos()!=source.size() || job->stopped()) return QImage();
            return image;
        } catch (...) { return QImage(); }
    }
#endif
    // Unscaled Qt JPEG only. Qt 4 can silently synthesize grey rows when
    // it sees a *real* EOI too soon. Grey or a trailer merely triggers a
    // review of the same handle. Neither is itself evidence of corruption.
    static bool complete(QIODevice &source,const QImage &image,const QAtomicInt *cancel) {
        const qint64 after=source.pos();
        if (image.isNull() || !jpegReadEnded(source,after)) return false;
        const int w=image.width(),h=image.height();
        if (after==source.size()) {
            for (int x=w-1;x>=0 && x>=w-8;--x)
                if (image.pixel(x,h-1)!=qRgb(128,128,128)) return true;
        }
        if ((cancel && int(*cancel)) || !source.seek(0)) return false;
#ifdef Q_OS_SYMBIAN
        RFs unused;
        GalleryPause idle;
        QScopedPointer<GalleryJpeg> job(new GalleryJpeg(unused,TPtrC(),cancel,idle));
#else
        QScopedPointer<GalleryJpeg> job(new GalleryJpeg(QString(),cancel));
#endif
        if (!job) return false;
        job->review=&source;
        job->countScan(w,h);
        return job->marker!=EarlyEOI && !job->stopped() && source.seek(after);
    }
#ifdef Q_OS_SYMBIAN
    static QImage decode(RFs &fs,const TDesC &file,int w,int h,int orientation,
                         const QAtomicInt *stop,qint64 &waitMs,qint64 &bytes,GalleryPause &pause,PcamPhotoRegion *visible=0,
                         bool *noRetry=0) {
#else
    static QImage decode(const QString &file,int w,int h,int orientation,const QAtomicInt *stop) {
#endif
        if (w<1 || h<1 || w>8192 || h>8192 || qint64(w)*h>12000000 ||
            orientation<1 || orientation>8 || (stop && int(*stop))) return QImage();
        try {
#ifdef Q_OS_SYMBIAN
            QScopedPointer<GalleryJpeg> job(new GalleryJpeg(fs,file,stop,pause));
            if (job) {
                job->region=visible;
                QImage image=job->read(w,h,orientation);
                if (job->input.blocked) GLOG("GAL file read watchdog, abandon current request");
                if (noRetry && image.isNull())
                    *noRetry=job->input.blocked || job->marker==EarlyEOI || (job->end==0 && job->input.atEnd());
                waitMs=job->input.waitMs; bytes=job->input.bytes;
                return image;
            }
#else
            QScopedPointer<GalleryJpeg> job(new GalleryJpeg(file,stop));
            if (job) return job->read(w,h,orientation);
#endif
        } catch (...) {}
        return QImage();
    }
private:
    // After the required low frequencies, consume complete AC codes directly.
    // Reuse the checked scalar reader for rare codes and window boundaries.
    bool skipEighth(const Code &ac,const quint32 *q,int k) {
        quint32 bits=word;
        int n=available,at=pos;
        const uchar *data=buf;
        int limit=marker?0:end-1;
        while (k<64) {
            if (n<=16 && at<limit) {
                const int hi=data[at],lo=data[at+1];
                if (hi!=255 && lo!=255) {
                    bits|=unsigned(hi*256+lo)<<(16-n);
                    at+=2;n+=16;
                }
            }
            const quint32 e=ac.quick[bits>>(32-Look)];
            const int used=e&31;
            if ((e&32u) && used<=n) {
                bits<<=used;n-=used;
                k+=1+((e>>6)&15);
                continue;
            }
            if ((e&~31u)==8192u && used<=n) {
                bits<<=used;n-=used;
                k=64;break;
            }
            word=bits;available=n;pos=at;
            int val;
            const int run=symbol(ac,val);
            if (run<0) return false;
            if (!(val|run)) return true;
            k+=run;
            if (k>=64) return false;
            const int v=val*int(q[k++]>>16);
            if (v < -1100 || v>1100) return false;
            bits=word;n=available;at=pos;
            data=buf;limit=marker?0:end-1;
        }
        word=bits;available=n;pos=at;
        return k==64;
    }
    // Mark short AC codes which cannot exceed the full decoder's bounds.
    // This only changes the private tables of this thumbnail decoder.
    void prepareEighth() {
        for (int t=0;t<2;++t) {
            int weight=0;
            for (int i=0;i<3;++i) if (plane[i].ac==t) {
                const quint32 *q=quant[plane[i].q];
                for (int k=1;k<64;++k) weight=qMax(weight,int(q[k]>>16));
            }
            for (int j=0;j<(1<<Look);++j) {
                quint32 &e=codes[1][t].quick[j];
                const int v=(int(e)>>16)*weight;
                if (v && v>=-1100 && v<=1100) e|=32u;
            }
        }
    }
    // Decode an entire MCU into at most four pixels. A single DC sample
    // per 8x8 luminance block, but retain chroma detail at this same scale.
    bool eighthComponent(Plane &p,int nx,int ny,int *out) {
        const quint32 *q=quant[p.q];
        int delta;
        if (symbol(codes[0][p.dc],delta)!=0) return false;
        p.previous+=delta;
        const int dc=p.previous*int(q[0]>>16);
        if (dc < -1100 || dc>1100) return false;
        const Code &ac=codes[1][p.ac];
        const int mid=dc+1028;
        if (nx==1) {
            out[0]=clip(mid>>3);
            return skipEighth(ac,q,1);
        }
        int dx=0,dy=0,dxy=0;
        int k=1;
        while (k<=(ny==2?4:1)) {
            int value;
            const int run=symbol(ac,value);
            if (run<0) return false;
            if (!(run|value)) { k=64;break; }
            k+=run;
            const int v=value*int(q[k]>>16);
            if (v < -1100 || v>1100) return false;
            if (k==1) dx=v;
            if (ny==2 && k==2) dy=v;
            if (ny==2 && k==4) dxy=v;
            ++k;
        }
        if (k<64 && !skipEighth(ac,q,k)) return false;
        out[0]=clip((mid+dy+dx+dxy)>>3);
        if (nx==2) out[1]=clip((mid+dy-dx-dxy)>>3);
        if (ny==2) {
            out[2]=clip((mid-dy+dx-dxy)>>3);
            out[3]=clip((mid-dy-dx+dxy)>>3);
        }
        return true;
    }
    QImage readEighth(int w,int h) {
#ifdef Q_OS_SYMBIAN
        if (!input.open()) return QImage();
#else
        if (!input.open(QIODevice::ReadOnly) || input.size()>32*1048576) return QImage();
#endif
        if (!header(w,h) || stopped()) return QImage();
        prepareEighth();
        const int width=(w+7)/8,height=(h+7)/8;
        QImage result(width,height,QImage::Format_RGB32);
        if (result.isNull()) return QImage();
        QRgb *line=reinterpret_cast<QRgb*>(result.bits());
        const int stride=result.bytesPerLine()/4;
        int left=interval,restart=0;
        for (int y=0;y<height;y+=ry) {
            if (stopped()) return QImage();
            for (int x=0;x<width;x+=rx) {
                if (interval && !left) {
                    if (!boundary(208+(restart++&7))) return QImage();
                    plane[0].previous=plane[1].previous=plane[2].previous=0;
                    left=interval;
                }
                --left;
                int l[4],u[4],v[4];
                for (int i=0;i<rx*ry;++i)
                    if (!eighthComponent(plane[0],1,1,l+i)) return QImage();
                if (!eighthComponent(plane[1],rx,ry,u) || !eighthComponent(plane[2],rx,ry,v))
                    return QImage();
                for (int j=0;j<ry && y+j<height;++j)
                    for (int i=0;i<rx && x+i<width;++i) {
                        const int k=j*rx+i;
                        line[(y+j)*stride+x+i]=rgb(l[k],u[k],v[k]);
                    }
            }
        }
        return boundary(217) && !stopped() ? result : QImage();
    }
public:
    // Restrict to exact eighths. For other edges Qt may select another
    // reduction factor and resample, so leave them on the fallback path.
    // w and h are the raw SOF dimensions. Output is unrotated and never
    // published until all restart intervals and the final EOI have passed.
    static QImage thumbnail(const QString &path,int w,int h,const QAtomicInt *stop) {
        if (w<1 || h<1 || w>8192 || h>8192 || qint64(w)*h>12000000 ||
            ((w|h)&7) || path.isEmpty() || (stop && int(*stop))) return QImage();
        try {
#ifdef Q_OS_SYMBIAN
            QString native=path;
            native.replace('/','\\');
            const TPtrC file((const TText*)native.utf16());
            GalleryPause idle;
            struct Session {
                RFs fs;
                ~Session() { fs.Close(); }
            } session;
            if (session.fs.Connect()!=KErrNone) return QImage();
            QScopedPointer<GalleryJpeg> job(new GalleryJpeg(session.fs,file,stop,idle));
#else
            QScopedPointer<GalleryJpeg> job(new GalleryJpeg(path,stop));
#endif
            if (job) return job->readEighth(w,h);
        } catch (...) {}
        return QImage();
    }
};
#endif
