/****************************************************************************
** Meta object code from reading C++ file 'camengine.h'
**
** Created: Fri Dec 25 15:52:20 2026
**      by: The Qt Meta Object Compiler version 63 (Qt 4.8.1)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "camengine.h"
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'camengine.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 63
#error "This file was generated using the moc from 4.8.1. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

QT_BEGIN_MOC_NAMESPACE
static const uint qt_meta_data_CamEngine[] = {

 // content:
       6,       // revision
       0,       // classname
       0,    0, // classinfo
      30,   14, // methods
       0,    0, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
      11,       // signalCount

 // signals: signature, parameters, type, tag, flags
      17,   11,   10,   10, 0x05,
      43,   35,   10,   10, 0x05,
      89,   65,   10,   10, 0x05,
     126,  108,   10,   10, 0x05,
     244,  147,   10,   10, 0x05,
     323,  319,   10,   10, 0x05,
     348,  342,   10,   10, 0x05,
     380,  367,   10,   10, 0x05,
     415,  397,   10,   10, 0x05,
     455,  445,   10,   10, 0x05,
     518,  492,   10,   10, 0x05,

 // slots: signature, parameters, type, tag, flags
     569,  556,   10,   10, 0x0a,
     616,  605,   10,   10, 0x2a,
     653,  644,   10,   10, 0x2a,
     684,  677,   10,   10, 0x2a,
     709,  704,   10,   10, 0x2a,
     728,  725,   10,   10, 0x2a,
     747,  740,   10,   10, 0x08,
     762,   10,   10,   10, 0x08,
     778,   10,   10,   10, 0x08,
     792,   10,   10,   10, 0x08,
     811,   10,   10,   10, 0x08,
     828,   10,   10,   10, 0x08,
     857,   10,   10,   10, 0x08,
     896,  872,   10,   10, 0x08,
     938,  740,   10,   10, 0x08,
     950,   10,   10,   10, 0x08,
     962,  740,   10,   10, 0x08,
     979,   10,   10,   10, 0x08,
     990,   10,   10,   10, 0x08,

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
    "err\0errorText(QString)\0frame\0"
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

void CamEngine::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        Q_ASSERT(staticMetaObject.cast(_o));
        CamEngine *_t = static_cast<CamEngine *>(_o);
        switch (_id) {
        case 0: _t->stateChanged((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 1: _t->afAttemptChanged((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 2: _t->focusInfo((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 3: _t->zoomApplied((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 4: _t->readyInfo((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< const QString(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5])),(*reinterpret_cast< int(*)>(_a[6])),(*reinterpret_cast< int(*)>(_a[7])),(*reinterpret_cast< int(*)>(_a[8])),(*reinterpret_cast< int(*)>(_a[9])),(*reinterpret_cast< int(*)>(_a[10])),(*reinterpret_cast< const QString(*)>(_a[11])),(*reinterpret_cast< int(*)>(_a[12]))); break;
        case 5: _t->errorText((*reinterpret_cast< const QString(*)>(_a[1]))); break;
        case 6: _t->frameReady((*reinterpret_cast< const QImage(*)>(_a[1]))); break;
        case 7: _t->afDone((*reinterpret_cast< bool(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 8: _t->captured((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4]))); break;
        case 9: _t->imageBufferReady((*reinterpret_cast< const QString(*)>(_a[1])),(*reinterpret_cast< const QByteArray(*)>(_a[2]))); break;
        case 10: _t->snapshotReady((*reinterpret_cast< const QByteArray(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< const QString(*)>(_a[3]))); break;
        case 11: _t->camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5])),(*reinterpret_cast< const QString(*)>(_a[6]))); break;
        case 12: _t->camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5]))); break;
        case 13: _t->camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4]))); break;
        case 14: _t->camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3]))); break;
        case 15: _t->camCmd((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< int(*)>(_a[2]))); break;
        case 16: _t->camCmd((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 17: _t->onPowered((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 18: _t->onOpenTimeout(); break;
        case 19: _t->onAfTimeout(); break;
        case 20: _t->onCaptureTimeout(); break;
        case 21: _t->onWriteTimeout(); break;
        case 22: _t->rebuildAfterCaptureTimeout(); break;
        case 23: _t->afterCapture(); break;
        case 24: _t->onCaptureWritten((*reinterpret_cast< int(*)>(_a[1])),(*reinterpret_cast< const QString(*)>(_a[2])),(*reinterpret_cast< int(*)>(_a[3])),(*reinterpret_cast< int(*)>(_a[4])),(*reinterpret_cast< int(*)>(_a[5]))); break;
        case 25: _t->onLost((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 26: _t->onVfWatch(); break;
        case 27: _t->onAsyncFail((*reinterpret_cast< int(*)>(_a[1]))); break;
        case 28: _t->onVfGate(); break;
        case 29: _t->onVfGateRestart(); break;
        default: ;
        }
    }
}

const QMetaObjectExtraData CamEngine::staticMetaObjectExtraData = {
    0,  qt_static_metacall 
};

const QMetaObject CamEngine::staticMetaObject = {
    { &QObject::staticMetaObject, qt_meta_stringdata_CamEngine,
      qt_meta_data_CamEngine, &staticMetaObjectExtraData }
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
        if (_id < 30)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 30;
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
void CamEngine::frameReady(const QImage & _t1)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)) };
    QMetaObject::activate(this, &staticMetaObject, 6, _a);
}

// SIGNAL 7
void CamEngine::afDone(bool _t1, int _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 7, _a);
}

// SIGNAL 8
void CamEngine::captured(const QString & _t1, int _t2, int _t3, int _t4)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)), const_cast<void*>(reinterpret_cast<const void*>(&_t4)) };
    QMetaObject::activate(this, &staticMetaObject, 8, _a);
}

// SIGNAL 9
void CamEngine::imageBufferReady(const QString & _t1, const QByteArray & _t2)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)) };
    QMetaObject::activate(this, &staticMetaObject, 9, _a);
}

// SIGNAL 10
void CamEngine::snapshotReady(const QByteArray & _t1, int _t2, const QString & _t3)
{
    void *_a[] = { 0, const_cast<void*>(reinterpret_cast<const void*>(&_t1)), const_cast<void*>(reinterpret_cast<const void*>(&_t2)), const_cast<void*>(reinterpret_cast<const void*>(&_t3)) };
    QMetaObject::activate(this, &staticMetaObject, 10, _a);
}
QT_END_MOC_NAMESPACE
