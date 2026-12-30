// ================================================================ 右栏设置循环
void PCamWindow::flashCycle()
{
    static const int seq[4] = { 2, 1, 0, 8 };                       // 官方顺序：开/自动/关/去红眼
    int i = 0;
    for (int k = 0; k < 4; k++) if (seq[k] == m_flash) { i = k; break; }
    m_flash = seq[(i + 1) % 4];
    camSend(m_cam, CamEngine::CmdSetFlash, m_flash);
    saveSettings();
}

void PCamWindow::evCycle()
{
    QList<int> v = m_evStepsSnap;
    qSort(v.begin(), v.end(), qGreater<int>());      // 与官方 Tumbler 模型一样，用 Cxe 支持步降序
    if (v.isEmpty()) return;
    int i = v.indexOf(m_ev);
    m_ev = v[(qMax(0, i) + 1) % v.size()];
    camSend(m_cam, CamEngine::CmdSetEv, m_ev);
    saveSettings();
}

void PCamWindow::wbCycle()
{
    static const int seq[5] = { 1, 0, 2, 4, 8 };                    // 官方顺序：日光/自动/阴天/白炽灯/荧光灯
    int i = 0;
    for (int k = 0; k < 5; k++) if (seq[k] == m_wb) { i = k; break; }
    m_wb = seq[(i + 1) % 5];
    camSend(m_cam, CamEngine::CmdSetWb, m_wb);
    saveSettings();
}

void PCamWindow::isoCycle()
{
    QList<int> v = m_isoRatesSnap;
    { QList<int> r; for (int k = v.size() - 1; k >= 0; k--) r << v[k]; r << 0; v = r; }   // 官方顺序：ISO 倒序，自动在末尾
    if (v.size() < 2) return;
    int i = v.indexOf(m_iso);
    m_iso = v[(qMax(0, i) + 1) % v.size()];
    camSend(m_cam, CamEngine::CmdSetIso, m_iso);
    saveSettings();
}

void PCamWindow::ndCycle()
{
    static const int seq[3] = { 1, 0, 2 };                         // 官方顺序：关闭/自动/打开（808 物理 ND）
    static const int modes[3] = { 0x01, 0x02, 0x20 };
    int i = 0; for (int k = 0; k < 3; k++) if (seq[k] == m_nd) { i = k; break; }
    m_nd = seq[(i + 1) % 3];
    if (m_camState == CamEngine::Ready) camSend(m_cam, CamEngine::CmdNdSet, modes[m_nd]);
    saveSettings();
}

