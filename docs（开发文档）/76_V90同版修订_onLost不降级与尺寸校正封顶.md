# 76：V90 同版修订 — onLost 不消耗唯一基线重试 + 尺寸自校正放弃后日志/计数封顶

日期：2026-12-22。版号仍封顶 V90，包名不变、同版覆盖并更新哈希。**本改动已编译进四包，待用户真机验证。**

## 一、背景（第二轮外部审查核验）

- **确认成立**：`m_triedBaseline` 全进程仅置位、从未在 Ready 后复位；任何 `CamEngine::Failed`（包括 `onLost()` 设置 `m_lastError="camera taken by another app"` 的临时抢占）都会消耗唯一一次基线降级机会，导致 orientation override / usage orientation / hint 被永久关闭，直到重启 App。
- **确认成立（低风险）**：`onCamState(Ready)` 的尺寸自校正 `m_resizeTries > 3` 放弃后计数不封顶、日志每次 Ready 重复刷；除尺寸匹配/用户手动选尺寸外没有复位。
- **降级为推测/不成立未改**：`onImageBuffer` 早到缓存（真机日志 12/12 次都由 buffer 提前预览成功，无早到实例）；尺寸页列出 >12MP（实际 `openOpt(6)` 过滤 >12MP 与 <5MP，且兜底有“分辨率过高，未套 LUT”提示）。

## 二、本次实现（808/N8 两树同步，仅 pcamwindow.h / pcamwindow.cpp）

1. **`onLost` 不消耗基线降级，保留一次无降级自愈重开**
   - 新增成员 `m_postLossRecovery`（构造初始 false）。
   - 在 `onCamState(Failed)` 的最前面增加：
     - 当 `m_lastErrorSnap == "camera taken by another app"` 且 `!m_postLossRecovery`：
       `m_postLossRecovery=true;` 记录日志 `CAMERA LOST: ... retry open once without disabling baseline levers`；`QTimer::singleShot(600, this, SLOT(openEngine()))`。**不改 `m_triedBaseline` / `m_baselineLeversOn`，不发 `CmdDisableBaselineLevers`。**
     - 当 `Failed && m_postLossRecovery`（同一次 onLost 自愈重开也失败，包括连续被抢）：
       `m_postLossRecovery=false;` 记录 `CAMERA LOST recovery failed ... (baseline levers preserved)`；显示实际错误，不降级；本轮停止自动重试。
     - 只有其它真正的打开失败才走原 `!m_triedBaseline && m_baselineLeversOn` 降级分支。
   - `onCamState(Ready)` 开头（`captureKeys` 之后）`m_postLossRecovery=false`，使后续新的 onLost 事件重新获得一次自愈机会；正常基线降级 `m_triedBaseline` 仍保持全进程一次的原语义。
   - 已确认 `CamEngine::setState(Failed)` 先发 `errorText(m_lastError)` 再发 `stateChanged`，到 `onCamState(Failed)` 时 `m_lastErrorSnap` 是本次最新错误文本，按它分流可靠。
2. **尺寸自校正放弃后只记一次、计数封顶**
   - 新增成员 `m_resizeGaveUp`（构造初始 false）。
   - 逻辑改为：
     - 尺寸不匹配且 `!m_resizeGaveUp`：`++m_resizeTries`；>3 时置 `m_resizeGaveUp=true` 并记录一次 `RESIZE: giving up ... suppress repeated resize attempts/log until rearmed`，并继续本次 Ready 的正常收尾（不再 return 重开）；≤3 时照旧重开校正并 return。
     - 已放弃后同一引擎继续给异常尺寸：不再 `++`、不再刷日志、不再自动重开。
     - 尺寸匹配时：`m_resizeTries=0; m_resizeGaveUp=false`（恢复以后可校正）。
     - 用户手动选尺寸时（`setMode` 对应 optTap 分支）：`m_resizeTries=0; m_resizeGaveUp=false`，重新给一次自动校正预算。
   - 不新增任何“回前台就反复试”的重试循环，避免负载仍异常时反复 open/close。
3. **未改**：`camengine.cpp` / CapWriter / LUT worker / 拍摄 / AF / EXIF；未改上一轮安全取消逻辑（只在其基础上增加上述两个独立分支）。第3、4条未动。

## 三、验证状态

- 四包全量编译通过；两树 `pcamwindow.cpp/.h` 同步，moc 未变仍同步；808最终源码快照与工作树一致。
- **待用户真机验证**：
  1. 正常打开/拍照不受影响：Ready 后首次打开仍保持 baseline levers；`onLost` 场景（若出现）应见 `CAMERA LOST ... retry open once without disabling baseline levers`，下一次 Ready 后仍带 levers；再次失败应显示错误而非降级；正常首次失败仍走一次降级。
  2. 尺寸自校正：正常选择/切换尺寸仍能校正成功；如引擎持续不按请求尺寸，只出现一次 `RESIZE: giving up ... suppress repeated resize attempts/log until rearmed` 且不再刷；尺寸匹配或手动选尺寸后重新具备校正预算。
- 未引入新的定时器重试循环；未改 AF 重试死代码与其它未清理项。

## 四、最新四包（同版覆盖）

| 包 | 字节 | SHA-256 |
|---|---:|---|
| 808 内置LUT `Pcam_v1.22-808-内置lut版.sis` | 14,372,944 | `8C453C42824EB447B0203DF8A0F54FB86D17C82DDC41D9C9C1BD1C1A232905F1` |
| 808 无内置 `Pcam_v1.22-808-无内置.sis` | 702,580 | `B98C966834B80EE29BB703D0F1B80500100E4FBC3CC8F127C80FB75AC2CC3138` |
| N8 内置LUT `Pcam_r125-n8-内置lut版.sis` | 14,369,676 | `DB609817A9521E29A1FC53FB88991AFF52284314F565BB267ED07A7ABCE15540` |
| N8 无内置 `Pcam_r125-n8-无内置版.sis` | 699,312 | `7EBB0BE48571A41257FF8FB59A14456BFF176D88C9B2346C878B6727456B1B42` |
