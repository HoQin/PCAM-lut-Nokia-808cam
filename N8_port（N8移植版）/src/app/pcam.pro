# P cam - Windows Symbian Belle SDK 构建配置（纯拍照：无网络/无视频/无图标资源包）
TEMPLATE = app
TARGET = Pcam
QT += core gui
CONFIG += release
CONFIG -= debug
DEFINES += PCAM_TARGET_N8   # r122-N8：N8 移植分支（808 用 r120 源码）
DEFINES -= QT_NO_DEBUG   # v33: force non-inline QMutexWrapper to avoid undefined QMutex::lockInternal in our Qt481 link
HEADERS += shotnames_p.h pcamwindow.h camengine.h glog.h camsys.h gosclock.h wd.h tone.h lut.h senslevel.h noisered.h jpegmeta.h
SOURCES += main.cpp pcamwindow.cpp camengine.cpp glog.cpp camsys_symbian.cpp wd.cpp tone.cpp lut.cpp senslevel.cpp noisered.cpp jpegmeta.cpp
RESOURCES += pcam.qrc
isEmpty(GOS_CAPS): GOS_CAPS = PowerMgmt MultimediaDD ReadDeviceData WriteDeviceData SwEvent NetworkServices LocalServices ReadUserData WriteUserData Location SurroundingsDD UserEnvironment   # v32: 跟官方 cameraapp 同权限（之前漏了）
symbian {
    # Windows: 不使用 Linux 容器里的 symbian-gcce-link，交给 mkspec 决定
    # QMAKE_LINK = /toolchain/bin/symbian-gcce-link
    TARGET.UID3 = 0xE0DC0A03
    TARGET.CAPABILITY = $$GOS_CAPS
    TARGET.EPOCSTACKSIZE = 0x14000
    TARGET.EPOCHEAPSIZE = 0x100000 0x10000000
    DEPLOYMENT.display_name = P cam N8
    QMAKE_CFLAGS += -march=armv6 -O2
    QMAKE_CXXFLAGS += -march=armv6 -O2 -fpermissive   # r24：C++ 全部是 -Os/armv5t（此前 -O2 只加给了 CFLAGS）→ 给 C++ 也开 -O2 + armv6
    QMAKE_ELF2E32_FLAGS -= --compressionmethod bytepair
    QMAKE_ELF2E32_FLAGS += --compressionmethod inflate
    LIBS += -lapparc -lapgrfx -lecam -lecamadvsettings -lecamusageorientation -lmediaclientaudio -limagingconfigmanager -lfbscli -lefsrv -lcone -lws32 -lbafl -lhal -lsensrvclient -lecamroi -lecamsnapshot -limageconversion -liclextjpegapi -lthumbnailmanagerqt -laknphysics
    # Windows SDK 的附加头文件目录（用 EPOCROOT 环境变量定位）
    INCLUDEPATH += $$(EPOCROOT)epoc32/include/platform $$(EPOCROOT)epoc32/include/platform/mw $$(EPOCROOT)epoc32/include/mmf/common
}

