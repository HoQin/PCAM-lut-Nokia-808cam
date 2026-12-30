// Pcam 诊断日志（v1.2-beta 起启用）：写入 E:/Pcam/diag/pcam.log（超过 256KB 轮转为 pcam.log.old）
// 设置页「导出诊断日志」可把日志 + 当前状态快照导出成带时间戳的文件，便于问题排查。
#ifndef GLOG_H
#define GLOG_H
#include <QString>
void glogInit(const QString &path);       // 启动时调用；若已关闭则只登记路径不开文件
void glogWrite(const QString &line);      // 线程安全：仅在启用时加时间戳追加写入
bool glogFlush(); // 显式落盘，超时或写入失败返回 false
void glogAsync(); // QApplication 初始化后启动后台日志
bool glogShutdown(); // 主窗口析构后调用；false 表示线程退出超时
bool glogEnabled();                       // 同版修订：运行日志总开关（默认true，持久化键 logEnabled）
bool glogSetEnabled(bool on);             // 线程安全；关闭立即停止记录并关闭日志文件，开启恢复 append；返回请求状态是否真正生效（开启时=日志文件已打开）
// 先判总开关再求值参数：关闭时连 QString 拼接/格式化都不做，所有线程的 GLOG 均被全局短路。
#define GLOG(x) do { if (glogEnabled()) { try { glogWrite(x); } catch (...) {} } } while (0)
QString errName(int e);                   // "error -18"
#define U(s) QString::fromUtf8(s)
#endif
