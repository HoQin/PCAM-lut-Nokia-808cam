class SettingsWriter : public QThread
{
public:
    SettingsWriter() : m_has(false), m_writing(false), m_quit(false), m_failed(0) {}
    bool failed() { return m_failed.fetchAndAddAcquire(0) != 0; }
    ~SettingsWriter() { finish(); }
    bool idleAndHealthy() {
        QMutexLocker l(&m_mu);
        return !m_has && !m_writing && !m_quit && !failed();
    }
    void submit(const QHash<QString, QVariant> &kv) {
        QMutexLocker l(&m_mu);
        m_pending = kv; m_has = true;
        if (!isRunning()) {
            try { start(QThread::LowPriority); } catch (...) {}
            if (!isRunning()) { m_failed.fetchAndStoreRelease(1); return; }
        }
        m_cond.wakeOne();
    }
    bool finish(int timeoutMs = -1) {   // 第二轮：可带超时；<0 仍无界（仅给 ~SettingsWriter 兜底）
        { QMutexLocker l(&m_mu); m_quit = true; m_cond.wakeAll(); }
        if (timeoutMs < 0) return wait();
        return wait((unsigned long)timeoutMs);
    }
protected:
    void run() {
        for (;;) {
            QHash<QString, QVariant> kv; bool has = false;
            {
                QMutexLocker l(&m_mu);
                m_writing=false;
                while (!m_has && !m_quit) m_cond.wait(&m_mu);
                if (m_has) { kv = m_pending; m_pending.clear(); m_has = false; m_writing = has = true; }
                else if (m_quit) break;
            }
            if (!has) continue;
            PcamResources::Active settingsWrite(PcamResources::Settings);
            try {
            const qint64 t0 = QDateTime::currentMSecsSinceEpoch();
            // 单写线程。AccessError 只重试一次，等待期间可由最新完整快照或退出唤醒。
            for (int attempt = 0; attempt < 2; ++attempt) {
                int status;
                {
                    QSettings s(HP("E:/Pcam/pcam.ini"), QSettings::IniFormat);
                    for (QHash<QString, QVariant>::const_iterator it = kv.constBegin(); it != kv.constEnd(); ++it)
                        s.setValue(it.key(), it.value());
                    s.sync();
                    status = (int)s.status();
                }
                if (status == QSettings::NoError) {
                    m_failed.fetchAndStoreRelease(0);
                    {
                        QMutexLocker l(&m_mu);
                        // 只合并在本次写入期间排队的同值快照，后续的主动保存仍可重新落盘。
                        if (m_has && m_pending == kv) { m_pending.clear(); m_has = false; }
                    }
                    GLOG(QString("SETTINGS saved async keys=%1 ms=%2").arg(kv.size()).arg(QDateTime::currentMSecsSinceEpoch() - t0));
                    break;
                }
                if (!attempt && status == QSettings::AccessError) {
                    GLOG("SETTINGS async access error -> retry once unless superseded");
                    QMutexLocker l(&m_mu);
                    if (!m_has && !m_quit) m_cond.wait(&m_mu, 250);
                    if (m_has) break;   // 新快照优先，绝不把旧快照重新入队
                    continue;
                }
                m_failed.fetchAndStoreRelease(status);
                GLOG(QString("SETTINGS async FAILED status=%1").arg(status));
                break;
            }
            } catch (...) {
                // A failed snapshot must not kill the writer or discard a newer one.
                m_failed.fetchAndStoreRelease(1);
            }
        }
    }
private:
    QMutex m_mu; QWaitCondition m_cond;
    QHash<QString, QVariant> m_pending;
    bool m_has, m_writing, m_quit;
    QAtomicInt m_failed;
};


