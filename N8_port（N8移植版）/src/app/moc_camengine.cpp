/****************************************************************************
** Meta object code from reading C++ file 'camengine.h'
**
** Created: Fri Dec 25 15:52:51 2026
**      by: The Qt Meta Object Compiler version 62 (Qt 4.7.4)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "camengine.h"
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'camengine.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 62
#error "This file was generated using the moc from 4.7.4. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
static const uint qt_meta_data_CamEngine[] = {

 // content:
       5,       // revision
       0,       // classname
       0,    0, // classinfo
      31,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
      12,       // signalCount

 // signals: signature, parameters, type, tag, flags
      17,   11,   10,   10, 0x05,
      43,   35,   10,   10, 0x05,
      89,   65,   10,   10, 0x05,
     126,  108,   10,   10, 0x05,
     244,  147,   10,   10, 0x05,
     323,  319,   10,   10, 0x05,
     374,  342,   10,   10, 0x05,
     404,  398,   10,   10, 0x05,
     436,  423,   10,   10, 0x05,
     471,  453,   10,   10, 0x05,
     511,  501,   10,   10, 0x05,
     574,  548,   10,   10, 0x05,

 // slots: signature, parameters, type, tag, flags
     625,  612,   10,   10, 0x0a,
     672,  661,   10,   10, 0x2a,
     709,  700,   10,   10, 0x2a,
     740,  733,   10,   10, 0x2a,
     765,  760,   10,   10, 0x2a,
     784,  781,   10,   10, 0x2a,
     803,  796,   10,   10, 0x08,
     818,   10,   10,   10, 0x08,
     834,   10,   10,   10, 0x08,
     848,   10,   10,   10, 0x08,
     867,   10,   10,   10, 0x08,
     884,   10,   10,   10, 0x08,
     913,   10,   10,   10, 0x08,
     952,  928,   10,   10, 0x08,
     994,  796,   10,   10, 0x08,
    1006,   10,   10,   10, 0x08,
    1018,  796,   10,   10, 0x08,
    1035,   10,   10,   10, 0x08,
    1046,   10,   10,   10, 0x08,

       0        // eod
};

static const char qt_meta_stringdata_CamEngine[] = {
    "CamEngine\0\0state\0stateChanged(int)\0"
    "attempt\0afAttemptChanged(int)\0"
    "focusMode,focusDistance\0focusInfo(int,int)\0"
    "requested,applied\0zoomApplied(int,int)\0"
    "sizes,isoRates,evSteps,maxZoom,flash,wb,scene,focusRanges,focusModes,a"
    "fLightSup,capSize,vfDirect\0"
    "readyInfo(QString,QString,QString,int,int,int,int,int,int,int,QString,"
    "int)\0"
    "err\0errorText(QString)\0"
    "hasAf,ndAvail,adjMask,capsKnown\0"
    "n8Caps(int,int,int,int)\0frame\0"
    "frameReady(QImage)\0ok,attemptId\0"
    "afDone(bool,int)\0path,bytes,err,ms\0"
    "captured(QString,int,int,int)\0path,jpeg\0"
    "imageBufferReady(QString,QByteArray)\0"
    "jpeg,exifOrientation,path\0"
    "snapshotReady(QByteArray,int,QString)\0"
    "op,a,b,c,d,s\0camCmd(int,int,int,int,int,QString)\0"
    "op,a,b,c,d\0camCmd(int,int,int,int,int)\0"
    "op,a,b,c\0camCmd(int,int,int,int)\0"
    "op,a,b\0camCmd(int,int,int)\0op,a\0"
    "camCmd(int,int)\0op\0camCmd(int)\0serial\0"
    "onPowered(int)\0onOpenTimeout()\0"
    "onAfTimeout()\0onCaptureTimeout()\0"
    "onWriteTimeout()\0rebuildAfterCaptureTimeout()\0"
    "afterCapture()\0serial,path,bytes,rc,ms\0"
    "onCaptureWritten(int,QString,int,int,int)\0"
    "onLost(int)\0onVfWatch()\0onAsyncFail(int)\0"
    "onVfGate()\0onVfGateRestart()\0"
};

const QMetaObject CamEngine::staticMetaObject = {
    { &QObject::staticMetaObject, qt_meta_stringdata_CamEngine,
      qt_meta_data_CamEngine, 0 }
};

#ifdef Q_NO_DATA_RELOCATION
const QMetaObject &CamEngine::getStaticMetaObject() { return staticMetaObject; }
#endif //Q_NO_DATA_RELOCATION

const QMetaObject *CamEngine::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->metaObject : &staticMetaObject;
}

void *CamEngine::qt_metacast(const char *_clname)
{
    if (!_clname) return 0;
    if (!strcmp(_clname, qt_meta_stringdata_CamEngine))
        return static_cast<void*>(const_cast< CamEngine*>(this));
    return QObject::qt_metacast(_clname);
}

int CamEngine::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: stateChanged((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 1: afAttemptChanged((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 2: focusInfo((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 3: zoomApplied((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 4: readyInfo((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< const QString(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5])),(*reinterpret_cast< int(*)>(_a[6])),(*reinterpret_cast< int(*)>(_a[7])),(*reinterpret_cast< int(*)>(_a[8])),(*reinterpret_cast< int(*)>(_a[9])),(*reinterpret_cast< int(*)>(_a[10])),(*reinterpret_cast< const QString(*)>(_a[11])),(*reinterpret_cast< int(*)>(_a[12]))); break;
        case 5: errorText((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 6: n8Caps((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4]))); break;
        case 7: frameReady((*reinterpret_cast< const QImage(*)>(_a[1]))); break;
        case 8: afDone((*reinterpret_cast< bool(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 9: captured((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4]))); break;
        case 10: imageBufferReady((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QByteArray(*)>(_a[2]))); break;
        case 11: snapshotReady((*reinterpret_cast< const QByteArray(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< const QString(*)>(_a[3]))); break;
        case 12: camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5])),(*reinterpret_cast< const QString(*)>(_a[6]))); break;
        case 13: camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5]))); break;
        case 14: camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4]))); break;
        case 15: camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3]))); break;
        case 16: camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 17: camCmd((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 18: onPowered((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 19: onOpenTimeout(); break;
        case 20: onAfTimeout(); break;
        case 21: onCaptureTimeout(); break;
        case 22: onWriteTimeout(); break;
        case 23: rebuildAfterCaptureTimeout(); break;
        case 24: afterCapture(); break;
        case 25: onCaptureWritten((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5]))); break;
        case 26: onLost((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 27: onVfWatch(); break;
        case 28: onAsyncFail((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 29: onVfGate(); break;
        case 30: onVfGateRestart(); break;
        default: ;
        }
        _id -= 31;
    }
    return _id;
}

// SIGNAL 0
void CamEngine::stateChanged(int _t1)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 0, _a);
}

// SIGNAL 1
void CamEngine::afAttemptChanged(int _t1)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 1, _a);
}

// SIGNAL 2
void CamEngine::focusInfo(int _t1, int _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 2, _a);
}

// SIGNAL 3
void CamEngine::zoomApplied(int _t1, int _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 3, _a);
}

// SIGNAL 4
void CamEngine::readyInfo(const QString & _t1, const QString & _t2, const QString & _t3, int _t4, int _t5, int _t6, int _t7, int _t8, int _t9, int _t10, const QString & _t11, int _t12)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)), const_cast<void*>(reinterpret_cast<const void*>(&_t4)), const_cast<void*>(reinterpret_cast<const void*>(&_t5)), const_cast<void*>(reinterpret_cast<const void*>(&_t6)), const_cast<void*>(reinterpret_cast<const void*>(&_t7)), const_cast<void*>(reinterpret_cast<const void*>(&_t8)), const_cast<void*>(reinterpret_cast<const void*>(&_t9)), const_cast<void*>(reinterpret_cast<const void*>(&_t10)), const_cast<void*>(reinterpret_cast<const void*>(&_t11)), const_cast<void*>(reinterpret_cast<const void*>(&_t12)) };
    QMetaObject::activate(this, &staticMetaObject, 4, _a);
}

// SIGNAL 5
void CamEngine::errorText(const QString & _t1)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 5, _a);
}

// SIGNAL 6
void CamEngine::n8Caps(int _t1, int _t2, int _t3, int _t4)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)), const_cast<void*>(reinterpret_cast<const void*>(&_t4)) };
    QMetaObject::activate(this, &staticMetaObject, 6, _a);
}

// SIGNAL 7
void CamEngine::frameReady(const QImage & _t1)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 7, _a);
}

// SIGNAL 8
void CamEngine::afDone(bool _t1, int _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 8, _a);
}

// SIGNAL 9
void CamEngine::captured(const QString & _t1, int _t2, int _t3, int _t4)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)), const_cast<void*>(reinterpret_cast<const void*>(&_t4)) };
    QMetaObject::activate(this, &staticMetaObject, 9, _a);
}

// SIGNAL 10
void CamEngine::imageBufferReady(const QString & _t1, const QByteArray & _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 10, _a);
}

// SIGNAL 11
void CamEngine::snapshotReady(const QByteArray & _t1, int _t2, const QString & _t3)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)) };
    QMetaObject::activate(this, &staticMetaObject, 11, _a);
}
QT_END_MOC_NAMESPACE
