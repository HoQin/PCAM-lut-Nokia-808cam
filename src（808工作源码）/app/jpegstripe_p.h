#ifndef PCAM_JPEGSTRIPE_P_H
#define PCAM_JPEGSTRIPE_P_H
// 808 camera-sized RGB32 frames only. The active Qt plugin supplies the
// exact JFIF header, tables and an independent small-image check on each run.
// No image-sized intermediate. All scratch memory belongs to the worker.
class PcamStripeEncoder
{
    struct Quant { unsigned half,recip; int k; };
    struct Book { unsigned bits[256]; };
    Quant q[2][64];
    Book code[4];
    int block[6][64];
    int chromaPlane[2][256],rows16[128];
    int pred[3];
    // Keep the allocation unchanged. Flush at 8192; one maximal MCU needs
    // <2600 bytes with stuffing, plus at most two tail bytes and EOI.
    uchar staging[11264];
    unsigned shortAC[2][128];
    unsigned word;
    int count,used,sof;
    QIODevice *sink;
    bool valid;
    bool started;
    typedef bool (*Cancel)(QIODevice*);

    static unsigned get16(const uchar *p) { return unsigned(p[0])*256+p[1]; }
    static void set16(uchar *p,int v) { p[0]=uchar(v>>8);p[1]=uchar(v); }
    // Only the sequential 8-bit 4:2:0 format with a single interleaved scan.
    int tables(const QByteArray &reference) {
        static const uchar order[64]={
             0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
            12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
            35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
            58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
        const uchar *p=reinterpret_cast<const uchar*>(reference.constData());
        const int n=reference.size();
        if (n<64 || get16(p)!=0xffd8) return 0;
        memset(code,0,sizeof(code)); sof=0;
        int mask=0;
        for (int at=2;at<n-4;) {
            const unsigned tag=get16(p+at), len=get16(p+at+2);
            if (len<2 || int(len)>n-at-2) return 0;
            const uchar *a=p+at+4;
            if (tag==0xffdb) {
                if (len!=67 || a[0]>1) return 0;
                mask|=1<<a[0];
                for (int i=0;i<64;i++) {
                    const unsigned d=unsigned(a[i+1])*8;
                    if (!d) return 0;
                    Quant &v=q[a[0]][i];
                    v.k=order[i]; v.half=d/2; v.recip=0xffffffffu/d+1;
                }
            } else if (tag==0xffc4) {
                if (len<19 || (a[0]&~0x11)) return 0;
                const int slot=(a[0]&1)*2+(a[0]>>4);
                mask|=4<<slot;
                unsigned bits=0,index=17;
                for (int size=1;size<=16;size++) {
                    bits*=2;
                    for (int j=0;j<a[size];j++,bits++) {
                        if (index>=len-2 || bits>=(1u<<size)) return 0;
                        code[slot].bits[a[index++]]=(bits<<5)|size;
                    }
                }
                if (index!=len-2) return 0;
            } else if (tag==0xffc0) {
                static const uchar layout[]={3,1,34,0,2,17,1,3,17,1};
                if (sof || len!=17 || a[0]!=8 || memcmp(a+5,layout,10)) return 0;
                sof=at+5;
            } else if (tag==0xffda) {
                static const uchar scan[]={3,1,0,2,17,3,17,0,63,0};
                if (!sof || mask!=63 || len!=12 || memcmp(a,scan,10)) return 0;
                return at+2+len;
            } else if (tag!=0xffe0) return 0;
            at+=2+len;
        }
        return 0;
    }
    // The 16-sample DC range is [-8192,8128]. Differences
    // of pairs fit signed halves (absolute value <=32640). Each
    // operand in the second pass combines at most four such values.
    template<int A,int B> static inline int dot(int a,int b,int sum) {
#if defined(__GNUC__) && defined(__arm__) && defined(__ARM_ARCH_6__) && !defined(__thumb__)
        const unsigned weights=(unsigned(A)&65535u)|(unsigned(B)<<16);
        int pair,x;
        __asm__("pkhbt %0, %1, %2, lsl #16" : "=r"(pair) : "r"(a), "r"(b));
        __asm__("smlad %0, %1, %2, %3" : "=r"(x) : "r"(pair), "r"(weights), "r"(sum) : "cc");
        return x;
#else
        return A*a+B*b+sum;
#endif
    }
    // Keep each row/column kernel separate. GCCE otherwise unrolls
    // the outer loops and spills the entropy writer state to the stack.
    // Exact 13-fractional-bit cosine basis after combining the four odd
    // rotations into a matrix. Keep each pass's rounding (including negatives).
    template<int step,int shift>
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    static void line(int *s) {
        const int a=s[0]+s[7*step], b=s[step]+s[6*step], c=s[2*step]+s[5*step], d=s[3*step]+s[4*step];
        const int u=s[0]-s[7*step], v=s[step]-s[6*step], w=s[2*step]-s[5*step], z=s[3*step]-s[4*step];
        const int r=1<<(shift-1);
        const int p=a-d,t=b-c;
        s[0]=shift==11?(a+b+c+d)*4:((a+b+c+d+2)>>2);
        s[4*step]=shift==11?(a+d-b-c)*4:((a+d-b-c+2)>>2);
        s[2*step]=dot<10703,4433>(p,t,r)>>shift;
        s[6*step]=dot<4433,-10704>(p,t,r)>>shift;
        s[step]=dot<6437,2260>(w,z,dot<11363,9633>(u,v,r))>>shift;
        s[3*step]=dot<-11362,-6436>(w,z,dot<9633,-2259>(u,v,r))>>shift;
        s[5*step]=dot<2261,9633>(w,z,dot<6437,-11362>(u,v,r))>>shift;
        s[7*step]=dot<9633,-11363>(w,z,dot<2260,-6436>(u,v,r))>>shift;
    }
    // The Qt 4.8 encoder keeps full chroma until the scaled 16-to-8 DCT.
    // Reducing the chroma plane by box filtering here changes the JPEG.
    template<int step,int shift>
#if defined(__GNUC__)
    __attribute__((noinline))
#endif
    static void lowPass(const int *s,int *out) {
        const int a=s[0]+s[15*step],b=s[step]+s[14*step],c=s[2*step]+s[13*step],d=s[3*step]+s[12*step];
        const int e=s[4*step]+s[11*step],f=s[5*step]+s[10*step],g=s[6*step]+s[9*step],h=s[7*step]+s[8*step];
        const int p=a-h,t=b-g,u=c-f,v=d-e;
        const int r=1<<(shift-1);
        const int dc=a+b+c+d+e+f+g+h;
        out[0]=shift==11?dc*4:((dc+8)>>4);
        out[2*step]=dot<6436,2260>(u,v,dot<11363,9633>(p,t,r))>>shift;
        out[4*step]=(10703*(a+h-d-e)+4433*(b+g-c-f)+r)>>shift;
        out[6*step]=dot<-11363,-6437>(u,v,dot<9633,-2260>(p,t,r))>>shift;
        const int j=s[0]-s[15*step],k=s[step]-s[14*step],l=s[2*step]-s[13*step],m=s[3*step]-s[12*step];
        const int n=s[4*step]-s[11*step],o=s[5*step]-s[10*step],x=s[6*step]-s[9*step],z=s[7*step]-s[8*step];
        out[step]=dot<3363,1135>(x,z,dot<7350,5461>(n,o,dot<10217,8956>(l,m,dot<11529,11086>(j,k,r))))>>shift;
        out[3*step]=dot<-8956,-3363>(x,z,dot<-10217,-11529>(n,o,dot<1136,-5461>(l,m,dot<11086,7350>(j,k,r))))>>shift;
        out[5*step]=dot<11529,5461>(x,z,dot<-3363,7350>(n,o,dot<-8955,-11086>(l,m,dot<10217,1136>(j,k,r))))>>shift;
        out[7*step]=dot<-10217,-7350>(x,z,dot<11530,3363>(n,o,dot<-11086,1137>(l,m,dot<8956,-5461>(j,k,r))))>>shift;
    }
    static inline int ycc(QRgb rgb,int &cb,int &cr) {
        const int g=int((rgb>>8)&255),u=int((rgb>>16)&255)-g,v=int(rgb&255)-g;
        cb=dot<-11059,-32768>(u,-v,32767)>>16;
        cr=dot<-5329,-32768>(v,-u,32767)>>16;
        return g-128+(dot<19595,7471>(u,v,32768)>>16);
    }
    inline void emitByte(unsigned b) {
        staging[used++]=uchar(b);
        if (uchar(b)==255) staging[used++]=0;
    }
    // Each input is <=16 bits. Keep 0..15 pending bits, so the
    // accumulator never exceeds 31 valid bits. Stuff FF on either byte.
    inline void put(unsigned bits,int n) {
        word=(word<<n)|bits; count+=n;
        if (count>=16) {
            count-=16;
            const unsigned pair=word>>count;
            emitByte(pair>>8);
            emitByte(pair);
        }
    }
    inline void symbol(unsigned h) {
        if (!h) valid=false;
        put(h>>5,h&31);
    }
    static inline int width(unsigned n) {
#ifdef __GNUC__
        return 32-__builtin_clz(n);
#else
        int b=0;while(n){n>>=1;++b;}return b;
#endif
    }
    inline void amplitude(const Book &b,int run,int v) {
        const unsigned mag=unsigned(v<0?-v:v);
        const int n=width(mag);
        if (n>11) {valid=false;return;}
        const unsigned bits=v<0?((1u<<n)-1)-mag:mag;
        const unsigned h=b.bits[run*16+n];
        if (!h) {valid=false;return;}
        const int len=(h&31)+n;
        if (len<=16) put(((h>>5)<<n)|bits,len);
        else { symbol(h);put(bits,n); }
    }
    static inline unsigned divide(unsigned n,unsigned reciprocal) {
        // Exact for all JPEG coefficients: n*d < 2^32. ARMv6 uses UMULL.
        return unsigned((quint64(n)*reciprocal)>>32);
    }
    template<bool ones> void writeBlock(int num,int channel) {
        int *s=block[num];
        const int chroma=channel!=0;
        if (channel==0) {
            for (int i=0;i<64;i+=8) line<1,11>(s+i);
            for (int i=0;i<8;i++) line<8,15>(s+i);
        } else {
            for (int i=0;i<16;i++) lowPass<1,11>(chromaPlane[channel-1]+16*i,rows16+8*i);
            for (int i=0;i<8;i++) lowPass<8,17>(rows16+i,s+i);
        }
        const Quant *table=q[chroma];
        const Book &dc=code[2*chroma], &ac=code[2*chroma+1];
        const unsigned a=unsigned(s[0]<0?-s[0]:s[0])+table[0].half;
        const int coeff=ones ? int(a>>3) : int(divide(a,table[0].recip));
        const int value=s[0]<0?-coeff:coeff;
        const int diff=value-pred[channel];pred[channel]=value;
        if (diff) amplitude(dc,0,diff);
        else symbol(dc.bits[0]);
        int zeros=0;
        // Keep the common run=0 case in registers. Synchronize only for
        // uncommon symbols and once at the end of the block.
        unsigned bits=word;
        int available=count;
        uchar *dst=staging+used;
        const unsigned *fast=shortAC[chroma]+64;
        for (int i=1;i<64;i++) {
            const Quant &v=table[i];
            const int x=s[v.k];
            int value;
            if (ones) {
                value=(x+4+(x>>31))>>3;
                if (!value) { ++zeros;continue; }
            } else {
                const unsigned m=unsigned(x<0?-x:x);
                if (m<v.half) { ++zeros; continue; }
                const int amount=int(divide(m+v.half,v.recip));
                value=x<0?-amount:amount;
            }
            if (unsigned(value+63)<127u && !zeros) {
                const unsigned h=fast[value];
                const unsigned n=h&31;
                bits=(bits<<n)|(h>>5);
                available+=n;
                if (available>=16) {
                    available-=16;
                    const unsigned pair=bits>>available;
                    *dst++=uchar(pair>>8);if (uchar(pair>>8)==255)*dst++=0;
                    *dst++=uchar(pair);if(uchar(pair)==255)*dst++=0;
                }
            } else {
                word=bits;count=available;used=dst-staging;
                while (zeros>=16) {symbol(ac.bits[240]);zeros-=16;}
                amplitude(ac,zeros,value);
                bits=word;available=count;dst=staging+used;
                zeros=0;
            }
        }
        word=bits;count=available;used=dst-staging;
        if (zeros) symbol(ac.bits[0]);
    }
    bool flush() {
        if (!valid || (used && sink->write(reinterpret_cast<const char*>(staging),used)!=used)) return false;
        used=0;return true;
    }
    template<bool ones> bool scan(const QImage &img,QIODevice &output,Cancel cancelled=0) {
        word=0; used=count=0; valid=true;sink=&output;
        memset(pred,0,sizeof(pred));
        const int stride=img.bytesPerLine()/4;
        for (int top=0;top<img.height();top+=16) {
            if (cancelled && cancelled(&output)) return false;
            const QRgb *start=reinterpret_cast<const QRgb*>(img.constScanLine(top));
            const int rows=qMin(16,img.height()-top);
            for (int col=0;col<img.width();col+=16) {
                // Worst MCU: 6*64*(16+11) bits plus stuffing < 2600 bytes.
                if (used>=8192 && !flush()) return false;
                for (int y=0;y<rows;y++) {
                    const QRgb *row=start+stride*y+col;
                    int *cb=chromaPlane[0]+y*16,*cr=chromaPlane[1]+y*16;
                    for (int part=0;part<2;part++) {
                        int *lum=block[(y/8)*2+part]+(y&7)*8;
                        for (int x=0;x<8;x++) lum[x]=ycc(row[x],cb[x],cr[x]);
                        row+=8;cb+=8;cr+=8;
                    }
                }
                writeBlock<ones>(0,0); writeBlock<ones>(1,0);
                if (rows==16) {writeBlock<ones>(2,0);writeBlock<ones>(3,0);}
                else {
                    for (int i=0;i<2;i++) {symbol(code[0].bits[0]);symbol(code[1].bits[0]);}
                    for (int k=0;k<2;k++)
                        for (int i=128;i<256;i++)chromaPlane[k][i]=chromaPlane[k][112+(i&15)];
                }
                writeBlock<ones>(4,1);writeBlock<ones>(5,2);
            }
        }
        if (count>=8) { count-=8; emitByte(word>>count); }
        if (count) emitByte((word<<(8-count)) | ((1u<<(8-count))-1));
        staging[used++]=255;staging[used++]=217;
        return flush();
    }
public:
    PcamStripeEncoder() : started(false) {}
    bool began() const {return started;}
    static bool accepts(const QImage &img,int quality) {
        return !img.isNull() && (quality==80 || quality==90 || quality==100) &&
             (img.format()==QImage::Format_RGB32 || img.format()==QImage::Format_ARGB32) &&
             !(img.bytesPerLine()&3) && !(img.width()&15) && !(img.height()&7) && img.width()<=65500 && img.height()<=65500 &&
             qint64(img.width())*img.height()<=12000000;
    }
    static bool preferred(const QImage &img,int quality) {
        if (!accepts(img,quality) || img.width()<256 || img.height()<256) return false;
        if (quality==100) return true;
        // Flat images spend very little time in coefficient coding. Keep the
        // plugin when sampled neighbouring luminance differences average < 3.
        int sum=0;
        for (int y=1;y<=16;++y) {
            const QRgb *line=reinterpret_cast<const QRgb*>(img.constScanLine(y*img.height()/17));
            for (int x=1;x<=16;++x) {
                const int i=x*img.width()/17;
                sum+=qAbs(qGray(line[i])-qGray(line[i+1]));
            }
        }
        return sum>=3*256;
    }
    bool encode(const QImage &img,int quality,QIODevice &out,Cancel cancelled=0) {
        started=false;
        if (!accepts(img,quality) || (cancelled && cancelled(&out))) return false;
        QImage sample(48,40,QImage::Format_RGB32);
        if (sample.isNull()) return false;
        sample.setDotsPerMeterX(img.dotsPerMeterX());sample.setDotsPerMeterY(img.dotsPerMeterY());
        unsigned seed=0x13579u;
        for (int y=0;y<sample.height();y++) {
            QRgb *p=reinterpret_cast<QRgb*>(sample.scanLine(y));
            for (int x=0;x<sample.width();x++) {
                seed=seed*1664525u+1013904223u;
                p[x]=0xff000000u|(seed>>8);
            }
        }
        QByteArray qt,mine;
        QBuffer ref(&qt),test(&mine);
        if (!ref.open(QIODevice::WriteOnly) || !sample.save(&ref,"JPG",quality)) return false;
        const int header=tables(qt);
        if (!header || !test.open(QIODevice::WriteOnly)) return false;
        // A non-zero AC coefficient immediately after the previous one
        // uses run=0. Cache both signs of the common categories 1..6.
        // Unusual custom tables with a combined width over 16 use Qt.
        // These codes come from the actual plugin and are self-tested below.
        for (int table=0;table<2;table++) {
            const Book &ac=code[2*table+1];
            for (int a=1;a<64;a++) {
                const int n=width(a);
                const unsigned h=ac.bits[n];
                if (!h) return false;
                const unsigned prefix=(h>>5)<<n, len=(h&31)+n;
                if (len>16) return false;
                shortAC[table][64+a]=((prefix|a)<<5)|len;
                shortAC[table][64-a]=((prefix|((1u<<n)-1-a))<<5)|len;
            }
        }
        bool ones=quality==100;
        if (ones) for (int k=0;k<64;k++) if (q[0][k].half!=4||q[1][k].half!=4) ones=false;
        if (!(ones?scan<true>(sample,test):scan<false>(sample,test)) || mine!=qt.mid(header)) return false;
        if (cancelled && cancelled(&out)) return false;
        uchar *p=reinterpret_cast<uchar*>(qt.data());
        set16(p+sof,img.height());set16(p+sof+2,img.width());
        started=true;
        if (out.write(qt.constData(),header)!=header) return false;
        return ones?scan<true>(img,out,cancelled):scan<false>(img,out,cancelled);
    }
};
#endif
