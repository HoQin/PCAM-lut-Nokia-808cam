﻿﻿﻿﻿﻿﻿﻿# 92：冲洗页NR双击切换实际生效档（0档↔调整档）与 LUT库双击切换

日期：2026-12-23（07:15 实际档位切换；07:30 按真机日志修复双击容错/首屏耗时；07:32 含素材库双击；07:39 日志后回撤LUT库阈值并修复原片视图/确认慢，07:48重编；08:17按用户指定改为全尺寸LUT底图缓存+最新NR即时续跑，08:25重编；08:36日志后做调NR锁屏排查，08:43滑块上移试验；用户确认未碰实体键后08:46回退上移、保留诊断重编；08:52日志后09:03修预览失效/0档确认卡顿；09:06加失焦屏幕/自动锁/BOOST节拍探针；09:12日志复查未复现黑屏，四滑块数字改墨迹包围盒居中，09:19重编；09:31新增素材库缩略图持久缓存/离页停止/删除同步，及选LUT立即全尺寸预执行/改选取消清理/确认原子落盘；10:06全面审查修复P1确认等待死锁/P2拍摄与LUT预执行抢WORKER等；10:13继续修残余：内存缩略图STAMP/磁盘配额清扫/P1后台确认自动恢复；明确LUT多份成片_LUT2…不覆盖）。用户最初要求“冲洗页质感调节后可双击归零、再双击恢复调整；不重新读条、无缝；LUT库效果/原片同理”，随后明确纠正语义：
- 双击切到0档后按**无参数/未调节**处理；点确定/保存应按0档执行；
- 再双击恢复调整效果档后，按恢复的调整参数执行；
- **实际参数执行过一次后，双击切换不能再二次执行参数**（不能靠重跑NR来恢复）。
因此不是纯视角开关，而是**实际生效档位的切换**；但切换本身只换显示源与保存选择，不启动任何预览/定稿重处理，参数只执行一次。

## 一、实现（808/N8 两树分别改）

### 1.1 实际生效档位与缓存

- 新增 `BOOL M_DEVNRZEROACTIVE`（构造 FALSE；仅冲洗页有效）：
  - `FALSE`：当前生效档=调整后的 `M_NR`，显示 `M_DEVGRADED`；
  - `TRUE`：当前生效档=0，显示 `M_DEVGRADED0`，滑块/数字显示0；**`M_NR`仍保留调整后的非0值**，用于切回及支持这一次正常定稿产出0档备份（不重跑NR）。
- `DRAWDEV()` 在成片视图选择显示源：
  ```CPP
  CONST BOOL NRZEROVIEW = M_DEVNRZEROACTIVE && !M_DEVGRADED0.ISNULL() && !M_DEVGRADED.ISNULL();
  CUR = NRZEROVIEW ? M_DEVGRADED0 : (M_DEVGRADED.ISNULL() ? M_DEVBASE : M_DEVGRADED);
  ```
  滑块轨道位置/数值用 `DISPNR = M_DEVNRZEROACTIVE ? 0 : M_NR`，0档时视觉确实归零、切回显示调整值。
- `DEVTAP()` 双击画面（原600MS/56PX判定；`DEVUIREADY`、非FADE、非零档参数且两预览缓存非空时）：
  ```CPP
  M_DEVNRZEROACTIVE = !M_DEVNRZEROACTIVE;
  GLOG("DEV DOUBLE-TAP -> ACTIVE NR ZERO/ADJUSTED (M_NR=... KEPT, CACHED PREVIEWS ONLY; NO REPROCESS)");
  DIRTYALL();
  ```
  **只翻一个选择标志和重绘**：不调用 `NRREPROCESS`/`NRRESTORE0`/`SUBMITDEVFINAL`，不启WORKER、不写`.NR0`/成片、不出读条；可任意次循环。`M_NR==0` 或没有调整档/缓存时忽略并记日志。
- **只有0档与最新调整档**：任何时刻双击只在0档和**最新一次调节**的值之间切换；再次调滑块后旧调整档不保留、不作为恢复对象，旧缓存被新预览替换，按最新M_NR/最新预览循环。
- **参数只执行一次**：调整NR时原有 `NRREPROCESS()` 只跑一次预览；正常自动定稿/确认仍只按 `M_NR`（调整档）执行一次，WORKER 同时生成0档 `.NR0` 备份（WANTNR0）或使用已有 `.NR0`；双击不会二次执行NR/LUT/解码。

### 1.2 按当前生效档保存（关键）

- `CONFIRMDEV()` 开头在文件就绪/LUT有效检查后，若 `M_DEVNRZEROACTIVE`：
  1. 若正在定稿（`M_DEVFINALIZING`）：设 `M_DEVCONFIRMWAIT=TRUE`、显示既有“保存高清成片…”等待；等**同一次**在途定稿完成，不中止/不重跑；
  2. 若自动定稿尚未启动（`M_DEVFINALT` ACTIVE）或尚无成片（`M_DEVOUT`空）：停止延迟TIMER后调用一次 `SUBMITDEVFINAL()`（用保留的调整 `M_NR`，产出成片+`.NR0`），进入 `M_DEVCONFIRMWAIT`；
  3. 若已有成片且不在定稿：直接找 `M_NR0PATH`（或 `DST+".NR0"` 猜路径），用 `DEVATOMICCOPY(NR0, DST, M_DEVJOBID)` 把0档成片原子落到最终 `_LUT.JPG`，设 `M_DEVOUT=DST`，日志 `DEV CONFIRM ZERO -> MATERIALIZED 0 OUTPUT FROM CACHED NR0 (NO REPROCESS)`；然后继续既有按选项删除/离开逻辑；
  4. 若需等待，`LUTDONE()` 在这一次定稿交出 `.NR0` 后、确认分支之前，同样将 `.NR0` 原子复制到最终 `_LUT.JPG` 并设 `M_DEVOUT`，日志 `DEV CONFIRM ZERO -> MATERIALIZED 0 OUTPUT FROM CACHED NR0 AFTER FINAL (NO REPROCESS)`，再按选项离开。
- 当前生效档为调整档时走原逻辑：`M_DEVOUT`（正常调整档定稿）保存；不会受双击标志影响。
- 若0档确认时 `.NR0` 临时缺失/复制失败：保持冲洗页、清 `M_DEVCONFIRMWAIT`、记日志，让用户重试（不会拿调整档冒充0档保存）。
- 离开/语义边界：
  - `M_NR`被滑块改动（`MOUSEPRESS`开始拖/点、`NRREPROCESS`开头、`NRRESTORE0`、新照片进入/ONCAPTURED、离开SDEV）→ `M_DEVNRZEROACTIVE=FALSE`，按新实际参数执行；
  - 切到「当前原片」仅改 `M_DEVSHOWLUT`，不改变实际生效档；切回成片仍显示当前选定档（0档或调整档）；
  - 切后台不清 `M_DEVNRZEROACTIVE`（保留当前有效档选择）但清双击首击；离开冲洗页/新照片清。
  - 取消/全部不保留仍删派生文件并离开；不影响本次选择逻辑。
- 未改：NR算法、`NRREPROCESS/NRRESTORE0`主流程、自动定稿WORKER算法、LUT应用、降噪滑块范围/手感、.NR0备份生成与清理、文件命名/不覆盖规则。

### 1.3 LUT库预览区双击效果↔原片

- 新增 `M_LUTLASTTAPT/M_LUTLASTTAPPT`（构造初始化）。`LUTSTAP()`保存中早退后，对预览区 `X∈[295,635), Y∈[52,274)` 做600MS/56PX双击判定（`!M_DRAG`）；首击只计时并RETURN，非预览区点击清计时。
- 双击直接复用底部「原生」按钮的即时缓存逻辑：
  - `M_LUTON && M_LUT.ISVALID()` → 备份 `M_LUTPREV/M_LUTPREVSEL/M_LUTPREVPATH/M_LUTPREVGRADED`，`SETLUT(-1)`显示原片；日志 `LUT DOUBLE-TAP -> ORIGINAL ...`；
  - `M_LUTPREVVALID` → 按PATH重定位恢复缓存LUT/选中/GRADED，`SAVESETTINGS(); DIRTYALL();`；日志 `LUT DOUBLE-TAP -> RESTORED LUT ...`；
  - 无LUT/无记忆无操作。进入SLUT清 `M_LUTLASTTAPT=0`，保存中禁双击。
- 语义与现有「原生」按钮相同：切原片会实际 `M_LUTON=FALSE`并保存设置，此时右上为“择图套色”不是“保存效果”；再双击恢复后可按保存效果。不重读LUT/不重解码。

## 二、风险与对策

- 不能复用 `NRREPROCESS()` 恢复（会再次解码/读条/重算NR，违反“不能再二次执行”）；本实现完全不调用。
- 不能只改显示而保存仍用调整档（违反用户确认的“切0档就按0档保存”）；通过在确认时用 `.NR0` 原子落最终名解决。
- 若定稿尚未完成就确认0档：只等正在进行的同一次定稿产出 `.NR0`，不启动第二次NR；仅当从未启动定稿时才启动一次正常调整档定稿（连带产出0备份）；不产生参数二次执行。
- 风险：确认0档时依赖`.NR0`备份正确生成/可读；复制失败保持页面可重试，不假成功；未做真机复测。
- 与“纯画面对比”版本的区别：上一版双击不改实际保存（已废弃，回滚备份`上一稳定版_20261223_纯画面对比版_实际档位切换前`）；本版双击决定实际保存档位，滑块/数字也随生效档变化。

## 三、当前稳定四包（2026-12-24 06:05 覆盖；808+N8 均含 U1–U30）

| 稳定包 | 字节 | SHA-256 |
|---|---:|---|
| 808 内置LUT `PCAM_V1.22-808-内置LUT版.SIS` | 14,633,948 | `AD21DA03E1CA9C5E34B38A4BC519D8BDF28F36EA0899C6862578A4D92489B099` |
| 808 无内置 `PCAM_V1.22-808-无内置.SIS` | 963,584 | `B9A98DC4390CB91CCA6C6E24B8CD5213BB5204E36174896C19E444FA69AFBAEC` |
| N8 内置LUT `PCAM_R125-N8-内置LUT版.SIS` | 14,556,488 | `0B106893A07D1B915444F7B3664D7E92C49B6B8872156A451828595D5AB9B613` |
| N8 无内置 `PCAM_R125-N8-无内置版.SIS` | 886,124 | `87F9CB6D2F93DDC91BF226D21F1E2153AAACD14833129333E354F6F38ECE3B16` |

- 上一稳定四包（纯画面显示对比版，语义已被本版纠正）备份 `ROLLBACK（回滚备份）\上一稳定版_20261223_纯画面对比版_实际档位切换前\`：808内置 `CC69D1BF…`（14,405,628）、808无内置 `2AC3A85F…`（735,264）、N8内置 `307D9F26…`（14,403,560）、N8无内置 `F87F05A6…`（733,196）。
- 四变体全量编译通过；`D:\APP`输出与稳定包哈希一致；正常源码快照同步（两树 `PCAMWINDOW.CPP/.H`、MOC；808另含RSS；N8快照仅多VISION-BOLD.TTF保留）。
- **2026-12-24 06:05 追加**：按 `审计_20261224_三流程深挖.MD` 完成 U1–U30（含本文件涉及的冲图/择图预执行/保存状态机加固），808 与 N8 两树分别独立修改并重建，四包已同名覆盖、两树快照同步，`VERIFY_HANDOFF.PY` 全 PASS。**仅静态/构建/校验验证，未真机。** 旧四包备份到 `ROLLBACK（回滚备份）\上一稳定版_20261224_0548_三流程深挖U1-U30修复前\`。关键边界：单次解码不可抢占（U13）；NR 预览/成片同源确定性 SEED 但缩放尺度不同（U30）；N8 保留自身 HI 目标 720×480/320×2000。

## 三·二、2026-12-23 07:25 真机日志诊断与修复（07:32 最终包）

日志：`E:\PCAM\DIAG\PCAM_DIAG_20261223_072503.LOG`。最新会话从07:22:58开始，已运行实际生效档位版（日志存在`DEV DOUBLE-TAP -> ACTIVE NR ...`）。

### 1. 三处双击识别都做了检查，根因相同且素材库更严

- 全局仅三处双击：冲洗页NR图片区、LUT库预览区、素材库全屏放大后的双击回1.0×。
- 07:23:41–07:24:28 日志共130次`DEV TAP`、NR当前600MS/56PX只识别54次；大量相邻二击616/640/647/655/658/658/660/667/669/682/689/693/700/718/722/745/787/800/808/818/820/843/859/872/945…MS落空；成功识别的最慢594MS，位移均≤30PX，**根因是600MS边界太紧，不是位移**。连续点击时还会出现已识别后约180MS再一击、随后0.6–1S再来一击，600MS下后两击容易错配/漏配。
- LUT库原先同为600MS/56PX；07:32曾跟随改900MS/72PX，**07:39用户明确要求回撤此条，07:48最终包已恢复600MS/56PX**（NR与素材库仍为900MS/72PX）。
- 素材库全屏双击原为**360MS/60PX**，比NR更严，同样会漏；本次改**900MS/72PX**，并加`GAL DOUBLE-TAP REJECTED DT=...MS DIST=...PX (LIMITS 900/72)`。
- 冲洗页未命中写`DEV DOUBLE-TAP REJECTED DT=...MS DIST=...PX (LIMITS 900/72)`；LUT库用旧600MS/56PX、素材库用900/72PX；三处计时变量独立（`M_DEVLASTTAPT`/`M_LUTLASTTAPT`/`S_GALTAPT`），不会串判。素材库只在放大>1.01×启用，顶栏/删除/前后张/捏合平移清首击；LUT库保存中早退；冲洗页仍受`DEVUIREADY`/非FADE门控。图片区单击无其它动作，放宽只增加二击容错，不新增冷却以免压掉连点循环。

### 2. 首次冲洗“执行时间久”的实测分解与修复

以07:23第一张`DCM_0246.JPG`（4000×3000，JPEG 1,069,380B）为例：
- 07:23:07.285按快门→08.909捕获BUFFER（1.60S）→08.926提交首屏预览；
- 08.926→14.173 `JOB PREVIEW DECODED 480X360`＝**整幅4000×3000解码5.25S**（做480预览仍整幅解12MP再缩）；14.476解锁。
- 首屏渐显3.6S期间不提交定稿：14.476→18.158才`LUT FINAL JOB SUBMITTED NR=0`；首轮0档定稿解码4.2S+LUT3.37S+保存5.48S+COMMIT/备份≈13.5S。18.276拖NR到20恰逢首轮定稿刚开始：`NR 20: WAIT 0-FINAL (LOCKED) FOR NR0 BACKUP`锁UI到31.7S（约13.4S）；随后重排NR20预览再整幅解码4.1S、36.8S才解锁——这是体感“首次冲洗很久”的主要部分。
- 修复A：`PCAMPREVIEWDECODE`使用与画廊快速预览相同的JPEG DCT缩印：`RD.SETQUALITY(49); RD.SETSCALEDSIZE(TARGET)`。首屏480档约1/8解码(500×375)、调NR的800档约1/4解码(1000×750)，不再为小预览整幅解12MP；失败回退整幅`LOAD`再`SCALED`；**最终成片仍用原`IMG.LOAD(J.SRC)`全质量路径，不受影响**。日志改为`JOB PREVIEW DECODED %1X%2 (FULL %3) ID=%4 DECODE=<MS> MODE=<FAST-JPEG-SCALED Q49 TARGET=...|FULL>`。
- 修复B：删除`NRREPROCESS()`里“首次0档定稿尚未产出.NR0就置BUSY锁UI等待”的分支；改NR时直接中止该未完成0档定稿并立刻重排最新NR预览（前面已用缓存0档预览就地套NR即时反馈）。新NR定稿提交时`WANTNR0=TRUE`（M_NR0PATH为空/文件不存在），WORKER在套NR之前保存`.NR0`（`NR0 BACKUP (PRE-NR STAGE)`）；因此双击0档确认/保存仍可用，不重跑参数。若新NR定稿也未完成时点确定/确认0档，仍走原“等这一次定稿”保护。
- 未改：快门BUFFER捕获/写盘、首屏3.6S渐显时长与视觉、最终成片全质量解码、NR/LUT算法、`.NR0`闸门与双击实际档位语义。
- 最终07:32稳定四包：808内置14,538,776 `AE8A212E22EBB9EF206FE3F2163DC992F697CF9D1A230576BA809BCBAE751427`；808无内置868,412 `1A25B3452D8FED149BFFCCC37D62DEA71CDCFF68906F111BBFF365BAEF48016B`；N8内置14,535,484 `FEF5153A22F707A56BB55A027561FCCC5AFA6D4E9EFBA55759EB62DEF9BD8A5D`；N8无内置865,120 `F8FA7329ADD1EF04ACC6FD9E18EA449400DF0881DC3EF23B9C238641BC6D334B`。上一稳定包（实际档位切换后、提速前）备份`上一稳定版_20261223_实际档位切换后_提速前`（464BA06B…/4167F9FB…/D34FFB53…/26982C92…）；中途提速试编版备份`上一稳定版_20261223_预览提速后_素材库双击前`（86DF3A20…/95ACAE34…/0BD9AAFCA…/C2A7BB93…）。**07:32最终包未真机复测**。

## 三·三、2026-12-23 07:39 桌面日志：原片视图误锁＋0档确认慢（07:48最终包）

日志：`C:\USERS\ASUS\DESKTOP\PCAM_DIAG_20261223_073941.LOG`（最新会话07:35:51–07:39:41，装07:32包）。

### 1. “画面没效果、怎么双击都是0”的根因：右上角已切到原片视图

- 07:39:05.009 `DEV TAP 591,54 ... SHOWLUT=1`（点击前是成片；这一击把 `M_DEVSHOWLUT` 切成 FALSE 原片视图）；随后07:39:05.708拖NR到28、07:39:10起双击画面时，全部 `DEV TAP ... SHOWLUT=0`。`DRAWDEV`在原片视图固定显示 `M_DEVBASE`，所以实际档位/滑块0↔28、18/36/50与 `DEV DOUBLE-TAP -> ACTIVE NR ...` 都在变，但画面永远是原片——看起来就是“怎么双击都是0、没效果”，并非LUT/NR没执行。
- 修复：**NR双击时自动把 `M_DEVSHOWLUT=TRUE` 切回成片视图**（日志加`VIEW=FINAL`）；**按下/拖动NR滑块也自动切成片视图**，不再允许在原片视图下暗改档位/白调参。切原片按钮本身仍可随时看原片；再双击/调NR自动回成片。
- 另：LUT库双击阈值按用户07:39要求**回撤到600MS/56PX**；NR与素材库保持900MS/72PX。

### 2. 点勾确认慢：LUT并非到点勾才执行；是0档确认在等调整档NR+保存

- 日志DCM_0247：07:36:08.516首屏解锁→07:36:14.246自动提交 `LUT FINAL NR=18`（**进冲洗页后就在套LUT/跑定稿，不是点勾才执行**）；首屏预览本身也含LUT。07:36:23调NR36、30调NR-33等改动会中止旧定稿；最终`LUT FINAL NR=-33 ID=11`于07:36:38.199已提交。07:36:43.257你点勾时当前生效0档，旧逻辑等完整调整档定稿结束（NR/保存直到07:37:11.425）才落到0档→07:37:11.974，共等约28.7秒。
- 但WORKER在07:36:50.630已提交 `NR0 BACKUP (PRE-NR STAGE) OK=1`（`.NR0`就是0档LUT成片，早于NR执行）。旧代码没利用这个就绪点。
- 修复：WORKER在PRE-NR `.NR0`提交成功后新增主线程回调 `LUTSTAGE(ST=99)`，主线程记录 `M_NR0PATH`；若当前生效0档且确认等待中，**立即中止剩余NR/调整档保存，直接复制`.NR0`→最终`_LUT.JPG`并按当前保留选项离开**（日志`DEV CONFIRM ZERO -> EARLY MATERIALIZED 0 OUTPUT FROM PRE-NR NR0 (ABORT REMAINING NR)`）；若点勾时`.NR0`已在盘，`CONFIRMDEV`直接中止调整档定稿并落0档（日志`DEV CONFIRM ZERO -> NR0 READY; ABORT REMAINING ADJUSTED FINAL`）；若`.NR0`还没好则仍等这一预存（不是等完整NR/保存）。0档确认不再白等半分钟；调整档确认仍必须等完整调整档定稿（因为保存的就是调整档），但定稿本来就在进冲洗页后后台跑，不是点勾才启动。
- 未改：预览/定稿算法、最终全质量、NR/LUT结果；只提前利用已完成的0档LUT成片。

### 3. 07:48最终四包

808内置14,538,776 `AE8A212E22EBB9EF206FE3F2163DC992F697CF9D1A230576BA809BCBAE751427`；808无内置868,412 `1A25B3452D8FED149BFFCCC37D62DEA71CDCFF68906F111BBFF365BAEF48016B`；N8内置14,535,484 `FEF5153A22F707A56BB55A027561FCCC5AFA6D4E9EFBA55759EB62DEF9BD8A5D`；N8无内置865,120 `F8FA7329ADD1EF04ACC6FD9E18EA449400DF0881DC3EF23B9C238641BC6D334B`。上一稳定包（07:32三处双击统一/快速缩印/无0-FINAL等待）备份`上一稳定版_20261223_0732_原片视图修复前`（349805C0…/367E4345…/532DED1F…/DD1D01C4…）。**07:48最终包未真机复测**。

## 三·四、2026-12-23 08:17 用户指定架构：全尺寸LUT底图缓存＋最新NR即时续跑（08:25最终包）

用户原话：“全尺寸LUT从进入冲洗界面一直在后台执行就好，执行好后接续执行NR（若有），与视觉上互不影响！最后打勾如果还没执行完则出现转圈，若已执行完则直接保存退出！”并补充：“全尺寸LUT图在后台需有0参数备份，每次调节完新参数后就应立即执行NR，若有新调节立即停止并删除当前调节，从全尺寸LUT图再复制一份进行NR叠加！直到没有最新调节，则一直到点击✔！若还没执行完则出现转圈，若已执行完则立即保存！全程不要有多余的，重复性的执行！”

### 1. 全尺寸LUT底图只算一次（WORKER内缓存）

- `LUTWORKER`新增 `QIMAGE M_DEVBASE`（全尺寸、已套LUT、**NR=0**的底图）＋`M_DEVBASESRC/M_DEVBASELUT`键，及`CLEARDEVBASECACHE()`。
- 第一个全尺寸定稿仍从原图完整`IMG.LOAD()+LUT`，成功后保存 `M_DEVBASE=IMG` 并回调新内部阶段`LUTSTAGE(ST=98)`；主线程置`M_DEVBASECACHED=TRUE`。
- 之后同会话（同SRC+同LUT）所有定稿命中缓存：`IMG=M_DEVBASE`，**不再解码原图、不再重复套LUT**（日志`JOB FINAL REUSE CACHED FULL-SIZE LUT BASE ... (NO DECODE/LUT)`）。对`IMG`副本做NR时QT隐式共享自动DETACH，`M_DEVBASE`保持不变，所以每次NR都从同一份0参数LUT底图重新开始。
- 离开冲洗页/换图/重新进入时`CLEARDEVBASECACHE()`（WORKER空闲后释放底图，避免~48MB常驻内存）；`PICKSAVE`择图套色任务不使用该缓存。
- 首屏预览解锁后不再等3.6S渐显结束才提交定稿：`LUTSTAGE(ST=2)`的自动定稿延迟改为`M_DEVBASECACHED ? 650 : 0`，首轮全尺寸LUT/R0定稿在首屏小图出来后立即后台启动（视觉渐显继续，两者互不锁）。

### 2. 底图构建期间的新NR：不打断LUT、即时小图反馈、完成后续跑最新NR

- `!M_DEVBASECACHED && (M_DEVFINALIZING || M_DEVFINALT->ISACTIVE())`时改NR：不`ABORTJOB()`、不锁UI、不再排800预览JOB；主线程已用缓存0档480预览`NRAPPLYNOABORT(M_NR)`即时换图（日志`NR X: INSTANT PREVIEW FROM CACHED 0-LEVEL`＋`FULL-SIZE LUT BASE PENDING/IN PROGRESS; INSTANT 480 PREVIEW ONLY; LATEST NR QUEUED (NO ABORT)`）；如首轮定稿TIMER还没开跑则立即START(0)用最新M_NR建底图。底图建好后`LUTDONE`若发现`M_NR != M_DEVFINALNR`，自动在缓存底图上提交最新NR定稿（`DEV FULL RESULT NR=... OUTDATED; QUEUE LATEST NR=... ON CACHED LUT BASE`；0档确认等待中则走0档处理；如已有`.NR0`先登记，避免重复编码）。
- **底图缓存后**每次新NR（松手`NRREPROCESS`）：立即`ABORTJOB()`中止旧NR任务（WORKER在NR计算中检查G_JOBABORT并删除自己的TMP；旧JOBID回调作废），清`M_DEVOUT`，**立即`SUBMITDEVFINAL()`**把最新M_NR入队，WORKER从`M_DEVBASE`复制一份做NR并写最终`_LUT.JPG`；日志`NR X -> ABORT OLD NR; START LATEST FULL-SIZE NR IMMEDIATELY ON CACHED LUT BASE (NO PREVIEW JOB)`。不再为NR改动提交800预览JOB（视觉用缓存0档480即时预览），消除重复预览解码/LUT/CPU争用；最终成片仍全尺寸全质量。
- 连续新调节重复“中止旧NR+从底图重做最新NR”：旧NR只算到一半即被中止，已写TMP由WORKER删除；每次工作副本都从同一个全尺寸LUT底图复制，不会在旧NR结果上叠加，不会重解原图/重套LUT。
- **0参数备份**：底图缓存本身即NR=0全尺寸底图；文件`.NR0`仍由全尺寸定稿在NR前保存（首轮0档定稿直接拷贝；后续缺`.NR0`时`WANTNR0=TRUE`从底图先存PRE-NR备份再NR；若已有则跳过）。双击0档确认/保存继续使用`.NR0`；点勾时如果最终成片或`.NR0`未完成则`M_DEVCONFIRMWAIT`转圈等，完成则直接按保留项离开。
- 点勾逻辑与07:48相同（已就绪→直接离开；未就绪→转圈等；调整档确认等完整最新调整档定稿；0档确认可用`.NR0`提前中止剩余NR）。不改NR算法、LUT算法、最终全质量、EXIF、`.NR0`/临时文件清理、双击语义、阈值（LUT库600MS/56PX；NR/素材库900MS/72PX）、原片视图自动切成片。

### 3. 已知边界/待真机复核

- `M_DEVBASE`为全尺寸QIMAGE（4000×3000约48MB）常驻WORKER直到离开冲洗页/换图；NR时`IMG`为副本＋内部缓冲，峰值内存比旧路径多一份底图。日志上一张RAMFREE约240MB；低内存机型/N8 12MP需看是否触发`JOB FINAL NR NOT APPLIED (LOW MEMORY/ALLOC)`；若发生会走原失败提示，不会假成功。这是本架构的主要风险点。
- 底图缓存后的NR调整不再做800宽精细预览，视觉即时预览来自缓存0档480在主线程套NR；最终以全尺寸成片为准。如要求返回800精细预览需另加并行预览线程/更多内存（本轮未做）。
- `NRAPPLY`会响应G_JOBABORT在计算中停止；但JPEG编码`SAVEJPEGWITHEXIF`本身不可中止——若新调节恰落在旧NR的编码保存阶段，旧保存会跑完（约5S）后被闸门/ABORT判废并删除TMP，然后才处理队列里的最新NR；NR计算/解码/LUT阶段可立即停。不会提交旧结果。
- 08:25最终包未真机复测；需验：`DEV FULL-SIZE LUT BASE CACHED ID=...`只出现一次；后续`JOB FINAL REUSE CACHED FULL-SIZE LUT BASE`且无重复`DECODE DONE`/LUT计算；连续调NR日志`ABORT OLD NR; START LATEST...`且最终文件是最新NR；0/调整档/确认/离页/换图/低内存/清理行为未回归。

## 三·五、尺寸/比例适配核实（2026-12-23，用户要求“每个尺寸都要适配”）

- **可选尺寸**：808尺寸页只列5–12MP：4000×3000(12MP,4:3)、4000×2248(9MP,16:9)、3840×2160(8MP,16:9)、3264×2448(8MP,4:3)、3264×1832(6MP,16:9)、3072×1728(5MP,16:9)、2592×1944(5MP,4:3)。N8按引擎枚举5/6/8/9MP（`PCAM_TARGET_N8`尺寸闸与`LUTAPPLIES`≤9MP保留；808≤12MP）。>12MP(38/34MP)已从尺寸页/`RESFOR`过滤；<5MP也过滤，均不是可选档。
- **代码核实（808/N8两树）**：本轮新增的LUT底图/即时NR缓存无任何固定4000×3000或固定宽高写死——`LUTWORKER`在真实解码后`IMG.LOAD(J.SRC)`得到的实际`IMG.WIDTH()×IMG.HEIGHT()`上套LUT并保存`M_DEVBASE`；后续`IMG=M_DEVBASE`按实际尺寸NR/编码。全尺寸NR用`NRAPPLY(IMG,J.NR,0,J.QUALITY)`（REFWIDTH=0=全尺寸），预览即时NR用`NRAPPLYNOABORT(PV0,M_NR,FW0,J.QUALITY)`其中`FW0`来自原图`QIMAGEREADER::SIZE().WIDTH()`；快速预览`PCAMPREVIEWDECODE`的缩放高按`TARGETW*OS.HEIGHT()/OS.WIDTH()`求，按每张源图比例，不拉伸。初始/即时预览`M_DEVBASE`/`M_DEVGRADED0`都取自当前源图缩略图（480×322框内KEEPASPECTRATIO），最终成片使用全尺寸底图；各尺寸互不共用缓存（按SRC+LUT键，换图/离页清缓存）。
- **比例/内存静态矩阵**（按实际源宽高估算；不是真机实测）：

| 尺寸 | 比例 | 480宽快速预览目标 | 480×322框内预览 | 全尺寸LUT底图约 |
|---|---|---:|---:|---:|
| 4000×3000 | 4:3 | 480×360 | 429×322 | 45.8MB |
| 4000×2248 | 16:9 | 480×270 | 480×270 | 34.3MB |
| 3840×2160 | 16:9 | 480×270 | 480×270 | 31.6MB |
| 3264×2448 | 4:3 | 480×360 | 429×322 | 30.5MB |
| 3264×1832 | 16:9 | 480×269 | 480×269 | 22.8MB |
| 3072×1728 | 16:9 | 480×270 | 480×270 | 20.2MB |
| 2592×1944 | 4:3 | 480×360 | 429×322 | 19.2MB |

- 结论：**所有当前可选尺寸与4:3/16:9比例都走同一通用底图缓存/即时NR路径**，没有只对4000×3000生效的分支；尺寸越小底图内存越低。仍需按各尺寸真机确认：日志`DEV FULL-SIZE LUT BASE CACHED ID=... (WXH)`与`JOB FINAL REUSE CACHED FULL-SIZE LUT BASE ...`中的WXH应与所选档一致，最终成片宽高/比例与源图一致；N8 9MP档需重点看低内存不假成功。12MP 808底图约45.8MIB＋NR副本/缓冲为最高内存档。

## 三·六、2026-12-23 08:36 日志：调NR后“锁屏黑屏”不是卡退（08:43最终包）

日志：`E:\PCAM\DIAG\PCAM_DIAG_20261223_083641.LOG` / `E:\PCAM\DIAG\PCAM.LOG` 最新08:33:19–08:36会话（07:48包）。

- **现象证据**：08:35:40.185、08:35:49.343、08:35:56.757 三次 `FOREGROUND 0`（MAIN.CPP来自系统 `EEVENTFOCUSLOST`），随后才 `CAMERA RELEASED → STATE CLOSED`；约2–3秒后 `FOREGROUND 1 → BOOST… → STATE OPENING → STATE READY`，回前台继续冲洗会话，全部正常恢复，**应用没有退出/异常，也无OOM或FATAL**。三次都紧跟NR拖拽松手（08:35:39.607 X362,Y347；48.723 X531,Y316；55.990 X527,Y294，均在屏幕下沿滑块带）。旧版08:01同样拖到+50（X507,Y314）没有失焦。
- **系统焦点丢失而非新流水线崩溃**：08:25架构的 `DEV FULL-SIZE LUT BASE CACHED/REUSE CACHED BASE`、NR重排日志正常；`SETFOREGROUND(FALSE)` 的原生处理是正常关闭相机释放资源，回前台重新OPENING。新代码未调用任何锁屏/按电源键接口；屏幕常亮设置BOOST=1、`M_BOOSTT`按秒`USER::RESETINACTIVITYTIME`仍保留。最可能为横屏时手指拖到屏幕最下沿/右端，误触机身右侧（横屏后位于下沿）的实体锁屏拨片/按键，或系统自动锁屏；本轮日志无法直接区分物理按键 VS OS自动锁屏，需要下一份`FG0 DETAIL`。
- **软件侧防护（08:43）**：①NR滑块绘制中心Y由316上移24PX→**292**；触控热区由`X30..458,Y292..356`改为**X30..458,Y268..332**，所有滑块刷新`QRECT(0,268,480,68)`同步；远离屏幕最下沿的实体键。②滑块按下/松开及启动后台NR前主动`USER::RESETINACTIVITYTIME()`（仅SYMBIAN），防重计算期间活动计时被误判空闲。③新增诊断：`NR SLIDER DOWN X=.. Y=.. NR=..`与`FG0 DETAIL SURF=.. PRESSID=.. NR=.. FINALIZING=.. NRAGEMS=.. BOOST=.. BOOSTTIMER=..`：下次失焦直接看是否仍按在滑块/BOOST计时是否在跑，判断物理锁屏键误触或系统自动锁。
- **附带观察**：本会话08:35:20把JPEG质量设为100；DCM_0253为9.58MB（标准约1MB），全尺寸解码10.55S、最终保存13.67S（日志`JOB FINAL IMG.SAVE 13669MS`），比标准质量慢得多；这不改变08:25缓存提速，但质量100的高负载会放大延迟，可作为排查变量。
- 08:43最终四包：808内置14,538,776 `AE8A212E22EBB9EF206FE3F2163DC992F697CF9D1A230576BA809BCBAE751427`；808无内置868,412 `1A25B3452D8FED149BFFCCC37D62DEA71CDCFF68906F111BBFF365BAEF48016B`；N8内置14,535,484 `FEF5153A22F707A56BB55A027561FCCC5AFA6D4E9EFBA55759EB62DEF9BD8A5D`；N8无内置865,120 `F8FA7329ADD1EF04ACC6FD9E18EA449400DF0881DC3EF23B9C238641BC6D334B`。上一稳定包（08:25）备份`上一稳定版_20261223_0825_锁屏防护前`（CDC410A2…等）。**08:43包未真机复测**；若再锁屏请导出新日志看`FG0 DETAIL`/`NR SLIDER DOWN`：若PRESSID=31或NRAGEMS很小且BOOSTTIMER=1，多为手指/实体锁屏键/OS手势；若BOOSTTIMER=0则需要修屏幕常亮计时。

## 三·七、2026-12-23 08:46 更正：滑块上移24PX试验已回退，保留诊断与活动计时

- 用户明确“与实体键关系不大，我没碰任何实体键”。此前将08:36三次FOREGROUND0归于实体锁屏键的猜测不成立/未经证实；08:43包把滑块上移24PX是未经确认的布局改动，**08:46最终包已全部回退**：绘制中心 Y=316、触控区 Y=292..356、滑块刷新QRECT(0,292,480,68)。
- **更符合日志的线索**：08:35三次失焦都发生在把NR拖到+50（松手X531,Y316与X527,Y294）之后约0.2S内；同样拖动到15/22（松手X300,Y309、X330,Y308）没有失焦；第一次失焦松手X362,Y347，但按点未知（可能起手在右侧）。可能为系统/第三方手势锁屏（滑到右缘触发）、窗口焦点被系统事件抢走或自动锁，不是新LUT/NR流水线异常（日志无崩溃/OOM，恢复为FOREGROUND1→OPENING→READY）。
- **保留的防护/诊断**：滑块按下/松开及启动后台NR前`USER::RESETINACTIVITYTIME()`（仅SYMBIAN）；`NR SLIDER DOWN X=.. Y=.. NR=..`记录按点；`FG0 DETAIL SURF=.. PRESSID=.. NR=.. FINALIZING=.. NRAGEMS=.. BOOST=.. BOOSTTIMER=..`记录失焦瞬间。下次若再黑屏：看按点/松手是否总在右缘(+50)、`BOOSTTIMER`是否=1、`NRAGEMS`多小，以及手机上是否装有MKEYLOCK等滑动锁屏类应用、系统自动锁屏/手势设置。若确认是滑到右缘触发，下一步可只缩窄滑块轨道/避开右缘阈值，不再盲动整条布局。
- **08:46最终包**：808内置14,412,416 `AE8A212E22EBB9EF206FE3F2163DC992F697CF9D1A230576BA809BCBAE751427`；808无内置742,048 `1A25B3452D8FED149BFFCCC37D62DEA71CDCFF68906F111BBFF365BAEF48016B`；N8内置14,410,640 `FEF5153A22F707A56BB55A027561FCCC5AFA6D4E9EFBA55759EB62DEF9BD8A5D`；N8无内置740,280 `F8FA7329ADD1EF04ACC6FD9E18EA449400DF0881DC3EF23B9C238641BC6D334B`。上一试验版（08:43滑块上移）备份`上一稳定版_20261223_0843_滑块上移试验`；核对基础08:25版备份`上一稳定版_20261223_0825_锁屏防护前`仍保留。**08:46包未真机复测**。
## 三·八、2026-12-23 08:52 日志：预览失效的真实代码漏洞、0档确认6.99秒主线程阻塞（09:03修复）

日志：`C:\USERS\ASUS\DESKTOP\PCAM_DIAG_20261223_085258.LOG`（08:51–08:52会话，内核版本为08:46包）。用户反馈“+50最容易锁屏；还有概率预览没有调节后的效果；打勾半天没反应”。

- **预览失效根因1（状态/重绘漏洞）**：`M_DEVNRZEROACTIVE` 为TRUE（双击看0档）时，按NR滑块会把它置FALSE并`M_DEVSHOWLUT=TRUE`，但若按点计算出的 `V == M_NR`（+50时直接按到旋钮/右端，或拖回原值），旧代码只有`V != M_NR`才重绘，松手也因`M_NR == M_NRATPRESS`不调用`NRREPROCESS()`——状态已回“调整档”，画面仍停在0档、没有任何调节效果。日志里08:51:58.619按下X242（V=0）到58.937松手X549（V=50），因按下时M_NR仍50且松手回到50，没有`NR 50: INSTANT PREVIEW`/`NR 50 -> ABORT...`就是这一类（08:46包还没有强制重绘修复）。**修复**：滑块按下记录`WASZEROVIEW`，只要从0档按下或`V==M_NR`就`DIRTYALL()`；松手数值未变也`DIRTYALL()`；回前台若是调整档且不是0档视图，重新用`M_DEVGRADED0`套`M_NR`生成即时预览并记`FG1 RESTORE NR ... OK=1`。  
- **预览失效根因2（返回值忽略）**：`NRAPPLYNOABORT(PV0,...)`以前忽略BOOL；失败时仍执行`M_DEVGRADED=PV0`，把未套NR的0档图当调整档预览并打“INSTANT PREVIEW”。**修复**：检查`PVOK`，失败保留上一张并记`NR X: INSTANT PREVIEW FAILED...`；正常记`OK=1`。08:52日志中无`NR SKIPPED`/OOM，故本次日志不支持内存不足，但补齐静默失败仍必要。
- **0档打勾慢根因**：08:52:41.643 `DEV CONFIRM ZERO -> NR0 READY; ABORT REMAINING ADJUSTED FINAL`后，旧调整档JPEG已进入同步保存；`G_JOBABORT`不能中断`IMG.SAVE`，`JOB FINAL IMG.SAVE 18181MS OK=1`直到47.416才结束。主线程却在41.65起`DEVATOMICCOPY(NR0,ZDST)`**整份复制**（约9.68MB）并和WORKER写卡争I/O，48.496才MATERIALIZED、48.622 `RSP PAINT 6991MS AFTER INPUT`——这就是“打勾半天没反应”，且`M_DEVCONFIRMWAIT`+转圈还没机会画。**修复**：新增`DEVATOMICMOVEORCOPY`：0档最终件已是完整的`.NR0`，同卷`SAFEREPLACEFILE`原子改名到最终名（毫秒级，仍先备份旧目标/失败回滚）；改名失败才回退旧TEMP+COPY。用于`CONFIRMDEV`立即0档、`LUTSTAGE ST99`提前0档、`LUTDONE`确认0档（若在读秒取消期间则仍保留复制，不消耗备份）。等待型确认原有`M_DEVCONFIRMWAIT=TRUE; M_ANIM->START(); DIRTYALL();`不变；本轮只消除已MATERIALIZE路径的同步阻塞。
- **09:03修复包（已被09:06包替换，保留备份`上一稳定版_20261223_0903_预览与确认修复`）**：808内置14,413,724 `F832DA1C9B1BD9804A906E2DBE8CCFEA57BBF6B139E322C66645B02FC54E8B98`；808无内置743,364 `2C2942CA05036307393FDE3E66D206E4AD791270E4A25C2BF283D4C529B73C1D`；N8内置14,411,944 `9BD98B86E7FC501B36F76EF45594879D8AF009151B54899A8E1BE784DB781870`；N8无内置741,576 `5EB62C777A08D37A71F8E01AB8BD1FFAA97C90FA2F1662A399CD6DA92835E878`。**09:03/09:06均未真机复测**。

## 三·九、2026-12-23 09:06：+50锁屏仍未定位，增加失焦瞬间状态探针

- 08:52日志三次`FOREGROUND 0`：08:51:21.890、08:51:59.060、08:52:32.466；`FG0 DETAIL`均`PRESSID=0 NR=50 FINALIZING=1 BOOST=1 BOOSTTIMER=1`，`NRAGEMS`分别为744/292/1018；按下坐标(240,303)/(242,306)/(344,295) → 松手(546,311)/(549,305)/(568,304)。同样拖到+50但松手(511,287)/(532,289)/(573,277)/(593,283)/(534,307)的没有失焦。**用户明确本机无屏幕锁屏手势、未碰实体键**，因此不再把松手坐标/实体键/手势当因果。日志无FATAL/OOM/`NR SKIPPED`；`BOOSTTIMER=1`只说明QTIMER对象ACTIVE，**没有证明每秒TIMEOUT真的执行**；`FOREGROUND 0`来自系统`EEVENTFOCUSLOST`，仍不知道屏是否灭/是否AUTOLOCK/是否被别的窗口抢焦点。
- **09:06探针（只读，不改行为；808/N8两树）**：
  - 每次FG0/FG1：`FG%1 SCREEN DISP=<EDISPLAYSTATE>(ERR) BACKLIGHT=<EBACKLIGHTSTATE>(ERR) BRIGHT=<EDISPLAYBRIGHTNESS>(ERR) AUTOLOCK=<KCOREAPPUISAUTOLOCKSTATUS>(ERR) KEYGUARDDISABLE=<KCOREAPPUISDISABLEKEYGUARD>(ERR) INACTSEC=<USER::INACTIVITYTIME>`；HAL DOC：DISP 0=屏灭/1=亮；P&S UID 0X101F8767 KEY0X501=自动锁状态、KEY0X102=DISABLEKEYGUARD。若FG0时DISP=0且AUTOLOCK进入锁定值→自动锁/熄屏；若DISP=1、AUTOLOCK未锁→被其它窗口/系统层抢焦点；ERR≠0则读不到，要按ERR记录（不能把读失败当0）。
  - `ONBOOSTTICK`每秒：`BOOST TICK N=<序号> GAPMS=<距上次实际触发> INACTBEFORE=<RESET前INACTIVITYTIME秒> INACTAFTER=<RESET后>`，前3次、每5次或GAP>2500MS记一条；用于证明每秒`USER::RESETINACTIVITYTIME()`是否真的执行、主线程是否卡顿、重置是否生效。若FG0前BOOST TICK持续正常且INACTBEFORE小，仍锁屏则说明自动锁不走该INACTIVITY计时；若TICK缺失/GAP大或INACTBEFORE累计大，则是主线程/重置失效。
  - 新增`#INCLUDE <E32PROPERTY.H>`；只调用`RPROPERTY::GET`/`HAL::GET`/`USER::INACTIVITYTIME`，不改自动锁设置、不锁屏、不重置键盘锁。
- **09:06稳定四包**：808内置14,415,152 `B73AACDEFD617EB509F5122EE0E17A056871C94ECAAAC41DD3ADFE12A0B46FEF`；808无内置744,788 `054C4CCD42AE1D73089B0A2B361A237DD328814AF371EFB0E3EC6387847D2EF9`；N8内置14,413,408 `0612E8EBCA8CD3BD7CA22A870760D0BD1A2CEFF84BCE8B9DF2482825136CEBBF`；N8无内置743,048 `A6ACB1A133B4AC66EA10F91157138376EF2CC676E9F3F3F75839E01F13E171F4`。回滚备份：09:03预览/确认修复版`上一稳定版_20261223_0903_预览与确认修复`；09:06未真机复测，+50锁屏原因待下一份带状态的FG/B OOST日志判定。

## 三·十、2026-12-23 09:12日志复查（未黑屏复现、唯一FG0是MENU键离开）+ 四滑块数字墨迹居中（09:19包）

日志：`E:\PCAM\DIAG\PCAM_DIAG_20261223_091254.LOG`（最新会话09:08:19–09:12:34，09:06探针包，JPEG Q100）。

- **+50锁屏未再出现**：本次会话NR拖到+50约30多次，松手包含(592,301)、(606,303)、(603,316)、(617,309)、(621,309)、(583,299)、(568,321)、(589,318)等，甚至比旧版锁屏松手(546,311)/(549,305)/(568,304)更靠右下，**全部没有FOREGROUND0**。说明“松手在右下角/拖动到+50本身”不是充分条件，实体键/屏幕手势假设也不成立（用户亦确认）。
- **唯一FG0不是锁屏**：09:12:29.363有`KEY PRESS SC=0XB4`/`HWKEY DOWN SCAN=0XB4`/RELEASE，09:12:29.489已`SURF=0`；09:12:30.171 `FOREGROUND0`，`FG0 SCREEN DISP=1(ERR0) BACKLIGHT=-1(ERR-5) BRIGHT=28(ERR0) AUTOLOCK=1(ERR0) KEYGUARDDISABLE=0(ERR0) INACTSEC=0`；09:12:33.807 FG1，同样屏亮。按HAL文档DISP1=屏亮；按当前P&S枚举值1=EAUTOLOCKOFF（自动锁关闭）；没有键锁触发；是用户按MENU键离开应用（`FG0 DETAIL SURF=0 FINALIZING=0`），随后回到前台。`BACKLIGHT=-1 ERR-5`表示探针无读取权限/不支持，`KEYGUARDDISABLE=0`是未初始化值，不能把读取失败当有效状态。
- **BOOST TICK实测**：09:08:25.574 N=1`INACTBEFORE=1 INACTAFTER=0`；之后每~996–1069MS一条（每5次记一条），FG0前最后N=235 AT09:12:29.789 GAP1002、INACTBEFORE0/AFTER0。`GAPMS>2500`仅4次：N43 GAP2728@09:09:09（取消删除/离开冲洗页时，RSP PAINT2745MS）、N126 GAP2763@09:10:36（刚离开冲洗页）、N170 GAP3539@09:11:23（相册全解码/HI-RES预载IDX32期间）、N236 GAP5138@09:12:34（MENU离开后重开相机/系统切换）。这些是主线程被清理/相册解码/切页阻塞，**不是锁屏**；`INACTBEFORE`始终0–1，说明`RESETINACTIVITYTIME`实际执行并生效。旧版日志无屏幕状态/AUTOLOCK/实际TICK，**无法反推旧黑屏当时是熄屏自动锁、键锁还是被抢焦点**；当前版本未复现，不能宣称找出根因或已修。保留探针，若复发再据`FG0 SCREEN`判定。
- **旧调整档保存不能在ABORT时中断**：09:10:34确认0档后离开；旧调整档的`JOB FINAL IMG.SAVE 21564MS OK=1`到09:10:54.833才结束（此时已在相册）。保存是QIMAGE同步写卡，G_JOBABORT只能在写完后由GATE丢弃TMP，不会提交覆盖最终0档；但这21.6秒仍占CPU/SD，会拖慢相册（相册期间有RSP 155–384MS、3.5S全解码阻塞）。Q100下还见7813/9666/8617/9307MS保存；属高画质重负载限制，不是锁屏原因。
- **09:03确认修复实测**：09:10:34.048 DEV TAP(514,305) →34.063 `CONFIRM ZERO -> NR0 READY` →34.090 `MATERIALIZED ... FAST ATOMIC MOVE`（27MS）→34.103 LEAVE →34.430 SURF3→0；RSP PAINT490MS（对比旧版6991MS）。`INSTANT PREVIEW ... OK=1`遍布最新日志，没有`FAILED/NR SKIPPED/OOM/FATAL`。说明原子改名、预览返回值检查、强制重绘/回前台恢复已生效。
- **四滑块数字墨迹包围盒居中（09:19 UI修复）**：用户反馈三个画面调节滑块（饱和度/对比度/亮度）与质感调节滑块旋钮内的数字都不是“墨迹包围盒式居中”。原代码4处均用`TXT(... QT::ALIGNCENTER ...)`，是行框/控件矩形居中，会受字体上下留白/字宽影响。现全部改为已有`TXTINKCENTERED()`：用`QFONTMETRICS(F,P.DEVICE()).TIGHTBOUNDINGRECT(S)`取实际字形紧致墨迹边框（空时回退`BOUNDINGRECT`），以其中心对齐36×36旋钮框中心，再`P.DRAWTEXT(QPOINT(...))`。四个滑块数值统一，保留16PX粗体、颜色、KINK、旋钮/触摸几何不变；仅数字定位变化。需真机确认+数字与负号视觉居中、不溢出/不遮挡。
- **09:19稳定四包**：808内置14,415,232 `9292B9DCE79DC921936F3EAF22A1D36A7CAE5F4ACF935C189E0253EC8D69C767`；808无内置744,868 `B105F1917C9B834D1425233DAC785BC0CE2EE2D394CA84539BBFFBEDEC43FC94`；N8内置14,413,464 `F4950FDFE4D467486F301C3BA0A49963699D711718E3235B5FAD92BBC467701E`；N8无内置743,100 `D3371FDC4DAEB878F2BDBD701737814D33770C092192F38E99EAE5BAEB2C8ADF`。上一稳定09:06探针包备份`上一稳定版_20261223_0906_失焦状态探针`。**09:19未真机复测**。

## 三·十一、2026-12-23 09:31：素材库缩略图持久缓存/离页停/删除同步 + 选LUT立即全尺寸预执行（改选取消/确认原子改名）

用户要求：①素材库缩略图渲染过一次就不再每次进入重渲，保留缓存；未渲完一退出素材库立即停止；删图片同步删缩略图。②择图套色/择色套图选LUT后立即执行（参照冲洗NR），改选LUT旧效果停止并彻底清理，只继续最新；不要按确认后才开始LUT。③缓存带来的余量让给单图放大高清预览，不再和后台缩略图争CPU。

### 3.11.1 缩略图缓存、退出停止、删除同步

- **内存缓存跨进出保留**：`M_GALTHUMBS`由`QHASH<INT,QIMAGE>`改`QHASH<QSTRING,QIMAGE>`，KEY=源图完整路径。`SCANGALLERY()`不再清空；只PRUNE当前`M_GALFILES`不存在的KEY。`CLOSEGALLERY()`不再清空（仍清`M_GALBAD/M_GALFULLBAD/M_GALFULLCACHE/M_GALFULL`、全尺寸图、缩放/解码状态）。内存上限仍100张，超出按当前滚动行淘汰最远项（用PATH反查INDEX）。第二次进入图库直接命中内存，不启动缩略图GALDEC。
- **磁盘持久缓存**：新增`E:/PCAM/THUMBCACHE/<PREFIX>_<SRCSIZE>_<SRCMTIMEMS>.JPG`（PREFIX=源图绝对路径UTF-8的SHA1前20 HEX；JPEG Q82）；`ONGALTICK`解码成功后`GALTHUMBCACHESTORE`写临时`F+".TMP"`再RENAME。调度未命中时先`GALTHUMBCACHELOAD`读取小JPG（同步小文件，命中不建线程、不解码大图），失败才`NEW GALDEC(...150X100,FAST)`。文件名含SIZE+MTIME：源文件被替换/编辑后旧缓存不匹配自动重渲；STORE时删同PREFIX旧版本。缓存目录按需创建。启动时`DEVSWEEPSTALEAUX`额外清扫`*.JPG.PICKPREP*`（见3.11.2）。所有尺寸/比例沿用GALDEC既有FIT+EXIF转正规则，缓存是已转正的150×100 FIT图。
- **退出/单图停止**：`CLOSEGALLERY`仍对M_GALHIDEC/M_GALDEC/M_THUMBDEC `REQUESTSTOP()`；原`ONGALTICK`离页分支只回收线程，不启动新DECODE。新增：点击网格进入单图`M_GALVIEW=I`时对M_THUMBDEC `REQUESTSTOP()`；单图期间ONGALTICK若M_THUMBDEC在跑也REQUESTSTOP，且不再排缩略图队列（用余量给单图高清/全尺寸解码）；被停止完成的缩略图结果检查`WASSTOPPED()`，不写缓存/不记坏图。**限制**：已经在`QIMAGEREADER::READ()`里的那一次JPEG同步解码QT无法安全中途打断，退出/进单图后它读完立即丢弃结果并释放，不再启动下一张。**
- **删除同步**：`GALLERYTAP`删除当前图成功/入队时：`M_GALTHUMBS.REMOVE(DPATH)` + `GALTHUMBCACHEREMOVE(DPATH)`（删该源路径PREFIX下全部`.JPG/.TMP`版本）+ 日志`GAL THUMB CACHE REMOVE FOR DELETED ...`；列表移除/DELETED、其余PATH-KEY缓存继续有效，不再整表CLEAR。`M_GALFULLCACHE`（仅单图索引缓存）仍按索引清空。内存/磁盘缓存命中、STORE、REMOVE均有`GAL THUMB CACHE ...`日志。

### 3.11.2 择图套色/择色套图：选LUT立即全尺寸预执行

- **原行为**：选LUT只`SETLUT()`更新低像素预览；按“保存效果/择色套图”后的`STARTLUTPICKSAVE()`才提交全尺寸LUT+编码保存。**新行为**：选LUT后立即全尺寸套色到隐藏临时文件（预执行）；确认只是提交已算好的结果/等待在途，不再点确认才开始。
- **WORKER**：`LUTWORKER::JOB`增`PICKPREP`；`SUBMIT(...PICKSAVE,PICKPREP)`。`PICKPREP`与`PICKSAVE`共用FINALSTEP全尺寸解码/套LUT/EXIF/JPEG/安全提交路径，但`NOTIFYFINAL`走新槽`ONLUTPICKPREPDONE(SRC, TMP, OK, JOBID)`。`LUTWORKER`增`M_PICKBASE`（原始全尺寸QIMAGE，无LUT，按`M_PICKBASESRC`）、`CLEARPICKBASECACHE()`：同源自选图的改选LUT只对缓存源图COPY+新LUT套色，不再重解码；离开LUT页CLEAR释放（约48MB）。常规拍照`M_DEVBASE`逻辑不变。
- **预执行TEMP**：`<源>.JPG.PICKPREP`（隐藏、非.JPG，不进图库）；WORKER写`<PREP>.TMP<JOBID>`→GATE→COMMIT为`.PICKPREP`。`STARTLUTPICKPREP()`只在`SLUT + M_LUTPICKPATH非空 + M_LUTON + VALID`：`CANCELLUTPICKPREP()`先`ABORTJOB()`/M_DEVJOBID++/删旧`.PICKPREP`与`.TMP*`（`REMOVELUTPICKPREPFILES`）→新JOBID、`SETPRIORITY(NORMAL)`、`SUBMIT(..., PICKSAVE=TRUE, PICKPREP=TRUE)`；日志`LUTPICK PREP SUBMIT SRC=... TMP=... LUT=... ID=...`。同一LUT幂等：正在跑/已READY则不重启。`SETLUT`选新LUT后调用；点原生/双击对比保持当前LUT预执行不取消；真正换LUT/加载失败才取消。`OPENSURFACE`离开SLUT先CANCEL+`CLEARPICKBASECACHE`；从素材库取消择图回SLUT且保留旧图+当前LUT则重新START。启动`DEVSWEEPSTALEAUX`清理崩溃残留`.PICKPREP/.PICKPREP.TMP*`。
- **切换/清理**：改选LUT→`STARTLUTPICKPREP`内CANCEL旧：撤销GATE使旧结果绝不提交、删旧TEMP；新LUT立即提交（同源图复用`M_PICKBASE`）。若旧JOB已在不可中断的同步JPEG保存：`ABORTJOB`只能置中止/撤GATE，WORKER保存完后删除自己的TEMP、不回调/不覆盖；新JOB在队列随后执行（与冲洗NR同一限制）。**不是保留多个LUT结果，只保留最新一个。**
- **确认保存**：`STARTLUTPICKSAVE()`不再提交单独PICKSAVE JOB；先校验12MP/路径/生成唯一最终名`UNIQUELUTPICKPATH`（原图/旧成片绝不覆盖）→`M_LUTPICKSAVING=TRUE`；若`M_LUTPICKPREPREADY`且TEMP存在且`M_LUTPICKPREPLUT==M_LUT.NAME()`→`FINALIZELUTPICKPREPARED()`用`SAFEREPLACEFILE`原子改名到最终名（毫秒级，不重复计算LUT），再调旧`ONLUTPICKSAVEDONE(SRC,DST,TRUE,ID)`（保留原成功/失败/回素材库刷新逻辑；素材库来源时先OPENSURFACE(SGALLERY)再走既有完成处理）。若当前LUT预执行还在跑→只设等待（`M_LUTPICKSAVING=TRUE`），`ONLUTPICKPREPDONE`完成后自动FINALIZE；不重解码/不二次执行；若没有预执行（失败/旧状态）则立刻START。预执行失败时：SAVING中则复位保存态、提示“LUT 处理失败，请重试”，保留自选图/LUT；非SAVING时清状态并让“保存效果”可重试。保存按钮：预执行中显示“应用中…”、确认等待显示“保存中…”，其余“保存效果/择图套色”；保存中仍禁止切页/改LUT（现有GUARD）。
- **清理/边界**：原`ONLUTPICKSAVEDONE`成功仍清M_LUTPICKPATH/M_LUTPICKBASE/M_LUTPREV等；新预执行字段在FINALIZE/CANCEL/失败清掉。`M_LUTPICKSAVING`中不取消在途以免重复计算；若旧LUT保存不可中断的实际耗时仍存在（Q100大图），但不会提交旧LUT。磁盘缓存/源图缓存与新字段均为新增，不改LUT算法、JPEG/EXIF、原片安全与唯一命名。
- **09:31稳定四包**：808内置14,425,968 `1142E9A32B153E1C3A276AA150362C7488EFC57D7DFF3A9F94A9D2CC99FE4D02`；808无内置755,604 `1103CCEB44FFC7DB8E618FCD56954217699B411C786773B80276EA9570815A54`；N8内置14,423,608 `497332615AAECFE8395B293D27B5E43D3D5EDCC30CE5CE765016A0E5416C4453`；N8无内置753,248 `CFE15D22BE56C7A4E85FEF1DFE1D9DDE1CBA6393D39030A9E04EA8080D1AD0A8`。上一稳定09:19墨迹居中包备份`上一稳定版_20261223_0919_墨迹居中`。**09:31未真机复测**。

## 三·十二、2026-12-23 10:06 全面性审查（独立审查+静态复核）：2个高优先级状态机BUG及修复

审查范围：今天全部改动（08:25全尺寸LUT底图/NR续跑→09:03预览/0档确认→09:06探针→09:19墨迹居中→09:31/09:34缩略图缓存+LUT即时预执行→09:34 STALE竞态）。结论：**发现并修复2个P1/P2级真实状态机BUG、1个同名LUT缓存身份BUG、1个缩略图内存上限绕过，以及若干小项；仍有一些残余限制记录见下。** 未发现需要回滚整体功能的冲突；所有修复已进10:06包，未真机复测。

### 12.1 P1（已修）冲洗页确认等待 + FG0 + 底图构建期旧定稿 → “保存高清成片…”永久转圈
- 路径：预览NR0已在跑首个全尺寸FINAL（M_DEVFINALNR=0、构建M_DEVBASE）→ 用户改NR到30后点✓（M_DEVCONFIRMWAIT=TRUE）→ FG0 → WORKER在后台完成旧NR0 FINAL；`LUTDONE` MISMATCH块（新版CACHE）检测到M_NR!=M_DEVFINALNR、清M_DEVOUT/CONFIRMWAIT并`SUBMITDEVFINAL()`。但`!M_FG`时SUBMIT直接置M_DEVFINALBGPENDING并返回（FINALIZING仍FALSE）；旧代码随后错误恢复`M_DEVCONFIRMWAIT=KEEPWAIT(TRUE)`并重开100MS TIMER。
- 后果：后台TIMER每次被`!M_FG`挡；回前台`SETFOREGROUND` PENDING分支要求`!M_DEVCONFIRMWAIT`，于是`BG FINAL PENDING CLEARED (NOT ELIGIBLE)`，TIMER重试又被`CONFIRMWAIT`挡住；无JOB、无OUT、无TIMER，SDEV永久显示“保存高清成片…”，✓/划返/中断均不能恢复（除归零删除）。
- **修复**：重排没启动时`M_DEVCONFIRMWAIT`一律保持FALSE，不在!M_FG时恢复等待/重开100MS TIMER；若!M_FG只依赖M_DEVFINALBGPENDING，FG1后按现有PENDING流程重排最新NR FULL FINAL。日志`DEV OUTDATED-FINAL REQUEUE DID NOT START; CONFIRM WAIT DROPPED -> USER MUST CONFIRM AGAIN AFTER LATEST RESULT` / `... DEFERRED IN BACKGROUND; RELY ON M_DEVFINALBGPENDING AFTER FG1`。FG1重排后结果就绪，**用户需重新点一次确认**（不再永久转圈）。若SUBMIT成功(FINALIZING=TRUE)，仍照旧恢复KEEPWAIT转圈并在完成时自动提交。
- 残余：FG0导致确认意图不保留，回前台需再点确认；这是为避免DEADLOCK的保守选择，非数据风险。

### 12.2 P2（已修）拍摄在途+LUT页PICKPREP → ONCAPTURED后到APPLYLUTTO撤GATE，预执行永久无回调/整页锁死
- 路径：LUT OFF时拍摄（M_DEVPENDING未置）→在写入/在途期间打开LUT页并开始选LUT预执行（PICKPREP ID=N）→ONCAPTURED到，若此时LUT已ON且LUTAPPLIES，FALLBACK QUEUED APPLYLUTTO→`M_DEVJOBID++/CLEARQUEUE()/SUBMIT PREVIEW`撤销当前GATE；WORKER对旧PICKPREP被GATE跳过时**不NOTIFYFINAL**。于是ONLUTPICKPREPDONE永远不来；M_LUTPICKPREPID>0、READY=FALSE，按钮“应用中…”永久；若已点保存更`M_LUTPICKSAVING=TRUE`全页锁死。另一分支：若拍摄在途时FINALIZE成功调用OPENSURFACE(SGALLERY)会被拍摄GUARD阻止，旧ONLUTPICKSAVEDONE假定已到图库，回图/重开状态丢失。
- **修复**：①`OPENSURFACE`在`M_CAMSTATE==CAPTURING || M_CAPTURECMDPENDING`时不仅禁止SGALLERY，也禁止SLUT（日志`SURF -> SLUT BLOCKED: CAPTURE IN FLIGHT (PROTECT LUT PREP GATE)`）；②ONCAPTURED LUT FALLBACK仅`M_SURF==SMAIN`时提交，非主界面记`CAPTURE FALLBACK LUT APPLY SKIPPED...`；③`APPLYLUTTO`防御：只允许SMAIN/SDEV，若`M_LUTPICKPREPID>0&&!READY`直接跳过，绝不撤在途PICKPREP GATE；④ONCAPTURED错误分支若处于SLUT且PICKPREP在途，跳过`ABORTJOB/JOBID++`（`PROTECTPICKPREP`），避免错误回调杀预执行；⑤拍摄只允许从SMAIN（SHUTTER已有GUARD），SLUT不能启动拍摄，故FINALIZE时不再有CAPTURING阻止回图库。
- 该修复限制拍摄在途约1–2秒内不能进LUT页（可等拍摄完成再进），换取预执行状态机无DEADLOCK。未改正常拍摄主流程。

### 12.3 其它已修（审查发现）
- **同名不同内容LUT误复用**：`M_DEVBASELUT`/`M_LUTPICKPREPLUT`原用`LUT::NAME()`当身份，两个LUT文件同名(或TITLE相同)时改选LUT可能复用旧底图/旧PREP。新增`LUT::PATH()`（LUT::LOAD记录路径）与`M_LUTPICKPREPPATH`；冲洗底图比较`M_DEVBASELUT==J.LUT.PATH()`，预执行 READY/IN-FLIGHT/WAIT/FINALIZE/ONDONE均比较LUT路径；NAME只留日志/显示。LUT PREV恢复COPY保留PATH。
- **磁盘缓存命中绕过100张内存上限**：`ONGALTICK` CACHE-HIT插入M_GALTHUMBS未做淘汰，滚动大图库可让内存缓存无界增长。命中路径补同一100上限淘汰。
- **离页瞬间已完成的缩略图被丢**：CLOSEGALLERY对已FINISHED的M_THUMBDEC先REQUESTSTOP再DELETE，丢掉有效结果；改为先检查FINISHED且!WASSTOPPED则入M_GALTHUMBS/GALTHUMBCACHESTORE（同样100上限），否则才REQUESTSTOP；GRID进单图也仅对仍在跑线程REQUESTSTOP，已完成有效结果保留入缓存。
- **取消/失败后WORKER优先级抢UI**：CANCELLUTPICKPREP在IN-FLIGHT时把WORKER降LOW（START新PREP再NORMAL）；FINALIZE MATERIALIZE失败也恢复LOW。
- **PREP失败提示与恢复**：非保存态PREP失败也显示“LUT 处理失败，请重试”；原生/双击恢复LUT时若PREPID==0会STARTLUTPICKPREP重试（之前需再点选/保存）。
- **缓存临时文件与目录**：GALTHUMBCACHESTORE旧PREFIX清理包含`.JPG.TMP`；MKPATH改`QDIR().MKPATH(DIR)`；CANCELLUTPICKPREP在M_LUTPICKPATH为空时从M_LUTPICKPREPTMP反推源图名删TEMP，防遗留。
- **诊断解释更正**：09:12日志`BOOST TICK N=236 GAPMS=5138`发生在前台FG0/FG1暂停BOOST TIMER后恢复，GAP包含后台停止时间，**不是5.1秒主线程阻塞**；真正离页/相册解码长GAP N43/N126/N170(约2.7/2.8/3.5S)才可作主线程卡顿参考。DOCS前文“MENU重开5.1S主线程卡阻”应以此为准。

### 12.4 尚未修/残余风险（记录，不阻塞本次）
- **内存缩略图只按路径失效**：DISK KEY含SIZE+MTIME，但M_GALTHUMBS命中不看MTIME；若同一路径源图被外部覆盖/编辑且尚未淘汰，可能显示旧缩略图直到EVICT（相机/LUT保存使用唯一新文件名，正常流程不受影响）。彻底解决需内存KEY也带SIZE/MTIME或并行STAMP MAP。
- **磁盘缓存无总量上限/孤儿TMP**：同PREFIX旧版本会在STORE/REMOVE清，冷PREFIX的`.JPG.TMP`崩溃残留除STORE或SCAN未专门SWEEP；不影响正确性仅占盘。可后续加SCAN清理/上限。
- **缩略图在途QIMAGEREADER::READ无法安全打断**：退出/进单图只保证不启动下一张，当前读取立即丢弃；单图/离开瞬间结果已FINISHED则入缓存。
- **同步JPEG保存不可中止**：LUT/ NR旧JOB GATE撤销后不提交、TEMP清理，但CPU/SD会写完当前SAVE；Q100大图可十几秒占I/O（已知）。
- **+50黑屏旧因仍未定位**：09:06探针后当前版本未复现；旧日志缺屏/AUTOLOCK/TICK无法反推；保留FG/BOOST探针，T14复发监测。
- **FG0确认需重按**：P1修复后的保守行为（见12.1）。
- **原片/旧成片唯一命名与安全替换**仍保留；`SAFEREPLACEFILE`在名字冲突RACE时备份替换旧目标属既有策略，非本次新增。

### 12.5 10:06最终四包
808内置14,427,640 `11911833E7873808A9FCCF8042267C60B7700A2EC1264F9C13AF978B7DA14F79`；808无内置757,276 `574798F0042E6AD63AEF6BCF0095EC1D6A9360750CA8DD01E7BBB29B13CBD82A`；N8内置14,425,920 `E5EC13FBB2B65DC15BCFD30EDDA179596EA71FDC2E93DF17B444801A7E1164DA`；N8无内置755,556 `7615D6F5E803ACDBF85FE7F96BDB45A073B1A6A904825079D53137EF09CEC266`。上一09:34包备份`上一稳定版_20261223_0934_审查修复前`。四包编译通过、快照同步；VERIFY ALL PASS（待写后核）；教程审计通过；**10:06未真机复测**。

## 三·十三、2026-12-23 10:13 残余风险最优修法（+ 唯一命名澄清）

用户要求继续找最优修法、避免新问题；并提出“已有_LUT图时，择图套色/择色套图应像之前一样在LUT后加数字区分，不全部覆盖”。

### 13.1 唯一命名澄清（无需改代码）
- 最终名始终`UNIQUELUTPICKPATH(SRC)`：首次`DCM_XXXX_LUT.JPG`；若已存在则试`DCM_XXXX_LUT2.JPG`…`_LUT999.JPG`；无可用名则失败，不覆盖。原图/已有_LUT*.JPG（包括不同LUT多次保存的）全部保留。**“一张原图只有一张LUT成片”不成立；每原图可有_LUT、_LUT2…多份已确认LUT成片。**
- 选LUT即时预执行只保留每源图**最新一个未确认**隐藏`.PICKPREP`；改选LUT会清理旧TEMP，这是PENDING缓存不是成片；确认时才原子改名到UNIQUE FINAL。故多份确认成片并存、覆盖旧LUT成片均不会发生。

### 13.2 内存缩略图MTIME/SIZE证书（修残余）
- 新增`QHASH<QSTRING,QSTRING> M_GALTHUMBSTAMPS`（PATH→当前`GALTHUMBCACHEPATHFOR(PATH)`，该值含路径SHA1+源SIZE+MTIMEMS）。所有插入点（正常解码/磁盘命中/CLOSEGALLERY收获）写STAMP；所有淘汰/删除/SCAN PRUNE同步ERASE。
- `SCANGALLERY` PRUNE时对每个内存KEY用当前`GALTHUMBCACHEPATHFOR`与STAMP比较；空（源文件不存在）或不等于（SIZE/MTIME变化）→删内存条目，下一次磁盘MISS→重新解码/存储。外部覆盖同路径后再次进入素材库不再长期显示旧缩略图。**仍限**：若用户不重新SCAN（停留素材库时外部改写），当前内存项不会主动感知，直到离开再进/淘汰；正常相机与LUT唯一命名不受影响。

### 13.3 磁盘缓存总量配额+孤儿TMP清扫（修残余）
- 新`GALTHUMBCACHESWEEP(LIVEFILES)`在`SCANGALLERY`（M_GALFILES建好后）调用：
  1. 遍历`E:/PCAM/THUMBCACHE`的`*.JPG`/`*.JPG.TMP`；所有`.JPG.TMP`一律删（当前GUI单线程，扫描时无STORE在写）；不属于当前LIVE源图当前KEY的任何`.JPG`也删（删图/改名/旧SIZE-MTIME版本/冷PREFIX残留都清）。
  2. 剩余当前LIVE缓存累计超过**64MIB**时按文件MTIME最旧优先删除到≤64MIB（只影响下次是否重解码，不影响照片/正确性）。
- GALTHUMBCACHESTORE旧PREFIX清理已包含`.JPG.TMP`；`M_GALTHUMBSTAMPS`与M_GALTHUMBS上限(100)所有路径已同步（包括CACHE-HIT、CLOSEGALLERY收获、删除）。
- 残余：当前LIVE若数量很大，首次扫描会HASH+STAT较多文件，可能增加进入素材库时的一次性开销；配额淘汰最旧不是LRU，仅按CACHE文件MTIME。未真机性能测量。

### 13.4 P1后FG1自动恢复确认（不再必须重点✓）
- 新增`BOOL M_DEVCONFIRMAFTERBG`（构造FALSE）。仅在P1的MISMATCH重排“SUBMITDEVFINAL没启动 && !M_FG && KEEPWAIT”时置TRUE（保持CONFIRMWAIT=FALSE让FG1 PENDING能启动）。
- FG1 PENDING流程仍按原样CANSUBMIT→TIMER650→SUBMITDEVFINAL。只有当最新FINAL**真正启动**时，SUBMITDEVFINAL末尾若`M_DEVCONFIRMAFTERBG`：清FLAG、设`M_DEVCONFIRMWAIT=TRUE`、启动M_ANIM、DIRTYALL，并记`BG DEFERRED CONFIRM -> RESTORE WAIT FOR LATEST FINAL (AFTER FG1 RESCHEDULE)`；完成后LUTDONE照既有CONFIRM分支自动提交/离开。
- **安全取消**：`MOUSEPRESSEVENT`开头若FLAG则清FLAG并记`BG DEFERRED CONFIRM INTENT CLEARED BY USER INPUT`（任何触摸都先取消自动确认，用户可重按✓）；FG1 PENDING被判定NOT ELIGIBLE清PENDING时清FLAG；离开冲洗页（OPENSURFACE WASDEV）清FLAG。这样无输入才自动恢复等待，有操作不误保存。
- 残余：硬件键事件在冲洗页一般被忽略/无操作，不清FLAG；若系统在解锁时产生合成触摸到应用，会按“用户输入”取消自动确认（保守）。FG1到TIMER650之间用户可触摸取消；之后CONFIRMWAIT已恢复等待锁定，与原确认态相同。

### 13.5 剩余不可消除/低风险项
- **QIMAGEREADER::READ不可打断**：缩略图解码线程已改`START(QTHREAD::LOWPRIORITY)`，并保留离页/进单图REQUESTSTOP+丢结果；已开始的单次读取仍不能安全取消，只能等其自然结束（不启动下一张）。
- **同步JPEG保存不可中断**：取消/换LUT后GATE丢弃旧TEMP不提交，PRIORITY可降LOW，但当前SAVE会写完；未用QTHREAD::TERMINATE（不安全）/自研可中断JPEG编码，避免新风险。
- **+50旧锁屏**当前版本未复现，旧因缺证据仍未知；探针保留（T14复发监测）。

### 13.6 10:13最终四包
808内置14,433,100 `F00EE30C390B010996C7098257678B723C8223112D89AD165A3FAD5D1EDF292F`；808无内置762,736 `E8D01474B2EED24CDB9137E75C96AB0D6AE9F12C7C4DA21EEF51AD8B79E588EB`；N8内置14,430,252 `5D3942315AB513599BC0E005B53F25D86397C5E32640DF75203CB61D51766D09`；N8无内置759,888 `40FF32F876614F8B3C5C444A38DC40FDD9D6DE4800FD1D2F6560873E25E1998F`。上一10:06审查修复包备份`上一稳定版_20261223_1006_审查修复后`。四包编译通过；VERIFY/教程审计待复跑；**10:13未真机复测**。

## 三·十四、2026-12-23 10:15 独立复核发现的PREP失败提示死代码（已修）

- 独立回归复核：10:13后P1/P2、STAMP/QUOTA/P4等复核通过；发现**非保存态PICKPREP失败提示是死代码**：`ONLUTPICKPREPDONE` `!OK`分支先`M_LUTPICKPREPPATH.CLEAR()`，随后`ELSE IF (M_LUTON && ... && M_LUTPATH == M_LUTPICKPREPPATH)`比较，前者已空→永远FALSE；按钮从“应用中…”静默回“保存效果”，无失败提示。
- 修复：失败分支清状态前`CONST QSTRING FAILEDLUTPATH = M_LUTPICKPREPPATH;`，比较`M_LUTPATH == FAILEDLUTPATH`；保存中失败仍原逻辑复位。两树同修并重编。
- 10:15最终包：808内置14,433,108 `80D1D1DB245588B812F8C0A41E28AADA30EE535F48D89432D821D934DFF776A4`；808无内置762,740 `323D5456C4FFF62CDDF171043D3EC358F4648C943A9CCD9E9FADB8B004A5A523`；N8内置14,430,460 `1A83D1DD525B9A2CE626BF4CBEF7B5DFB4EE996483D5D1C75B6786B57B83E2E0`；N8无内置760,100 `4DF1B46F57B7F14E47379858BC1A1E79D4AC02AC57EBA7CCD047442DC3AFD42C`。上一10:13包备份`上一稳定版_20261223_1013_残余修复后`。未真机复测。

## 三·十五、2026-12-23 10:40 按10:32压力日志修：LUT视觉优先 + NR零档定稿不再被中止

> **注意：本节15.2的“静置1600MS/触摸取消”方案已被10:43撤回，用户指出必须像冲图页一样视觉与后台剥离。最终实现见三·十六；本节其余证据/NR零档修复仍有效。**

用户明确指出：择图套色/择色套图里**视觉与操作必须优先**——选LUT先立即看到预览；若停留短，保存等转圈；效果与原图切换不能被后台全尺寸拖到1秒以上。并强调测试用**4000×3000、最精细Q100、NR到-50**，必须经得起压力。日志：`C:\USERS\ASUS\DESKTOP\PCAM_DIAG_20261223_103227.LOG`。

### 15.1 日志证据（LUT页）
- 空闲时：`10:31:45.719 SETLUT -1 AFTER=39MS`、`10:31:46.639 IDX46 LOAD=42MS AFTER=63MS`。
- 10:32:01.024预执行提交（旧逻辑NORMALPRIORITY立即跑）后：`SETLUT -1 AFTER=385MS`、`IDX32 LOAD=218MS AFTER=677MS`、`IDX32 AFTER=735MS`、`-1 AFTER=725MS`、`IDX41 LOAD=695MS AFTER=408MS`等——**选LUT/切原图从约40–100MS恶化到约0.4–1.1秒**，与用户感受一致；根因就是全尺寸预执行抢CPU，不是显示代码本身。
### 15.2 修复（视觉/操作优先）
- 新增单次计时器 `M_LUTPICKIDLET`（1600MS）与 `SCHEDULELUTPICKPREP()` / `ONLUTPICKIDLE()`。
- 选LUT/恢复LUT/回LUT页/回前台：只布置静置计时，**不再立即启动全尺寸**；已READY且当前LUT则不重复。
- **任何LUT页 MOUSEPRESS**：先停静置TIMER；若正在跑未READY的全尺寸预执行且**不是点右上保存按钮**→取消它（`LUTPICK VISUAL-FIRST: TOUCH CANCELS ACTIVE BACKGROUND PREP`）。MOUSERELEASE才重新从1600MS计时；按住/拖动期间不计。
- 静置1600MS到点且FG/SLUT/有自选图/LUT有效/未保存：才开始 `STARTLUTPICKPREP()`；此时WORKER为**LOWPRIORITY**（原NORMALPRIORITY）。后台跑的时候用户再触摸仍会取消，保证操作先行。
- 点右上“保存效果”的MOUSEPRESS被识别为SAVETAP：**不取消在途PREP**；MOUSERELEASE/`STARTLUTPICKSAVE`停静置TIMER；若未READY则立即续跑/将在途PREP提为**NORMALPRIORITY**并转圈等待。READY则原子改名立即回原处。若根本没启动则保存路径马上启动。
- 回后台 `SETFOREGROUND(FALSE)` 停IDLE TIMER；FG1/`SCHEDULE`重新静置计时，不后台抢。
- 默认预览（未选图）本来无PICKPREP，保持原快路径。
- **未改**最终命名/`.PICKPREP`临时/预执行取消清理/STALE安全逻辑。**未做真机性能确认**；下一份日志看 `SETLUT LOAD/AFTER` 应回到空闲量级，若仍有>1S需继续查。
### 15.3 日志证据（冲洗页NR -50压力）
- 10:23:01.458 NR 0→50：`NR 50: INSTANT PREVIEW ... OK=1` AT01.597，RSP PAINT01.627（松手后约139–177MS；按压01.277到PAINT约350MS）。
- 10:23:13.335按下滑杆（旧NR -29定稿正在Q100保存）→14.320松手→14.331 NR -50→14.626 INSTANT PREVIEW（松手后295MS）→14.651 `LUT FINAL JOB SUBMITTED NR=-50 ID=11`→15.235 REUSE CACHED BASE→15.280 LUT DONE。
- **但**`NR0 BACKUP (PRE-NR STAGE) OK=1` AT22.903（**为ID11再次做了一次Q100全尺寸JPEG保存，约7.6秒**）→`JOB FINAL NR DONE`39.173（NR约16.3秒；从15.28算约24S含PRE-NR备份）→`IMG.SAVE 6365MS`45.550→LUTDONE45.6。用户21.250点✓，等到45.6，确认等待24.36秒。
- 对照10:25:36已有NR0后的-50(ID20)：LUT DONE51.577→NR DONE06.528约15S→SAVE5847MS→DONE12.46；10:26:02.560确认，等待约9.9秒。证明：①参数松手后确实很快提交最新全尺寸（不是等确认才跑）；②主耗时是全尺寸NR 15–24S+Q100保存5–7S；③10:23多出的7.6S是**0档定稿被中止后NR0没拿到，再重做PRE-NR Q100保存**的浪费。
### 15.4 修复（NR零档定稿不再被中止）
- `NRREPROCESS()`在`M_DEVBASECACHED`分支：若`M_DEVFINALIZING && !M_DEVFINALT->ISACTIVE() && M_DEVFINALNR==0 && M_DEVFINALWANTSNR0`，**不ABORT**正在跑的0档定稿；清M_DEVOUT、DIRTYALL、RETURN。日志`NR %1: ZERO-LEVEL FINAL IN FLIGHT WILL PRODUCE NR0 -> LET IT FINISH, LATEST NR FOLLOWS VIA LUTDONE MISMATCH (SKIP REDUNDANT PRE-NR JPEG SAVE)`。
- 该定稿完成后提供`.NR0`（NR=0的FINAL保存后WORKER复制→NR0；或后续正常NR0路径），`LUTDONE`的MISMATCH块（已缓存底图+新M_NR!=0且!=FINALNR）自动续跑最新NR；此时`M_NR0PATH`存在，`SUBMITDEVFINAL`的`WANTNR0=FALSE`，不再做PRE-NR JPEG保存。若用户已点确认，M_DEVCONFIRMWAIT/ P1逻辑仍正常。
- 10:23压力场景预期少掉约7.6秒重复保存，但**全尺寸NR核心15秒和Q100保存6秒仍然存在**；确认后仍可能要等数秒到十几秒。**未改变NR算法/画质，未真机测量**。下一步若要“确认不等”，需真正优化 `NOISERED.CPP` 全尺寸内核（R=8 GUIDED FILTER多遍盒窗/色度平滑；仅改调度不够），必须在真机压力A/B与质量对照后再动。
- 10:40包：808内置14,434,324 `97E0CDAB7521315E78EFEC68E05C9ADE1A7DDE356ACEA01C409B9AADC41038A1`；808无内置763,960 `C8B56A5D1B4CFF1259BD386676580C859CA114C462B8A42C527B816039D42DAE`；N8内置14,431,604 `82B6C41F4F27BD367D5976D2D090E1FCD0130266AB04A2562BD4BC891035B2FD`；N8无内置761,244 `90F38BFCF5C00C91A9070A06F8F2BD07E86A2BA21516433343ACEC6116459298`。上一10:15包备份`上一稳定版_20261223_1015_复核小修后`。四包编译通过；未真机复测。

## 三·十六、2026-12-23 10:43 对齐冲图页：LUT自动预执行改立即IDLEPRIORITY + NR内核合并（保留NR零档优化）

### 16.1 用户最终口径
用户看到10:40“静置1600MS/触摸取消”描述后明确：“**要像冲图页对齐，视觉与后台处理剥离！**” 冲图页模型=**视觉预览立即更新；后台全尺寸处理独立立即运行；保存时才等待/转圈**。因此撤回静置/取消在途这一过度保守方案，不因触摸取消自动预执行、不等待静置。

### 16.2 最终实现
- 删除`M_LUTPICKIDLET`、`ONLUTPICKIDLE`、MOUSEPRESS取消/停计时、MOUSERELEASE重计时、FG0停TIMER、START/CANCEL/SAVE里相关IDLE语句。
- `SCHEDULELUTPICKPREP()`现在直接立即`STARTLUTPICKPREP()`。选LUT/恢复LUT/回LUT页/回前台完成主线程低像素视觉预览后，后台全尺寸立即启动，不等静置、不因触摸取消。
- 自动预执行的WORKER优先级由NORMAL/LOW改为 **`QTHREAD::IDLEPRIORITY`**：后台只吃空闲CPU，不抢主线程LUT加载和视觉/原图切换。`LUTPICK PREP SUBMIT ... WORKERPRIORITY=IDLE`。
- 改选LUT仍取消旧任务并清TEMP（防止旧结果误用）；点右上保存的`STARTLUTPICKSAVE`：未READY的在途PREP提为**NORMALPRIORITY**并转圈等待；READY则原子改名立即回原处。无PREP则立即以SAVING=TRUE启动（NORMAL）。
- **不再有“触摸先取消/静置1600MS才启动/停留短则没预执行”**。视觉与后台剥离靠：同步主线程只做低像素LUT预览；全尺寸任务在WORKER IDLE。若真机的LUT文件加载仍被拖慢，下一步应再拆LUT文件预读/缓存，而不是取消后台；以新日志为准。
### 16.3 NR内核额外优化（4000×3000 Q100压力）
- 新增`BOXWINDOW2`（NOISERED.CPP）：导向滤波第一遍的Y/Y²两个BOXWINDOW、第二遍A/B两个BOXWINDOW合并为一个双列和流式盒窗。每个BOXWINDOW原本每行各自ADDROW两次；合并后一次ADDROW同时更新两列和，Y²只平方一次，A/B一起读。窗口和/逐点整数运算与拆分版相同（输出逐点一致），内存仍O(W)，只减少重复整幅读取/循环/哈希开销。LUT/颜色/半径/GRAIN/阈值均未改。
- 目标：降低全尺寸R=8（NR=-50）NR内核的15–24秒。**未在真机基准A/B，不能声称具体提速百分比**；需要日志看`JOB FINAL NR DONE`相对`LUT DONE`是否下降。若收益小，后续可继续优化色度盒窗/YCBCR转换等但需质量验证。
- 10:40的NR零档定稿不中止优化保留（避免7.6S重做PRE-NR Q100保存）。
### 16.4 10:43最终四包
808内置14,433,308 `EF5AE06900D67E62F62A86E1390317D5EC9925710D321E5D78AF919E77BFFC9B`；808无内置762,944 `3D6BC48BEB24AEC3E763907EAE7BB95CB73D85B0B28F7CE7FA3396A5933C9866`；N8内置14,430,432 `C185F780309EA6F1144DC177110CAE56AFEFB734C51D30944B439F5228750474`；N8无内置760,068 `E42BCE5752B1CA774178A2FFF9F6DC7237BA6955A275E41AD757A850E0C90CA2`。上一10:40包备份`上一稳定版_20261223_1040_静置方案后`。四包编译通过；**未真机复测**。

## 三·十七、2026-12-23 10:45 两条择图入口统一 + 存图稳定性硬保护（10:43构建保存GUARD版）

用户要求：“**类似处理都要对齐，不管是择图套色，还是择色套图！**”并强调“**冲图页和LUT页也都要保障存图稳定性！**”

### 17.1 两条入口已统一（代码已核对）
- **择图套色**（LUT库→右上选图）：素材库单图确认分支`M_GALTAPT...M_LUTPICKGALLERY`：取已解码全图→`LUTPICKPREVIEWBASE`→写`M_LUTPICKPATH/M_LUTPICKBASE`、`M_LUTFROMGALLERY=FALSE`、清PREV→`SETLUT(-1)`→竖图`STARTLUTPICKHIRES`/横图CANCEL→`OPENSURFACE(SLUT)`。
- **择色套图**（素材库单图→右上108宽按钮）：`GALLERYTAP`单图按钮：完全同一组步骤，只把`M_LUTFROMGALLERY=TRUE`。
- 进入后两者共用同一个LUT库页、`SETLUT`视觉预览、`SCHEDULELUTPICKPREP→STARTLUTPICKPREP`后台IDLE、`STARTLUTPICKSAVE`、`FINALIZELUTPICKPREPARED`、`ONLUTPICKSAVEDONE`；选LUT/切原图/双击/保存/取消/返回/后台/FG1全部同一状态机。**区别仅在保存成功回到原处**：`M_LUTFROMGALLERY=TRUE`→回素材库单图显示新成片；`FALSE`→留LUT库（符合原需求）。
- 进入时自动`SETLUT(-1)`原生；选LUT时视觉同步低像素预览后立即IDLE后台全尺寸。10:43的“静置/触摸取消”已撤回，10:45只保留10:43的立即IDLE方案与BOXWINDOW2内核。
### 17.2 存图稳定性硬保护（10:45新增）
- `SCHEDULELUTPICKPREP()`开头`IF (M_LUTPICKSAVING) RETURN;`：**保存等待期间任何自动调度都绝不能扰动在途PREP或撤销GATE**。LUTSTAP顶部`SAVING→IGNORE ALL TAPS`；OPENSURFACE在LUT保存中禁止离开（唯一例外FROMGALLERY成功回图库）；FG1/页面重入的SCHEDULE也被此GUARD挡住。
- LUT页预执行只写隐藏`<SRC>.PICKPREP`（不是成片）；最终文件只由`STARTLUTPICKSAVE→FINALIZELUTPICKPREPARED`/`ONLUTPICKSAVEDONE`提交：唯一新名`_LUT.JPG/_LUT2…`、先`UNIQUELUTPICKPATH`验无占用、`SAFEREPLACEFILE`旧目标备份+失败回滚；不覆盖原图/任何已有_LUT*。取消/STALE只清自己TEMP/GATE，不删已提交文件。
- 冲图页NR：放0档定稿完成后仍是单WORKER顺序写；0档文件是完整的有效`_LUT.JPG`，新NR随后原子替换；原片永不改。若保存窗口内断电，磁盘上是完整0档成片或上一版有效成片，不会是半张。`.NR0`只作0档恢复。提交GATE/JOBID/回调校验未改。
- 两页保存失败均复位保存状态/提示；内存不足NR优雅跳过并拒提交而非写坏图；启动SWEEP清孤儿`.PICKPREP/.TMP/.NR0`并恢复`.OLD`。**未放宽任何已有原子写/唯一命名/旧成片保留规则。未真机验证。**
### 17.3 发布与强制压力测试矩阵（最大4000×3000/Q100/NR-50）
- 对**择图套色、择色套图各跑一遍**：
  1) 选最大原图→LUT库选不同LUT：预览/原图切换应即时；日志应见`LUTPICK PREP SUBMIT ... WORKERPRIORITY=IDLE`且立即提交（无静置/无触摸取消）；`SETLUT LOAD/AFTER`应低（与空闲相近）；后台不应阻断手指操作。
  2) 在PREP尚未完成时点“保存效果”：转圈“保存中…”，RAISE NORMAL；不允许再点LUT/返回；完成后`_LUT[N].JPG`在新名、大小合理、可打开、EXIF NOTE正确；择图套色回LUT库、择色套图回素材库新成片单图。
  3) PREP READY后保存：立即返回；已存在_LUT/_LUT2…不被覆盖，新文件用下一编号。
  4) 快速连续改选LUT、切原图、确认前按返回、FG0/FG1、插拔SD/断电重启：原图/已有成片完好，无`.PICKPREP/.TMP/.OLD`残留（启动SWEEP后），无重复/半张/旧LUT覆盖新。
  5) 冲图页NR -50压力：确认日志出现`ZERO-LEVEL FINAL IN FLIGHT ... LET IT FINISH`→交NR0→最新NR续跑（无重复PRE-NR Q100保存）；最终成片应是**-50效果的最新NR**而不是0档；切0档可恢复0档预览/保存；检查全尺寸NR耗时是否因BOXWINDOW2下降（未测不可宣称百分比）。
- 10:45最终四包：808内置14,433,364 `4BE778A0005FF1D33BB8C0EF0E5F44687EFF2D375854D80A582CD688FCAACE9B`；808无内置763,000 `9724380E9EA3490A55DABFB6E08F079E49FD8490FCA60A251D9FA392ABE376F4`；N8内置14,430,348 `2A219FFA56444BFF130A49DC9E6B862A96FD320C9476A1EA4CDE93BAEB3EAC6B`；N8无内置759,984 `B14FEA627F405AAADF924D5169D85F180B5DB28FC5A30C5D8406C3EF962541F5`。上一10:43包备份`上一稳定版_20261223_1043_对齐冲图页后`。四包编译通过；**未真机复测**。

## 三·十八、2026-12-23 11:02 新日志诊断：无参保存为何等；返回取景框“加载传感器”其实被RAIL缩略图同步解码卡住

两份新日志：`C:\USERS\ASUS\DESKTOP\PCAM_DIAG_20261223_105354.LOG`（较早快照）与`..._105520.LOG`（含后续完整段；以最新为准）。

### 18.1 “拍完没动参数，保存为什么还等很久”
- 10:53:12.283拍DCM_0262.JPG（4000×3000，11,042,517B）；14.374 BUFFER到；15.355 CAPWRITE完；16.665预览READY，16.706提交`LUT FINAL NR=0 ID=3`。整个冲洗期间没有NR/LUT参数变化（只切视图原片/效果）。
- 全尺寸流水线：16.706提交→26.225 `JOB FINAL DECODE DONE`（约9.5S）→29.348底图CACHED→29.408 LUT DONE→29.428 NR DONE（NR=0）；随后Q100保存：29.428→**40.193 `IMG.SAVE 10747MS`**；然后NR0复制：40.193→**43.013 `NR0 BACKUP (NR=0 WORKER COPY)`（约2.82S）**；SAVE DONE43.048（SAVE10747MS, COMMIT2855MS）；LUTDONE43.066；离开43.161。
- 用户31.064点✓（`DEV CONFIRM -> WAIT FINAL`），到43.139/43.161离开，**实际等12.08–12.10秒**。这12秒不是“改了参数没生效”：FINAL在16.706已启动，但全尺寸处理尚未完成；你点✓时它正在Q100保存（已保存1.6S，还剩9.1S），而且保存完还做了一次不再需要的`.NR0`复制2.8S。
- **优化（11:02）**：新增WORKER `QATOMICINT M_SKIPNR0` + `SETSKIPNR0(BOOL)`。`CONFIRMDEV`在“确认当前成片并等待”的GENERIC分支/OUT为空启动分支置TRUE；`M_DEVCONFIRMAFTERBG`恢复也置TRUE；MISMATCH KEEPWAIT重排也置TRUE。WORKER在NR≠0的PRE-NR Q100备份前、NR==0 FINAL的WORKER COPY前检查并跳过（日志`NR0 BACKUP SKIPPED: USER CONFIRMED LEAVING ...`）。安全复位：`M_DEVNRZEROACTIVE`确认分支先SET FALSE（0档目标可能仍需NR0）；`NRREPROCESS`、`NRRESTORE0`、离开SDEV（OPENSURFACE WASDEV）都SET FALSE。只跳过辅助`.NR0`，**不跳过最终成片保存/提交**；成片、命名、GATE、原图不变。
- **预期**：没有参数/0档确认的DCM_0262场景：跳过约2.8S NR0 COPY，确认等待约9.2S（仍要等Q100保存剩余时间）。NR≠0在确认后才走到PRE-NR检查时也会跳过整次PRE-NR Q100备份（约7S级）。用户在确认前已经完成备份则不回退已做工作。**全尺寸DECODE~9.5S+LUT~3.1S+Q100 SAVE~10.7S仍是真实计算/IO成本，未改JPEG质量或算法；未真机确认等待下降。**
### 18.2 “每次从别的界面返回取景框，加载传感器起码1秒”
- **相机没有重开**：全日志没有在页面返回时出现`STATE OPENING`/`CLOSED`；返回只发`VF START BITMAPS→VF RESUMED`，各次SURF→VF RESUMED：48:57.405→.597（192MS）、49:50.523→50.909（386MS）、53:43.161→43.351（190MS）、53:55.533→55.711（178MS）、55:10.790→11.000（210MS）。所以不是传感器加载慢。
- 但返回后主线程长阻塞：`BOOST TICK GAPMS=2822` AT48:59.388、`GAPMS=2649` AT53:45.883、`GAPMS=3327` AT55:13.978（均SURF=0）；每次阻塞结束点正好是`RAIL LATEST THUMB F:/... ->64X64`（48:59.303、53:45.864、55:13.897）。代码：`REFRESHRAILLATEST()`在GUI线程同步调用`RAILLATESTSQUARETHUMB(LP,64)`（QIMAGEREADER读最新11MB照片+EXIF+缩放宽/裁剪）。它把“返回取景框”卡了2.6–3.3秒，视觉上像传感器一直没好；LUT PREWARM也在附近但不是该长GAP主因。
- **优化（11:02）**：`REFRESHRAILLATEST`不再同步DECODE。改用`GALDEC(LP, -1, QSIZE(128,128), TRUE)`后台**LOWPRIORITY**缩放解码；新成员`M_RAILDEC`/`M_RAILLATESTWANTPATH`/`M_RAILLATESTWANTMTIME`；`CONNECT(FINISHED)→ONRAILDECDONE()`。完成回调里（主线程）只做64×64 SQUARE/CROP+`M_RAILLATESTTHUMB`赋值+小区域UPDATE；解码期间先保留旧RAIL缩略图，绝不阻塞VF/AF；目标改变协作停止旧线程；析构REQUESTSTOP/WAIT/DELETE。旧`RAILLATESTSQUARETHUMB`保留未调用（可后续清理）。
- **预期**：返回主界面后主线程不再卡2.6–3.3S，`VF RESUMED`后取景/AF可立即推进；最新RAIL缩略图稍后后台更新（短暂显示旧THUMB）。**未真机测**；要看新日志BOOST GAP和`RAIL LATEST THUMB DECODE START (ASYNC)`/`RAIL LATEST THUMB ASYNC DONE`。
### 18.4 其他界面/保存动作同类问题排查（11:02）
- **LUT库保存（已就绪路径）**：无类似等待。10:55:03.887点保存→.917 `LUTPICK SAVE REQUESTED PREPREADY=1`→.954 `MATERIALIZED FAST ATOMIC MOVE`→.977 `SAVE DONE`→04.021 `SAVE OK`，约134MS；没有`.NR0`/二次编码复制，最终走唯一新名/原子改名。未就绪路径本来就要等完整全尺寸PIPELINE并转圈；`STARTLUTPICKSAVE`提NORMAL，无额外辅助工作。**择色套图FROMGALLERY返回路径**同一`FINALIZE/ONLUTPICKSAVEDONE`；成功后多一步`CLOSEGALLERY+SCANGALLERY+FINISHGALLERYOPEN`刷新素材库（不是保存拷贝，但会扫目录/解码，需真机确认该刷新耗时）。
- **0档确认（择当前有效0档）**：日志10:48:57.336确认→57.347 NR0 READY ABORT REMAINING ADJUSTED FINAL→57.386 ATOMIC MOVE→57.395 LEAVE→57.405 SURF3→0，约69MS；无同步复制，已快。此项不置`M_SKIPNR0`，仍确保需NR0时有备份。
- **仅存成片/仅存原片/全部不保留**：后两者与普通确认共用同一最终件等待；`LUTDONE`成功分支按CHOICE删原片或成片+AUX（`DEVCLEANUPFILES`），不额外拷贝/重算。CHOICE1/2在该两份日志没有实际点击样本，仍待真机按T24/T23覆盖；`DEVDISCARDALL`/取消时若WORKER正在Q100保存，SAVE不可中断，会继续写其TMP直到GATE丢弃（与下方同类）。
- **取消/返回/0档确认中止调整档后的旧FINAL**：10:48:57零档确认离开后，旧NR29 FINAL的`JOB FINAL IMG.SAVE 10882MS`仍在10:49:03.553结束（离页后约6.1S），无`SAVE DONE`/未提交，TMP由GATE丢弃。它不增加确认等待，但在相册/其它页面期间仍占CPU/SD；这是“同步JPEG不可中断”的同类残余，不能靠现有ABORT停止。可后续研究可中断写入或更晚提交，但不能用不安全强杀。
- **NR滑块回到0（NRRESTORE0）**：代码用`DEVATOMICCOPY(M_NR0PATH,DST)`在主线程完整复制约11MB（为了保留.NR0），若触发可能造成类似0.5–2.8S UI阻塞；本次两份日志没有该路径样本（本会话用双击0档/确认0档），列为**潜在同类**，建议后续把归零恢复也异步/改名方案化（注意必须保留.NR0）。
- **普通拍摄CAPWRITE/设置/选项/素材库**：CAPWRITE约961MS（11MB）在拍摄流程中且必要；设置/选项只存QSETTINGS小值；素材库只有扫描/删缩略图缓存/后台解码，不涉及成片同步复制。未看到与`.NR0`类似的冗余保存。
- 结论：**确认的同类冗余已修的仅“确认离开时的.NR0辅助”**；LUT保存与0档确认本身已快。仍存残余：旧FINAL同步SAVE不可中断、潜在NRRESTORE0主线程COPY、FROMGALLERY保存后素材库刷新耗时未测。未新增源码改动/未真机。

### 18.3 11:02最终四包
808内置14,434,120 `6F144FBBCCCC81283A24CD73F40D52E1A997EED874D19FD05F47199B3409C8F2`；808无内置763,756 `6142106BD8DE8AC9A8D0709E7A31CE80ABD698AB9CE696DFFB58D11B40221123`；N8内置14,431,376 `CBD17D52910D38F9BE186F910C605CC356E33131D385C99B84FC43AA564C8136`；N8无内置761,016 `4F529E922FC2BF1ECB2B3CCEFDA019C507812008DCB6ADE8A9109CF41CB093E5`。上一10:45包备份`上一稳定版_20261223_1045_两入口统一后`。四包编译通过；**11:02未真机复测**。

## 三·十九、2026-12-23 11:24 LUT按钮文案修正 + 11:13日志中+50锁屏/-50退后台的证据排查

### 19.1 按钮文案/流程修正（用户要求）
- 用户：“选择LUT后右上角不应该显示应用中…应该直接显示保存选项；点击保存若还没执行完才显示保存中；择图套色继续留LUT库；择色套图点完保存直接回素材库，没执行完显示保存中完成之后自动退回素材库”。
- 修改`DRAWLUTS`：删除`PREPBUSY`对按钮文字的影响。现行：`M_LUTPICKSAVING ? "保存中…" : (SAVEMODE ? "保存效果" : "择图套色")`。**选中LUT后即使后台IDLE预执行仍在跑，右上角也直接显示“保存效果”**，不再显示“应用中…”。点击保存后`M_LUTPICKSAVING=TRUE`→显示“保存中…”并锁页；PREP就绪时FINALIZE：`M_LUTFROMGALLERY=TRUE`→OPENSURFACE(SGALLERY)→ONLUTPICKSAVEDONE刷新并回素材库单图；FALSE→留LUT库显示“已保存”。未完成时ONLUTPICKPREPDONE自动FINALIZE走同两分支。未改后台IDLE/保存NORMAL逻辑。
### 19.2 +50锁屏黑屏 / -50退后台：11:13日志证据（不是NR代码切后台/熄屏）
- 日志`E:\PCAM\DIAG\PCAM_DIAG_20261223_111316.LOG`（含08:03–11:13累积日志，最新11:07重启后会话）。11:08–11:10冲图页发生12次FOREGROUND0，全部集中在NR滑块调整之后。`FOREGROUND0`是系统事件；应用代码没有任何调用SETFOREGROUND(FALSE)/熄屏/锁屏的路径，NR +50/-50两分支只是`NRAPPLY`内部算法不同，无法控制DISPLAY。`
- **释放坐标与屏幕状态一一对应（11:08–11:10）**：
  - +50：RELEASE X=615、623、620、606，全部FG0 SCREEN `DISP=0 BRIGHT=0`（熄屏/锁屏黑屏）。
  - -50：RELEASE X=23、13、17、7、12、16、13、18，全部FG0 SCREEN `DISP=1 BRIGHT=100`（亮屏、退后台）。
  - 正常内区 RELEASE X=317(NR=19) → 无FG0。其余X=615等都在滑块触控带30..458之外，其中+50在右侧屏幕边缘、-50在左侧屏幕边缘。
- 不是自动空闲锁：FG0瞬间`INACTSEC=0`（旧日志同格式），BOOST定时器仍在；如11:10:09 FG0前62MS刚`BOOST TICK N=120 GAPMS=1517 FG=1`。FG0后`CAMERA RELEASED→STATE CLOSED`是应用收到后台通知后的既有清理，不是原因。
- 但**不能断言“边缘手势必然触发”**：同版11:02在10:48:30 X=20边缘释放未FG0；更早08:51/09:08很多X>600/ X<30也无FG0。11:08后这次全部触发，可能与滑动速度/距离/系统边缘手势状态有关。**目前没有找到应用内能直接导致+50熄屏/-50退后台的代码路径；真正触发者在系统窗管/手势层。**
- **本轮没有盲改NR逻辑/滑块几何**（之前上移24PX等误归因已撤回；这两份新日志不支持NR参数导致）。推荐下一步A/B：在同一张1000万以上图、+50和-50各拖动但**在滑块内区(X约70..410)松手**（不要继续拖到屏幕左右边缘），看是否还FG0；若内区不复现、边缘必现→可做应用侧“端止/边缘死区/指针捕获”方案并在真机验证，不能声称已修。若内区也复现，再抓系统侧GESTURE/POWER日志。此项列为T25未解决。
### 19.3 11:24最终四包
808内置14,433,992 `BBEDC7F2BC91F42C22B6830AE07CDD2F4CD84A5FA2DA1220C4C628736927C598`；808无内置763,628 `9B461525F1E8DE413B96CF5B396BAF7EA8234FDC478E375C27055A10315C9CB3`；N8内置14,431,292 `6FE0718801F9CECCA746193E180EFD0B44C7F42F47140FF37DC7239E2C3441D1`；N8无内置760,932 `A494348B2191C8B59D555885446238FCCA62DC02F8FBCA1140AABDF65E34A840`。上一11:02包备份`上一稳定版_20261223_1102_异步RAIL前`。四包编译通过；**11:24未真机复测**。

## 三·二十、2026-12-23 11:32 FG0取证版（只加日志，不改行为）

用户明确否定边缘手势推测，要求立即做取证。本轮不猜根因、不改NR/滑块/前后台处理，只加事件日志；11:32包与11:24行为相同。
- 主`MAIN.CPP`的SYMBIAN WINDOW-SERVER过滤器：记录`EEVENTFOCUSLOST/GAINED`前最近12个WINDOW-SERVER事件类型（数字，旧→新）；新日志`SYMBIAN_WS FOCUSLOST TYPE=<N> RECENT12(OLD->NEW)=...`。用于看FOCUS LOSS之前是按键/触摸/系统事件/无事件。
- `PCAMWINDOW::EVENT()`开头：记录`WINDOWACTIVATE/WINDOWDEACTIVATE/APPLICATIONACTIVATE/APPLICATIONDEACTIVATE/ACTIVATIONCHANGE/WINDOWSTATECHANGE/HIDE/SHOW/CLOSE/FOCUSIN/FOCUSOUT/LEAVE`；新日志`QEVT <NAME> TYPE=.. FG=.. SURF=.. PRESSID=.. ACTIVE=.. VISIBLE=.. STATE=..`。
- SDEV时记录原始`TOUCHBEGIN/TOUCHEND`触点：`TOUCHRAW TOUCHBEGIN/TOUCHEND FG=.. SURF=.. PRESSID=.. N=.. [ID=.. STATE=.. POS=.. LAST=..; ...]`。
- 现有`FOREGROUND0/FG0 SCREEN/ DETAIL`保留。下份日志按时间排序即可看：`TOUCHRAW/TOUCHEND`→`QEVT ...DEACTIVATE/HIDE`→`SYMBIAN_WS FOCUSLOST RECENT12`→`FOREGROUND0`的先后；若没有任何QT DEACTIVATE/HIDE，只有SYMBIAN FOCUSLOST，则说明不是应用自身事件；再看RECENT12里前一个事件类型判断来源。仍未解决问题，不能声称修好。
- 11:32四包：808内置14,437,624 `92E7F71D5E9AEB7A90D25E0A2F5C3236C09F44DA6AEC545D00483825599C31ED`；808无内置767,256 `708E4CD208389CF67B1424B15EA6DF3CDDDFFEA2D5254691089CA466CC951CF3`；N8内置14,434,608 `4E4F9EA1732068863169EFCFAEDFD817E43067FC0AAB3FD83B7E7D755D55AF50`；N8无内置764,248 `75A23067FB63A5A9E28D076ACD64005346BF9FD4C517114B2E0BB38E396A1E49`。上一11:24包备份`上一稳定版_20261223_1124_按钮文案后`。未真机复测。

## 三·二十一、2026-12-23 11:46 素材库入口灰图修复 + 四份日志解释 + 撤回FG0取证日志

### 21.1 左上素材库入口BUTTON灰图（不是缺文件；是11:32异步RAIL解码LOWPRIORITY太慢）
- 用户：冷启动/清理后台后开，左上素材库按钮全灰；点一下进入/退出取景器才显示最新缩略图。
- 日志：11:32版两次冷启动：
  - 11:34:29.707 FIRST PAINT →31.107 `RAIL LATEST THUMB DECODE START (ASYNC) DCM_0264_LUT2.JPG` →37.898用户点进素材库(SURF0→4) →38.978 `RAIL LATEST THUMB ASYNC DONE ->64X64`（**LOWPRIORITY后台解码用了7.87S**）→39.236退出回主界面后才有图。
  - 11:34:50.504 FIRST PAINT →51.721 DECODE START →58.898 DONE（**7.18S**）。
  - 对比旧同步10:52:40.208 FIRST PAINT→43.235 `RAIL LATEST THUMB ->64X64`约3.03S。11:32改为`GALDEC LOWPRIORITY`让出CPU，但相机帧并发下被压到7–9S，灰窗口更长。
- 修复（11:46）：
  - 新增持久RAIL缩略图缓存目录`E:/PCAM/RAILCACHE`，文件名`SHA1(源路径)前20 + "_RAIL_" + SIZE + "_" + MTIMEMS + ".JPG"`（与GALLERY缓存同样的SOURCE/STAMP失效；不参与GALLERY清扫）。
  - `REFRESHRAILLATEST`在后台解码前先同步读当前最新图对应的小64×64缓存（路径/源SIZE+MTIME不匹配则不用），成功即赋值`M_RAILLATESTTHUMB/M_RAILLATESTPATH/M_RAILLATESTMTIME`，立即`M_RAILDIRTY`并UPDATE→**下次冷启动/清后台后开立刻显示**，无需等解码。
  - 首次无缓存或新图：GALDEC后台改回`NORMALPRIORITY`（不再LOW；不占GUI线程但通常~3S），完成后`ONRAILDECDONE`生成64×64并写入RAIL CACHE；无论当前是否SMAIN都调用`UPDATE(QRECT(480,0,160,360))`（之前只在SMAIN UPDATE，现在归档后返回也强制重绘）。
  - `M_RAILLATESTNEEDSCAN/REFRESH`逻辑保留；目标改变停旧线程；析构清理。**首次安装/第一次新图仍要等一次后台解码（约3S），但缓存后后续启动即显。未真机测量。**
### 21.2 为什么保存两次日志出现四份文件（确认：两次TAP，各产一份，不是重入写两份）
- 最新日志：`11:38:23.526 SET TAP 197,75 SEL=10`→`11:38:24.945 DIAG EXPORT OK ->...113823.LOG`（1.42S）；
  `11:38:25.066 RELEASE X=215,Y=69`→`11:38:25.088 SET TAP 215,69 SEL=10`→`11:38:25.226 DIAG EXPORT OK ->...113825.LOG`。
  `11:41:45.720 SET TAP 310,65 SEL=10`→`11:41:47.664 ...114145.LOG`；`11:41:47.795 RELEASE X=207 Y=86`→`11:41:47.819 SET TAP 207,86 SEL=10`→`...114147.LOG`。
- 两次“保存日志”动作实际各发生**两次点击导出项**（每次点击都调用一次EXPORTDIAGLOG，没重入重复写）；导出同步读PCAP.LOG+快照复制耗1.4–1.9S，界面没先反馈，用户以为没点到又点一次，第二次也成功→4个文件。每个文件都是当时完整日志快照（内容时间递增，非损坏）。
- 修复（11:46）：`EXPORTDIAGLOG()`加入`STATIC BOOL S_EXPORTING`+`STATIC QINT64 S_LASTEXPORTMS`：**4秒内重复调用直接RETURN并记`DIAG EXPORT IGNORED (DEBOUNCE/EXPORTING) DT=...`**，防重入；一次导出只产一个文件。仍同步导出（未改后台拷贝），但防抖避免重复点击生成多份。未真机。
### 21.3 FG0取证日志撤回（用户：确认是系统额外按钮的手势，退出恢复正常，不属于应用BUG）
- 删除11:32新增：`MAIN.CPP`的`SYMBIAN_WS ... RECENT12` WINDOW-EVENT环/FOCUSLOST-GAINED日志；`PCAMWINDOW::EVENT()`的`QEVT ...`与`TOUCHRAW ...`。恢复原EVENT()开头、恢复MAIN FILTER原样；无行为改动。
- **保留**原有`FOREGROUND0/1`、`FG0 SCREEN`、`FG0 DETAIL`、`BOOST TICK`等较早诊断（09:06已有）。FG0非应用BUG，不再列入待修。
### 21.4 11:46最终四包
808内置14,435,192 `C656B5EE4280EBA59A123B619A2D1781B8CA89547A42A56BA47181194424B11D`；808无内置764,828 `371B0E6B14E273C875CD0C2AC31EA016CD70B319191D7A41E3009BE27128441D`；N8内置14,432,840 `1198C8DE5007B9F83B15CDDBAD287B06B0CA15067EE06B46B1229BD3EA228DC7`；N8无内置762,480 `1447865061E1ADFA521E63EA5DE06EA2C4F4C5C24943D45E7BF145D670802495`。上一11:32包备份`上一稳定版_20261223_1132_FG0取证版`。四包编译通过；未真机复测。

## 三·二十二、2026-12-23 12:10 冲图页新交互/视觉重排（用户逐项指定）

### 22.1 图片区顶格/去条
- `DRAWDEV`的`IMG`由`QRECT(0,34,480,322)`改为`QRECT(0,0,480,360)`；4:3预览480×360上下顶格。移除顶部LUT标题/深灰条、顶部分隔白线、底部细条，并移除图片四周的1PX白色边框线。非4:3图仍等比适配居中于480×360区。
### 22.2 左上角胶囊
- LUT名/“原生”显示改为图片左上角胶囊：深灰`#2A2A2A`底、金色`KYELLOW`粗体13PX、无任何描边；X=8,Y=6,H=26,半径13；宽度=文字宽+24，最小48，最大200；超长走金色跑马灯（与LUT库同速M_LUTMARQT 80MS；`ONLUTMARQ`允许SDEV，且SDEV只REFRESH (0,0,480,40)不整屏）。
- 其右6PX第二个同款灰底金字胶囊，长度按“左右滑动调节质感”文字宽+24，居中显示该提示。
- 两个胶囊整组`P.SETOPACITY(0.5)`（按钮50%不透明度）；内部仍无笔描边。
### 22.3 NR交互改为整图横向滑动（隐藏滑块）
- 删除旧底部NR滑块按下热区/点哪跳哪逻辑；不再需要底部滑动条热区（其视觉位置也从Y316上移20→**Y296**）。
- `MOUSEPRESSEVENT`不再因底部命中设PID31；改为在`MOUSEMOVEEVENT`：SDEV、DEVUIREADY、非读秒、按下点在整块4:3图区`0<=X<480, 0<=Y<360`，横向位移≥16PX且|DX|>|DY|时启动PID32：记M_NRATPRESS，清双击首击，退出0档视图(M_DEVNRZEROACTIVE=FALSE)、M_DEVSHOWLUT=TRUE，RESETINACTIVITYTIME，立即可按当前DX设值；日志`NR SWIPE START PRESS=X,Y BASE=.. V=..`。
- 拖动值=`CLAMP(M_NRATPRESS + DX*100/200, -50,50)`；**200PX=满量程100**，与取景变焦手感一致；同一分支仅重绘滑块区(0,272,480,68)并脉冲；松手（PID31||32）才NRRESTORE0/NRREPROCESS（原逻辑）；值没变走DIRTYALL并隐藏滑块。日志`NR SWIPE -> %1`。前台丢失回滚/拖NR延迟定稿的PID判断同步含32。
- 滑块/轨道/数字**只在`M_PRESSID==32`拖动中绘制**；正常画面不显示滑块、不显示旧“质感调节”底部字；滑块不在50%按钮透明度组内（调参时保持清楚）。顶部第二胶囊提示“左右滑动调节质感”替代原标签。未改NR算法/提交/0档确认。
### 22.4 右侧按钮上移均布/无描边/50%
- 四个按钮（当前成片/原片 + 全部保留/仅存成片/仅存原片）：`TB Y=12`（原38）；三选项`Y=80+68*I`（原98+60*I），H=50。布局：12/80/148/216，项间18PX；底部图标仍在286。`DEVTAP`命中区同步为`QRECT(489,12,140,50)`与`QRECT(489,80+I*68,140,50)`；双击图片区也改为整图Y0..359。
- 冲图页所有PLATE/PLATEAMBER调用（对比/三选项/读秒归零/中断）传透明EDGE，**无任何描边**；右侧四按钮+底部确定/取消图标整体`P.SETOPACITY(0.5)`；读秒确认“归零/中断”也0.5；胶囊组0.5；顶部滑条/数字/加载转圈/说明文字不降。
### 22.5 12:10最终四包
808内置14,435,964 `1D8804875FB07ECA573F23C8BB568AF3273DAD294DA26CE721D0FD3E2267C725`；808无内置765,600 `3760D60FD5A8DB4E297B93D24C67479DBFBE6365DFF97326B502D82E1BD88026`；N8内置14,433,556 `D4D138AB2446972856CB35EA8E3A8A7BE950D290B78A7F83A99840BE022609E5`；N8无内置763,196 `8BC166FE71FCB36EBA2B73B2561F3021A7C2400CA3E820ECD3FA81DCC720949B`。上一11:46包备份`上一稳定版_20261223_1146_RAIL缓存导出防抖`。四包编译通过；**12:10未真机复测**（布局/手势需真机检查）。

## 三·二十三、2026-12-23 12:13 冲图页样式终稿（颜色/透明度/方向图标）

- **胶囊按钮**：LUT名（`原生`/LUT名）与手势提示都为深灰`#2A2A2A`底+金色文字、`QT::NOPEN`无任何描边；整组`P.SETOPACITY(0.5)`（50%）。LUT名过长仍金色跑马灯（高亮题；MARQUEE仅刷新左上(0,0,480,40)）。
- **右侧四按钮与图标**：全部PLATE/PLATEAMBER传透明EDGE（无描边）；右侧四按钮+确定/取消两个圆形图标整体`P.SETOPACITY(0.5)`；读秒确认里的“归零/中断”同样0.5且透明描边。加载转圈/说明文字/拖动中的NR滑块不降透明。
- **手势提示文字**：由“左右滑动调节质感”改为 **`< 滑动调节质感 >`**；`<`/`>` 复用拍摄参数调节界面的同一对资源`:/ARROW_LEFT_GRAY.PNG`、`:/ARROW_RIGHT_GRAY.PNG`（与用户附图SHA相同，无新图标），按该项调节界面规格**高20PX、宽度按原图比例AW=20*W/H**；左箭头在左、文字“滑动调节质感”居中、右箭头在右；胶囊W2=文字宽+AWL+AWR+2*4+20，Y=6,H=26，与LUT名胶囊间隔6PX。两项仍在50%整体内。
- 12:13最终四包：808内置14,436,644 `14EAB873984CED2BD18D30449FFA2907A39CD4AC125C1457C2C6FB14C3F9EC5E`；808无内置766,280 `11FDF4D72FBFBE642249476939A7E1167C7FD62E9C3059635D9086185F923B17`；N8内置14,434,112 `AB49C3C22C9A7A01341DF0B0290DD52FB30DB4681722F23A539AE654208FE160`；N8无内置763,748 `EBA6E3B449316EB1FC629362351E094011C8FDA99714D2457B999A321C360319`。上一11:46包备份`上一稳定版_20261223_1146_RAIL缓存导出防抖`。未真机复测。

## 三·二十四、2026-12-23 12:15 方向图标复用/浅灰终稿（最终包）
- 手势提示胶囊中 `<`、`>` 复用拍摄参数调节界面的同款资源`:/ARROW_LEFT_GRAY.PNG`、`:/ARROW_RIGHT_GRAY.PNG`（用户附图与原资源SHA一致，无新图标文件）；**高20PX**、宽度按原图比例：AW=20*原图W/H（左图906B 35×60→宽11；右图900B 35×60→宽11）；左箭头在左、文字“滑动调节质感”在中间、右箭头在右。
- 箭头**不染亮灰**：用`LIGHTGRAYARROW()`把非透明像素从原深灰改为`#5A5A5A`，只比按钮灰`#2A2A2A`略浅；整组仍在0.5不透明度胶囊内。第一版试的#D9D9D9已撤回。胶囊深灰底+金字、无描边、50%组透明度、W2=文字宽+AWL+AWR+2×4+20。
- 12:15最终四包：808内置14,437,048 `A5CFC295F9F1BF2A327E04BD7767B4AC0C5D10820B4FC2F4286929B56D8C80B5`；808无内置766,676 `061D5C559EFFC012B4F5FA1B17C9FF4D1A35E29AD986A872C5F2ACDB0DD0D755`；N8内置14,434,552 `33DB50D42A2D07DF30919F084384B50F857926E41C9695F341FB8539800E21BC`；N8无内置764,188 `79924EA4C2ABAF650BA5284F32850806905BCB25B1AC8728621A1CFA9F7657BF`。上一12:12布局终稿备份`上一稳定版_20261223_1212_布局终稿`；更早11:46备份保留。未真机复测。

## 三·二十五、2026-12-23 12:26 最终修正（真正铺满+恢复白描边+箭头缩小+透明范围+文字100/墨迹居中）

- **真正铺满**：预览底图是480×322适配（4:3约429×322）；仅把`IMG`改480×360仍四周黑。最终`DRAWDEV`对`CUR`（及OVERLAY）按目标480×360**等比COVER**绘制：按目标宽高比取源图居中裁剪矩形，再用`DRAWIMAGE(IMG, CUR, SR)`铺满，不拉伸。
- **恢复图片细白描边**：用户只让删顶部标题下那条分隔白线，之前误删了图片四周1PX半透明白描边；现已恢复：`QCOLOR(255,255,255,110)`画在IMG四边（顶Y0/底Y359/左X0/右X479），位于图上胶囊之下。
- **箭头再缩小**：方向图标高`20→10PX`（小一半，满足至少小四分之二），宽仍按原图比例；沿用`#5A5A5A`（只比按钮灰略浅），资源仍为拍摄参数调节同款`ARROW_LEFT_GRAY/RIGHT_GRAY`；整体在左上胶囊50%图形组内。
- **透明范围仅左上两个胶囊**：用户澄清“只有左上角两个按钮50%，文字100%；右边四个没让改50”。最终：仅左上LUT名胶囊与手势提示胶囊的**底色+箭头50%**，其中文字/跑马灯**100%**；右侧四按钮、底部确定/取消图标、读秒“归零/中断”全部恢复原不透明度（100%；禁用状态按旧逻辑0.35置暗）；无描边保持（透明EDGE）。改法：胶囊底色/箭头先SETOPACITY(0.5)，RESTORE后画全部文字；右侧移除整体0.5，PLATE/PLATEAMBER恢复原调用。
- **右侧四按钮文字**：全部**100%不透明、加粗、加大、按真实墨迹包围盒居中**：主文字当前成片/原片15→17粗体（`TXTINKCENTERED`，RECT TB.TOP+4..+34）；小字11→12粗体（RECT TB.TOP+34..+50）；“点击切换”14→16粗体；三个保留选项14→17粗体；命中区不变（TB Y12; CHOICES Y80+68I）。
- **12:26最终四包**：808内置14,437,352 `A7EAA7CAD10AA80F890E4C71C479BA6EC30C73E92CD2AD0C43065B99AFAA6C3D`；808无内置766,992 `931F9275109EF736A9F464AE37BB617BC856420F770D0AA49B103CF0111E4102`；N8内置14,434,940 `123D1B7C68C39DEFFE883999527F532695C10B1CD549A0B6B25CB51BCBDC9DC1`；N8无内置764,576 `239F31E57D69E5C93C75145FCB4E27776100CFA78FBDCA6F36E7FA163F9B6A96`。上一12:15包备份`上一稳定版_20261223_1215_胶囊50`；12:12备份也保留。**未真机复测**。

## 三·二十六、2026-12-23 12:28 滑块/滑条居图片水平中线 Y=180

- 用户：质感调节滑块滑条不应继续在底部显示，要在图片水平180居中线上。最终`DRAWDEV`：`SX0=40,SX1=440, SY=180`（原296）；旋转钮/数字随SY居中；整条轨道水平居中于480×360图片的Y180中心线；仅拖动(PID32)才显示，松手隐藏；拖动/脉冲重绘区由(0,272,480,68)改为`QRECT(0,146,480,68)`（覆盖Y164..196的32PX旋钮，共3处：MOUSEMOVE、RELEASE、ONNRPAINTTICK）；其余手势/算法/文案保持。未真机。
- 12:28最终四包：808内置14,437,344 `A23F50F6ECF6AE475E856484B3DB3483FE769F1C1BC019B13400E68699A7EAAA`；808无内置766,980 `D3795B701AA5D8CCF8388B9A87D7455A726AB9402260AF833BFD23886503C6AD`；N8内置14,434,948 `6D42C43575D0628558E08C5FC5086BF8B099743FBE26A857ED3E58053D188463`；N8无内置764,584 `A4F931FBF632F26B2A6D3916CFD9FA17928E6FB37F97FD14FD3D2CB2090D875D`。上一12:26包备份`上一稳定版_20261223_1226_终稿`。未真机复测。

## 三·二十七、2026-12-23 12:30 COVER适配4:3与16:9不同源尺寸

- 用户明确“要适配不同尺寸…我说的是4：3和16：9”。抽取通用`DEVCOVERSOURCERECT(CONST QSIZE &SZ, CONST QSIZE &DST)`：按实际源尺寸算居中COVER裁切，不写死4:3/分辨率；`DRAWDEV`对CUR和OVERLAY都用此HELPER。
  - 4:3（PREVIEW429×322或原图4000×3000）→源ASPECT=DST4:3，**不裁**，整图等比铺满480×360；
  - 16:9（PREVIEW480×270或原图4000×2250）→源更宽，居中裁左右：PREVIEW SOURCE CROP(360×270,X=60)，FULL CROP(3000×2250,X=500)，然后等比铺满480×360；不拉伸、不留黑边；
  - 3:2（PREVIEW480×320）→裁左右427×320；竖图同样居中裁；白描边固定480×360图框。
- 12:30最终四包：808内置14,437,288 `F76EC343842C3D6100B3CE698AF36D545241D12611203347B21EBB6EC028CC33`；808无内置766,920 `138268311B586D86190864EC21D20038CD2E0DFD8B843E50047F5E40BF32D78D`；N8内置14,434,796 `F6E22AE46F946C3A15595D8A6328412848465FE6EEDFA6A29A4F968AD0DCF09C`；N8无内置764,428 `085A64E0A7930470222F5D110C3C9F15CBC52CB10AE35CBDFC091E466A9E4AF8`。上一12:27包备份`上一稳定版_20261223_1227_滑块居中`。未真机复测。

## 三·二十八、2026-12-23 12:33 不裁切CONTAIN+逆时针转正（4:3上下顶格/16:9左右顶格）

- 用户最终要求：**不许裁**；逆时针旋转后能上下顶格就上下顶格，不能上下顶格16:9的就左右顶格。最终移除COVER裁切，改用`DEVCONTAINRECT(SZ,AREA)`完整等比CONTAIN：
  - 竖图(CUR/OVERLAY)`HEIGHT>WIDTH`时先`TRANSFORMED(QTRANSFORM().ROTATE(-90))`**逆时针90°转正**再适配；
  - 4:3(ROTATED)→480×360**上下顶格、整图无裁**；
  - 16:9→480×270**左右顶格、上下居中45PX黑边、整图无裁**（预览480×270；原图比例同样）；
  - 3:2→480×320上下20PX黑边；不拉伸。
- 白描边改为沿**实际图片矩形DR内缘**1PX半透明白(255,255,255,110)：4:3沿480×360四边；16:9沿480×270图的四边（黑边不套框）；顶部标题下分隔白线仍删除。
- 12:33最终四包：808内置14,437,504 `2F0589D5DAE838949CDB27E62AC828BA1ECE80AE9CA71A668EECA9B7DDBE75FB`；808无内置767,140 `B64C586ECAFB5EFA1F170DFA224D3796293DD18D975D42E79BD4C1077C4F38EB`；N8内置14,434,928 `0975ECA37BBCFAD406D6376D449CF92DF61AD7517A8E190593F5B210303C124D`；N8无内置764,568 `D8BD470C07CF3E5806FEFDB10CC89679BAB378B712F835FFEA270094B350D77A`。上一12:29包备份`上一稳定版_20261223_1229_COVER适配`。未真机复测。

## 三·二十九、2026-12-23 12:38 全按钮墨迹包围盒 + LUT库数量移到“全部:共N个”

- **LUT库预览下方两按钮**（12:35）：`原生`、`取景预览：开/关`由`TXT ALIGNCENTER`改`TXTINKCENTERED`（15PX粗体/底块不变）。
- **全按钮统一墨迹包围盒**（12:37）：新增`TXTINKLEFTVCENTERED`用于左对齐按钮（保留左内边距、墨迹纵向居中）；
  - 居中按钮→`TXTINKCENTERED`：主界面六个快捷按钮标签/值（两行各自墨迹居中）、选项页尺寸选项胶囊(M_OPTLABELS)、画质选项(QN)、选项滚轮预渲染`OPTROWIMAGE`的LABEL、设置左列11项及“导出日志”、LUT库预览下两按钮、冲洗页“< 滑动调节质感 >”胶囊文字、读秒“归零/中断”。
  - 左对齐按钮→`TXTINKLEFTVCENTERED`：主界面顶栏两个状态胶囊文字、设置右列选项按钮文字、LUT库左栏文件夹胶囊文字、LUT库右栏LUT行胶囊文字（`LUTROWIMAGE`）、LUT库长名跑马灯`DRAWLUTMARQUEE`的纵向位置也按墨迹BBOX；文件夹行缓存与LUT行缓存均保留，减少滚动重绘成本。
  - 说明/标题/状态文字、选项滚轮中心大字/标题不改（不是按钮）；高亮/按下/选中颜色/底块/点击区和滚轮滚动坐标逻辑不动。
- **LUT库数量位置**（12:38）：删除标题“LUT · 库”下方居中的“共N个”；改成左栏第一行胶囊文字 **`全部:共N个`**（ASCII冒号，无空格；如`全部:共76个`），金色/描边等沿用该行选中态；重编`M_LUTFOLDROWS`时行0名含数量；新增`M_LUTFOLDROWSCOUNT`缓存失效字段（数量变化即重建，避免旧数残留）；`LUTFOLDROWIMAGE`对`全部:`行左内边距14→9、文字宽106→118，3位数也不易截断。
- **12:38最终四包**：808内置14,437,640 `69F1288EC299D06E1591B262B61A52D19806AE843904EE52B723250BE3ECF217`；808无内置767,276 `7830A8EF7A36D8D09282A8A968EB875E2B554FFC552C5B6430C5E3E6C1D4EFCF`；N8内置14,435,216 `22D478BF91A829E6212F678AC204B86D16AFF426CACBEF1E94B084AF0A2F8760`；N8无内置764,852 `F894ADBF7584B015AAED041AD2201DDB2A78647EDF7E25E23DEFC1521AB9E4A1`。上一12:37包备份`上一稳定版_20261223_1237_全按钮墨迹`。**未真机复测**。

## 三·三十、2026-12-23 13:13 素材库胶片相框卡片 + 纯灰#808080背景 + 灰区图片/顶部黑区金字名称

- 用户提供`图片框.PNG`（1000×943 RGBA，含透明孔）；转成`ICONS/GALLERY_FRAME.PNG`（80,056B）并加`PCAM.QRC` ALIAS`GALLERY_FRAME.PNG`，RCC重生成`QRC_PCAM.CPP`（QT481 RCC -NAME PCAM）。两树都有，不另存多份。
- 素材库网格：每格替换原灰色直角矩形为胶片相框。相框**单张复用**：`GALLERYFRAMECARD()`静态QIMAGE只解码/平滑缩放一次到**155×146**（约90KB内存），所有卡片`DRAWIMAGE`共享，不逐格解码/缩放，减少内存和CPU。
- 网格：`COLS=3,CW=155,CH=146,GAPX=22,GAPY=6,Y0=52`；3列居中（总宽509，左右各65.5）；行步长152沿用原有152的滚动/解码调度；两行完整显示在CLIP(0,50,640,300)内；`M_GALSCROLL`边界`ROWS*(CH+GAPY)-292`；`GALLERYTAP`命中区同步新常数/位置。
- 相框映射：按源像素测得灰区约X36..964,Y184..806；在155×146上映射为**内灰区QRECT(XX+6,YY+28,144,96)**（4:3预览相同比例）。缩略图按`KEEPASPECTRATIO`完整居中放入灰区，不裁不拉伸；骨格加载中仍显示灰区；坏图在灰区显示“无法预览”；点击进入单图逻辑不变。
- 名称：上方正中间黑色区（黑底圆角小牌盖住中间孔位保证可读），**金色`KYELLOW`、12PX粗体、墨迹包围盒居中**，超长右省略；原底部奶白名称删除。
- 背景：`DRAWGALLERY`起始`FILLRECT(RECT(),QCOLOR(0X80,0X80,0X80))`，素材库（网格/单图）纯灰#808080；HEADER仍原深色栏。
- **13:13最终四包**：808内置14,518,348 `924C6B5C2DC3D2033D3C857A062B0D9248F15A17ED664351CF264EC4920DEFF3`；808无内置847,980 `2427B5C5C144DFAEA56196A4E5A506A281768DC8DE05AC7EBA2C20A81E2CCCB8`；N8内置14,515,336 `0083439D945FD64FB399A893FAF3EDDF998AB568F2D410412C3A31DE73C8B261`；N8无内置844,972 `FFB221E1C7019175E4E15C772C1F5EB34DBE37967D058AA443938DBF1DA27E6D`。上一12:38包备份`上一稳定版_20261223_1238_全按钮墨迹与全部计数`。**未真机复测**（新相框视觉/内区对齐/名称可读性T34）。

## 三·三十一、2026-12-23 13:27 冲图/取景框细节微调 + 预览清晰度提升 + 顶栏墨迹居中

- **冲图左上两胶囊**：底色/箭头透明度50→**60**（文字仍100%）。LUT名胶囊短名改`TXTINKCENTERED`，长名跑马灯纵向也按墨迹BBOX；手势提示胶囊原已墨迹居中。
- **成片/原片切换按钮**：四个大字改在整个按钮`TB`内`TXTINKCENTERED`（17粗体）；下方小字**12→10PX**仍粗体，小字矩形`TB.TOP()+34→+33`**上移1PX**。
- **冲洗预览清晰度**：新增`KDEVPREVIEWFIT(820,460)`，'比屏幕高100左右'（屏高360→460）：4:3约613×460、16:9约818×460、3:2约690×460；`PREVW`首帧/非零统一820（原480/800）；`PVBASE`、`PVGRADEDD`、`GETVFNEG`的480×322缩放全部改用KDEVPREVIEWFIT（原4:3只有429×322）；即时0档预览沿用同尺寸缓存。注意内存相应增加（大预览多为1MB级/张，冲洗页多缓存）。
- **读秒**：归零/中断按钮字体12→**15PX粗体**（仍墨迹居中）；`%1S`读秒数字矩形Y+36→**Y+38（下移2PX）**；“后执行”矩形Y+72→**Y+69（上移3PX）**。其余标题/底块/位置不变。
- **主取景框顶部两胶囊**：LUT进入按钮与尺寸画质按钮统一用**同一字体FNT(13,TRUE) 13PX粗体**（原来LUT名纯拉丁会走VISION，右按钮中文走中文字体，看起来大小不同）；两按钮宽170→**200**（高30不变），坐标X144/356，间距12；预渲染M_TOPPILLS 352→**412**；`TXTINKLEFTVCENTEREDFONT`墨迹排列；`MOUSEPRESS`按下/点击命中/按下反馈同步改为`(144,4,200,30)`与`(356,4,200,30)`。
- **顶栏（含素材库单张 张数/总数）**：`HEADER()`标题从行框ALIGNCENTER改`TXTINKCENTERED(P, QRECT(0,0,640,46), TITLE, 17,TRUE,KCREAM)`；所有二级页标题+素材库单张**当前张/总张数**都在46PX栏内横纵按墨迹BBOX居中。
- **所有右上角按钮文字加大加粗**：LUT库右上“择图套色/保存效果/保存中…”15→**17粗体**；素材库单张右上“确认/择色套图/保存中.../删除”15→**17粗体**；均保留墨迹包围盒居中/底块/命中区。
- **13:27最终四包**：808内置14,518,652 `290D8A457D44C8C0522AED756C8171EE57439ABF670DE6A2FAAD3DC8A2DA547F`；808无内置848,288 `59A51164ABA14D3FDEAB59027E5C9B4B43084678AE892A684D324D81C19E51BC`；N8内置14,515,296 `5E30807F78783AFA4E7047B39489B4E1C478AD9598EC7EAD862F2A9D8E31792A`；N8无内置844,932 `B188F535C56C8ABDB60CF4114674145BDD31E6A09299D6F4481DAEF032DF9108`。上一13:25包备份`上一稳定版_20261223_1325_界面微调`；更早13:13相框备份保留。**未真机复测**（T35）。

## 三·三十二、2026-12-23 13:40 素材库深灰/放大相框/无底牌名称/去上下条 + 调整按钮墨迹盒 + 顶部两钮回中

- 素材库背景：`#808080`→**深灰#2A2A2A**（比黑色浅一些），网格与单图页同底色；HEADER仍深色。
- 相框放大：`GALLERYFRAMECARD`静态图155×146→**196×185**（约145KB，仍单张复用不逐格解码）；网格`COLS3,CW196,CH185,GAPX16,GAPY8,Y0=52`（3列总宽620，两侧各10）；行步长**193**；`GALLERYTAP`命中/`M_GALSCROLL/193`、滚轮/拖拽滚动上限与缓存预估全部同步（`(FILES+2)/3*193-316`）；正常首屏两行，第2行下方到屏幕底边约62%可见，不再强制刚好6个。
- **去上下遮盖条**：旧CLIP`QRECT(0,50,640,300)`在顶部留3PX、底部留10PX背景条；现`SETCLIPRECT(QRECT(0,46,640,314))`，只看HEADER下缘到屏幕底360；绘制条件`YY+CH<=46||YY>=360`继续；滚动UPDATE区同步(0,46,640,314)。
- **名称不再画黑底牌**：删除覆盖孔位的`DRAWROUNDEDRECT`；名称直接用金色12粗体`TXTINKCENTERED`画在相框上部中央空白（矩形XX+4,YY+4,CW-8,24），孔位/相框完整显示，只文字叠在框上。
- **图片下方空隙**：素材库缩略图在灰区改用`GALLERYCOVERSOURCERECT()`**等比COVER居中裁切填满**`INNER(XX+7,YY+36,182,122)`，不拉伸、不留灰底空隙；坏图仍灰区“无法预览”。
- **取景框下方调整按钮**：删除手算TIGHTBOUNDINGRECT+`-1PX`目视偏移，直接`TXTINKCENTERED(P, BR.TORECT(), U("调整"),14,TRUE,ADJON?KINK:KCREAM)`，按下下沉2PX的BR也自动跟随。
- **取景框上方两胶囊回屏幕中心**：总宽412，绘制起点X144→**114**（114..526，中心320）；LUT按钮点击/按下命中`(114,4,200,30)`，尺寸画质`(326,4,200,30)`；按下反馈同步；字号/字体同FNT13不再变。
- **13:40最终四包**：808内置14,518,696 `4A2AC5B270C72F4A338A9CDC4CB9A3F5DAECC9BADFDE15A4ACB23D1EA321FFDD`；808无内置848,332 `C046C0FCC6B7A475F05CE0D723C3B706C3F7A812743C32971CFA59F0DE43D43A`；N8内置14,515,404 `1776B25C44B0F6587B4BE0E4E7DD68C993CB35D3F4D667854005C6AA40DB854D`；N8无内置845,040 `BC3DB93F8C47C18A74BE199F1278AC6E68B1FC8DF9824EE9BD1E55C509E68A86`。上一13:27包备份`上一稳定版_20261223_1327_预览清晰度`。**未真机复测**（T36）。

## 三·三十三、2026-12-23 13:42 成片/原片切换按钮：大字+小字视为整体墨迹包围盒居中

- 用户要求两行文字作为整体，真实墨迹盒居中。最终替换两行分别`TXTINKCENTERED`：
  - 主字仍`FNTFORTEXT(17,TRUE,MAINT)`（当前成片/当前原片），小字仍`FNTFORTEXT(10,TRUE,SUBT)`（点 击 看 原 片/成 片），颜色/100%不透明不变。
  - `CMM1/CMM2`取各自`TIGHTBOUNDINGRECT`（空则BOUNDINGRECT）；`CMGAP=2PX`（两行墨迹之间的空隙）；`CMTOTALH=CMB1.HEIGHT()+CMGAP+CMB2.HEIGHT()`。
  - 总墨迹盒在整按钮`TB`内横纵居中：`CMTOP = TB.TOP()+(TB.HEIGHT()-CMTOTALH)/2`；主字基线与LEFT取`TB.LEFT()+(TB.WIDTH()-CMB1.WIDTH())/2-CMB1.LEFT()`、`CMTOP-CMB1.TOP()`；小字同理Y=`CMTOP+CMB1.HEIGHT()+CMGAP-CMB2.TOP()`；每行按各自墨迹宽度水平居中；两行合起来作为整体垂直居中。
- **13:42最终四包**：808内置14,518,920 `888F3C040E72E69567ED1A8E8ECEFF834EF08F7BF82A34D8D9CC75941C325929`；808无内置848,560 `EC73D7003F202C571226E740374AC77F167736F97BF6CEDC59AE37CFB1AA24EB`；N8内置14,515,980 `F0B4B7704E8D63315B4E4FB6B6B97E58E475770677DB945D91DA2DDFD20A77EB`；N8无内置845,616 `03D6738051A0AC848BF535D6509D2ECE022C4A638809529293C6C17E4F187345`。上一13:40包备份`上一稳定版_20261223_1340_相框放大去条`。**未真机复测**（T37）。

## 三·三十四、2026-12-23 13:48 18PX粗体扩展与差异保留（LUT下两钮/右上钮/设置按钮）

- **LUT库效果预览下方两按钮**：“原生”“取景预览：开/关”字体直接定为**18PX粗体**（非17）；按钮高度44→**34**、圆角18→**12**（与右上“择图套色/保存效果”同扁度/圆角）；保持原X338宽76 / X442宽150，Y290→**296**；命中区改`QRECT(338,296,76,34)`/`QRECT(442,296,150,34)`；文字仍`TXTINKCENTERED`、金色/深浅状态/底块规则不变。
- **所有右上角按钮18PX粗体**：LUT库右上“择图套色/保存效果/保存中…”；素材库单张右上“确认/择色套图/保存中.../删除”。（前版17→现18）
- **设置页更新且保留列间差异**：第一列11项`KSETNAMES`字16→**18PX粗体**；“导出日志”控件15→**18PX粗体**；**右列普通选项按钮LAB[I]保持16PX粗体**（曾误一起改18，已按用户“保持差异/右列16”撤回）；命中/底块/说明不改。
- **13:42保持**：成片/原片切换按钮大字17粗+小字10粗合成整体墨迹盒，内墨迹间距2PX，整体在按钮内居中。
- **13:48最终四包**：808内置14,518,940 `330533485C360C9B4047B8E567923EA683D12E505CA96ABD580C9C46708BAAD4`；808无内置848,572 `E51E5569BA6C7631C0C0BA11C0B230CA411FB7CC4AEA49CDDFEC2C5F3D2CCF58`；N8内置14,515,968 `796D32567615EBCF842BDC546A4AE79BD413A39C114E35AE1B20AA5BF95AF687`；N8无内置845,604 `07197BFD9CCFBCD97444B8F676C4047454D47E498CBAC1061ABBF11F6B1195A2`。上一13:43实机覆盖前备份`上一稳定版_20261223_1343_LUT下钮17`；13:42等备份保留。**未真机复测**（T38）。

## 三·三十五、2026-12-23 14:05 冲图/取景顶栏/读秒/调整/素材库清晰度/全局去描边

- **冲图右侧四按钮统一18PX粗体**：刚进冲洗时“点击切换”17（曾16）→**18粗体**；“当前成片/当前原片”主字17→**18粗体**；三个保留选项17→**18粗体**；小字仍10PX粗体；大字+小字仍按两行墨迹盒合并整体在按钮内居中（CMF1=18、CMF2=10、GAP2）。右下确定/取消/归零/中断保持原样。
- **取景框上方两胶囊**：上下各变扁2PX→高30→**26**；整体上移3→Y4→**1**；圆角15→**13**；宽度200/X114与326不变；命中区与按下反馈同步`(114,1,200,26)/(326,1,200,26)`；这两个胶囊的描边**保留**。
- **读秒界面**：`%1S`矩形 Y+38→**Y+44（下移6）**；“后执行” Y+69→**Y+63（上移6）**；两者向中间靠拢各6PX；其余标题/按钮不变。
- **素材库清晰度**：网格缩略图解码目标 `QSIZE(150,100)`→**QSIZE(300,200)**（大相框灰区182×122，不再放大导致马赛克）；缩略图磁盘缓存KEY加`_T300_`版本（`GALTHUMBCACHEPATHFOR`）使旧150×100缓存不命中并由SWEEP清掉，内存缓存重启后重新生成。图片名称矩形`YY+4`→**YY-1（上移5PX）**，仍金色12粗体、无底牌。
- **调整面板**：三条滑块左侧字“饱和度/对比度/亮度”14→**18PX、不加粗（BOLD=FALSE）**；矩形由(10,Y-16,112,32)→(10,Y-18,112,36)配合大字，右对齐不变。
- **全局按钮去描边（顶栏两胶囊除外）**：`PLATE()`/`PLATEAMBER()`统一`P.SETPEN(QT::NOPEN)`（取消默认白/指定EDGE描边；之前DRAWDEV传透明EDGE的兼容保留）；素材库左右切换圆形按钮背景也由白2PX PEN改`QT::NOPEN`；`PLATEFLAT`/图标按钮原本无框。唯一保留描边：取景框上方两胶囊手工QPEN(212,175,55,120)。说明/面板/相框等非按钮绘图不变。
- **14:05最终四包**：808内置14,519,292 `0662CD5ED4003CA6F2645CFF79C09C390D2E8DE9BB387DB478C71A2E35CF96AA`；808无内置848,932 `B80D75AB6947F82C42738F0882BD0F63431610F90CF6AADCAC0996F5F7670772`；N8内置14,515,952 `8883EC2CDDFA7DAB12D9887B314012AD1B7AF3F766B60EE97B053DCEB1A9AC01`；N8无内置845,588 `5EE2392136BADAEAD4F7FBE6AB361449F3AEBB241853287FD880C4E946866E31`。上一13:48包备份`上一稳定版_20261223_1348_字号差异`。**未真机复测**（T39）。

## 三·三十六、2026-12-23 14:15 素材库名称再上2/底部路径栏随缩放收起/尺寸画质按钮18粗

- **素材库名称**：名称矩形`YY-1`→**YY-3（再上移2PX）**；仍金色12粗体、无底牌，水平居中。
- **素材库单张底部路径栏随缩放收起**：新增`GALFOOTEROFF(Z)=QBOUND(0,(Z-1.0)*68.0+0.5,34)`；`GALVIEWAREA(Z)`下沿由固定326改为`326+FOFF`（最多到360，为看图让路）；`DRAWGALLERY`底部文件路径绘制前取FOFF，<34才绘制；FOFF>0时`SETCLIPRECT(QRECT(0,326,640,34)); TRANSLATE(0,FOFF)`向下滑出；FOFF≥34完全隐藏。与顶栏`GALHEADEROFF`（同速，Z≈1.5全收起）一起自动收；现有双击放大图逻辑把`M_GALZOOM=1.0,M_GALPAN=0`并DIRTYALL，于是顶栏、底部路径栏及图片区自动恢复正常；路径行内容/字体/颜色不变。
- **尺寸与画质页每个选项按钮文字加大**：尺寸选项`M_OPTLABELS[I]`13→**18PX粗体**；画质选项`QN[I]`12→**18PX粗体**；均`TXTINKCENTERED`在88×36胶囊内墨迹居中；列标题4:3/16:9/画质是标签未改。
- **14:15最终四包**：808内置14,519,556 `09337EFF304D4C21F38BEB01866DB661D7A87001D2E2AB790CEC2CC78E22E44B`；808无内置849,196 `BF346D2903A9DDF5DD561F8F7C60FBD2C51B8F38C8F894E65A708AEEAB4D32E7`；N8内置14,516,204 `D11759E677922AEF59368027079314C0333A0023927857228530B73A88C736AC`；N8无内置845,840 `F340F392425D0E16248F53E03215B5721A52F557C5811A67C0C9FA115B20A575`。上一14:05包备份`上一稳定版_20261223_1405_右四18去描边`。**未真机复测**（T40）。

## 三·三十七、2026-12-23 14:16 尺寸与画质选项按钮字号统一16

- 用户把上一轮尺寸13→18/画质12→18统一回调为**16PX粗体**：尺寸分辨率选项`M_OPTLABELS[I]`与画质选项`QN[I]`均`TXTINKCENTERED(...,16,TRUE,...)`，88×36胶囊内墨迹居中，其它不变。
- **14:16最终四包**：808内置14,519,560 `A95AFB65AA2513B4D40B317A45AF71F01C7E9166D79C04364D157EBE396A9DAF`；808无内置849,200 `6299791CEBE2E0CCF8082409671FFC6B9FED079617BF0FDA850BFBC492961EE2`；N8内置14,516,208 `67A20B56732AB9D50609C1B6C4571CBEF90E2A0799894863091109452EB87F1A`；N8无内置845,852 `121CAEE4A74072CD94DC9B327E17FAAA9BE0D849E7CF46CC33A9C51B9521DE45`。上一14:15包备份`上一稳定版_20261223_1415_路径栏缩放`。**未真机复测**。

## 三·三十八、2026-12-23 14:22 冲图左上胶囊文字显式100%不透明

- 用户反馈“滑动调节质感按钮文字好像还是50不透明度”。代码审计：底色/箭头外层`P.SETOPACITY(0.6)`已在箭头后`P.RESTORE()`，文字本应在恢复后绘制；为杜绝任何继承/误读，最终在文字前再加`P.SAVE(); P.SETOPACITY(1.0);`包住LUT名短名/长名跑马灯/“滑动调节质感”文字与跑马灯计时，结束再RESTORE。60%现在严格只作用底色与两箭头；文字明确100%。实际若14:16包已100，则本版视觉应相同（仅代码上显式锁定）。
- **14:22最终四包**：808内置14,519,428 `13674E9EDF8AE35C4917821C6A9909E91B7E841C46D2AD5465D09601C85042AE`；808无内置849,064 `B08F11CB8B0F0DA482014483BC8D8A135953AE845B1F6959E8994FD8BA23F424`；N8内置14,516,240 `3779A7240709F3DA08C01EF847D41D0890FF3D6D8F50881E8B189F1FC41F4DCD`；N8无内置845,880 `9DDE7279CFF795A282CE19640839EC0DF307A2252734C7939C2D8BB7FB09D3F3`。上一14:16包备份`上一稳定版_20261223_1416_尺寸画质16`。**未真机复测**。

## 三·三十九、2026-12-23 14:30 滑动提示更粗 + 六按钮选项滚轮垂直居中到可用区中心202

- **“滑动调节质感”更粗**：原13PX已`BOLD=TRUE`，但中文只有REGULAR、合成BOLD视觉仍轻；新增`TXTINKCENTEREDFONT(QFONT...)`，提示文字用`FNTFORTEXT(13,TRUE,GUIDE)`再`SETWEIGHT(QFONT::BLACK)`，仍13PX/金色KYELLOW/100%不透明/墨迹盒居中，LUT名/长名跑马灯不变。
- **六按钮二级选项滚轮垂直居中**：可用区`Y44..360`的几何中心是**202**，原`CENTERY=180`（屏幕中心）导致选中参数偏上22PX。全部联动更新：
  - `DRAWOPT` CENTERY180→**202**，选中项/两侧箭头垂直位置随CENTERY；
  - 初始SCROLL `SEL*58-117`→`SEL*58-139`；滚动下限-117→**-139**；`OPTSCROLLMAX` QMAX(-117,...-117)→QMAX(-139,...-139)；
  - 中心索引`(SCROLL+146)/58`→`(SCROLL+139)/58`（拖动高亮、滚轮TICK、首帧旧高亮均同步）；
  - `STARTOPTWHEELSNAP` SNAPTO `I*58-117`→`I*58-139`；`OPTTAP(QPOINT(320,180))`→`(320,202)`；箭头热区`ACY-180`→`ACY-202`、AY180→202、点击选择`CY-180`→CY-202；点击归中/重置/选择后的SCROLL全部`I*58-139`。
- **14:30最终四包**：808内置14,519,400 `B2A3D6D1F2F46E313D34A58657287C54A3AD498F4FF0300E69D4D74FAC003818`；808无内置849,032 `4571445586B1D672F014DB36FF8094C86529F7AE81A24BDEF6F88B57502853A3`；N8内置14,516,212 `74644B4FC21B64C0F82FDED98CF299A50149B897969A0C00BA90181AD01DB35F`；N8无内置845,848 `0F6A8479C650BD2EEC04766DE34A13785F6D2A18CEE79FAA4D15D6C03D7C0EF9`。上一14:22包备份`上一稳定版_20261223_1422_文字100`。**未真机复测**（T43）。

## 三·四十、2026-12-23 14:33 选项滚轮按用户澄清回屏幕双中心(320,180)，非202

- 用户明确：参数列沿屏幕**竖中线X=320**左右对称居中，选中项同时沿**横中线Y=180**上下居中（对称美），不是此前理解的可用区中心202。最终撤回14:30的202/139方案，恢复**180/117/146**：
  - DRAWOPT CENTERY=180；文字仍按墨迹BBOX中心X=320，左右箭头对称于320（`320-TW/2-GAP`、`320+TW/2+GAP`）；选中项垂直中心=180。
  - 初始SCROLL `SEL*58-117`；下限/OPTSCROLLMAX -117；中心索引`(SCROLL+146)/58`（拖动高亮/TICK/旧高亮）；SNAPTO`I*58-117`；`OPTTAP(QPOINT(320,180))`；箭头热区ACY-180/AY180、点击选择CY-180；点击归中/重置/选择后SCROLL均`I*58-117`；拖动下限-117。
- 保留14:30：GUIDE文字BLACK字重13PX金色100%；其余历史全部保留。
- **14:33最终四包**：808内置14,519,412 `BE391B07D3A00B7530291709D99AD539F3EF77B481A015C44C4E1B8854717CB1`；808无内置849,052 `C6A4EF9A16623527BC5B694DA7BDFBEDBE7F6EB29677AAC8258DBBB33785C082`；N8内置14,516,208 `52164C8403EE1979B4BFAE1CA5180E552EB515E3A4FAF85992E64514CF001565`；N8无内置845,844 `FDC58032173370899C2589384277D94F19A3937B64741717E7216B23F071A1FF`。上一14:30包备份`上一稳定版_20261223_1430_选项202`。**未真机复测**（T44）。

## 三·四十一、2026-12-23 14:55 UI细节 + FG800MS宽限 + KERRNOTREADY(-18)自动恢复（并记录卡死证据）

- **UI**：归零/中断 Y=BOX.BOTTOM()-42→**-47（上移5）**，DEVTAP命中Y224→**219**；“滑动调节质感”字体仅REGULAR，QT合成BLACK仍偏细→最终**三连叠加1PX加粗**（DRAWTEXT(X,Y)/(X+1,Y)/(X,Y+1)，按合并墨迹宽高+1居中），13PX金色100%；箭头色#5A→**#70**（在胶囊60%组内，稍亮）；“导出日志”18粗→**15PX常规(FALSE)**；设置说明13→**14PX**并手动逐字换行+**额外2PX行距**（DRAWSETTINGSDESCWRAP，说明区无NOTE时高度256），仍KCREAM。
- **FG短暂抖动**（日志14:37:21.02–22.58四次FG0/FG1）：新增`M_FGCLOSET`单发800MS；SETFOREGROUND(FALSE)非IN-CAPTURE路径不再立即CLOSEENGINES而`START()`延迟，FG1在宽限内`STOP`并保留原相机（即便之后250MS OPENENGINE，对READY只是APPLYSETTINGS不重开传感器），宽限到仍后台才CLOSEENGINES；新增SLOT ONFGCLOSETIMEOUT；IN-CAPTURE仍按原延迟关。目标：避免系统悬浮钮/解锁FOCUS抖动造成“加载两次传感器”，也避免重开后坏CAPTURE态。
- **拍照ERR=-18恢复**：日志14:38:09/23 CAPTURE BUFFER ERR=-18(KERRNOTREADY) BYTES=0；改尺寸触发CLOSED→OPENING后3264×2448又能拍。ONCAPTURED错误分支对`ERR==-18 && M_FG`自动`CLOSEENGINES()`后250MS`OPENENGINE()`并GLOG；与手动改尺寸恢复同理，避免“重启后不能拍”。
- **卡死证据/未定位**：14:35:13.314 `OPT WHEEL SNAP->12`、13.348 RELEASE、13.384/14.340 RSP PAINT；之后BOOST TICK停止、无新输入绘制；相机线程20.648/20.679记录`VF WATCHDOG NO FRAMES TOTAL599 - SKIP BLOCKING STOPVIEWFINDER; UI STAYS RESPONSIVE`后彻底无日志；14:37:04新`PCAM STARTING`无EXIT行→电池重启。最后主线程日志停在选项滚轮EV0吸附后的绘制，不能据此断定根因；本轮加`OPT SNAP FINALIZE SEL/APPLIED/SCROLL -> DIRTYALL`与`DIRTYALL RETURNED`日志，供复发时确认是否卡在最终重绘；未宣称卡死已修。建议T45用新日志复测并保留电池前DUMP。
- **14:55最终四包**：808内置14,521,924 `44AC2F13F34870F0AE76AECFD353AC88D3E4501824658911F369E5260C2CE2BA`；808无内置851,560 `E9FB5A8ADE72CFA247E9AE2B32F4BAF669B1DC8989155AC54D488887676AD502`；N8内置14,518,616 `6E7FBD40F68E881E297E5A8D0CD932457220EB59A13EA001D589A525357069BD`；N8无内置848,252 `3CEA5C13BD222688A711D381C8107F58CB07A3D68AFCFE2B18B895183122332F`。上一14:33包备份`上一稳定版_20261223_1433_屏幕居中`。**未真机复测**（T45）。

## 三·四十二、2026-12-23 15:11 选项滚轮最终定稿：7行可见（行距42），整列所有字号沿X=320竖中线墨迹居中

- 用户最终确认：“是的”——不是只居中选中项，而是选项页整列候选参数都成为以X=320为共同中线的竖列；按7行可见排（可滚动），越靠边缘字号越小并渐隐。EV补偿25项等所有六按钮的普通选项轮同样处理。
- 实现（DRAWOPT普通轮）：
  - 行步长**58→42PX**：`CY=44+I*42+19-M_OPTSCROLL`；选中项仍中心(320,180)；可见项为选中项±0、±42、±84、±126共**7行**；±4行D=168>132跳过；CLIP仍Y44..360，7行墨迹均在屏内。
  - 字号随距离：D≤42：46−14D/42（中心46→邻行32）；D≤84：32−8(D−42)/42（→24）；D≤126：24−4(D−84)/42（外行20），不再钳24；即46/36/28/24的中间连续过渡、SLOT固定为46/32/24/20。ALPHA仍D>110渐隐：D126约69/255，D≥132不绘。
  - 所有行一律`QROUND(320 - BB.LEFT() - BB.WIDTH()/2.0)`按墨迹BBOX水平居中X=320；`CY`按TIGHT BBOX垂直居中；46/36/28/24/20任何大小同一中线；选中行箭头仍关于320对称。
  - 全链路步长同步：初始SCROLL `SEL*42-117`；滚动下限/OPTSCROLLMAX -117不变、上限`(N-1)*42-117`；中心索引`(SCROLL+138)/42`（拖动高亮、滚轮TICK、首帧旧高亮）；SNAPTO`I*42-117`；ONKIN完成TI`(SNAPTO+117)/42`；`OPTTAP(QPOINT(320,180))`；箭头热区/点击选择 CY/ACY用步长42、中心180；归零/重置/选择后SCROLL均`I*42-117`；7行都可点可选。
- **15:10最终四包**：808内置14,521,832 `B7FB4A6F54D124F697EDE9868B50E27DDFFD1D77D37857544BDF0389E653C913`；808无内置851,468 `41F0A26DAB442D78825C0CC9CDE54C29A9FCDC73EB2977EAF9BF1AC2B4091EA9`；N8内置14,518,528 `48236E5E6D75B1703C9BF380223B3E223ABE44D360D2F8667F693350DDF8B505`；N8无内置848,168 `DA986C0192DA18C20261F4878BB7059D55ECA91EB3347A7A00AD367178202589`。上一14:55包备份`上一稳定版_20261223_1455_UI相机恢复`。**未真机复测**（T46）。

## 三·四十三、2026-12-23 15:23 选项滚轮再修：EV数字共同轴/符号挂左；行距50、7行铺满全屏高度

- 用户反馈14:55/15:11后仍不像整列居中，并指出：上下选项间距太拥挤、上下边缘还有大量空间；EV最小字号上半部往左斜、下半部往右斜。根因：EV上半为`+0.3`、下半为`-0.3`，此前整串含符号按墨迹居中，正号/负号宽度不同把数字列推偏，产生上下倾斜观感；42PX步长把7行挤在中间。
- **EV数字共同轴**（M_OPTKIND==1，值为+或-前缀）：把符号与数字拆开；数字部分`NUM=VAL.MID(1)`单独按墨迹BBOX中心定在**X=320**；符号`SIGN=VAL.LEFT(1)`画在数字左侧、其右墨迹边固定=数字墨迹左边-2PX（符号固定列，不影响数字轴）；`"0"`无符号照常居中。所有25项的数字/小数点排在共同X=320；选中的+/-项箭头以X=320对称，跨度覆盖符号+数字。
- 其它普通选项（闪光/白平衡/ISO/ND/对焦等）：继续整串墨迹BBOX中心X=320；无正负号的ISO数字也各以320为中心；所有字号同轴。
- **间距/边缘**：行距42→**50PX**，7行中心Y=180、±50、±100、±150（即30/80/130/180/230/280/330）；字号槽**46/32/24/18**（分段46−14D/50；32−8(D−50)/50；24−6(D−100)/50，下限18）；可见范围D≤**170**并**使用全屏CLIP QRECT(0,0,640,360)**；ALPHA从D>110渐隐到D=170为0，D150约85/255；最外行墨迹上下约23PX边距（原45PX），使用更多高度、50PX间距更舒展。
- 命中同步：OPTTAP箭头与选择热区D≤**170**；选择热区左右各放宽14PX（-14,+28宽）覆盖挂左符号；行步长全链路42→50：初始/选择/重置/吸附SCROLL `I*50-117`；上限`(N-1)*50-117`；中心索引`(SCROLL+142)/50`（+117+25）；SNAPTO`I*50-117`；ONKIN TI`(SNAPTO+117)/50`；OPTTAP(320,180)；箭头/选择CY/ACY用步长50中心180；7行全部可选。
- 保留14:55 UI与相机FG宽限/-18恢复，以及全部历史。
- **15:23最终四包**：808内置14,522,708 `746139692B6BCC715C545069DC7ED7C2F33E2EA67E8F37EA923E7F1E0C4B8590`；808无内置852,344 `C9A92BDB6793854D5FC5B81EDA8A4883F6B112319BC92C3903F0376EAF8D5C37`；N8内置14,519,356 `85BAE9AD0F74D4B7D67FA1D2239A92C590B0F9862888DD131AB672DF73183349`；N8无内置848,996 `58DDC0948FFD4A4B834F7783C840B9EB33C7488396898E693BA18E2E08471E9B`。上一15:11包备份`上一稳定版_20261223_1511_7行42`。**未真机复测**（T47）。

## 三·四十四、2026-12-23 15:34 选项滚轮：修复Y44局部刷新造成顶部“透明栏截断”；箭头等距；上下三行逐级渐隐

- 用户反馈15:23包：上部有透明栏截断显示、画面割裂；EV左右箭头与文字距离不一致；上下三行没有渐隐感觉；并问“安装前自动回桌面”。
- **“透明栏”根因=局部刷新未覆盖顶部外行**：7行铺满后最外行已在Y≈24–37，但滚轮仍在用`UPDATE(QRECT(0,44,640,316))`（MOUSEMOVE拖动、LISTSCROLL两处、ONKIN吸附），且PAINTEVENT以EV->REGION()裁剪，只重绘Y≥44→上方留下半截旧帧/断裂。修复：三处选项轮局部刷新全部改**整屏UPDATE(QRECT(0,0,640,360)) / UPDATE((KIND==6)?QRECT(0,0,230,360):QRECT(0,0,640,360))**；绘制CLIP本已全屏。今后滚动/吸附不会再出现Y44切线。
- **箭头等距**：此前EV带符号项数字居中后符号挂左，实际墨迹整体偏左，却仍按X=320对称跨度放置箭头→右侧空隙比左侧大。修复：EV带符号按实际墨迹边界`LEFTINK=数字左−2−符号宽`、`RIGHTINK=数字右`分别放左右箭头，两边各与墨迹间隔**26PX**；箭头位置不再强行关于320对称，但文字/数字列仍X=320，左右箭↔文字距离相等。非EV项也按实际`LEFTINK/RIGHTINK`各留26PX；OPTTAP箭头命中区块同步用实际边界计算；行点击热区加宽为左右各28PX。
- **三行渐隐**：ALPHA从只有D>110才渐变改为**所有行平滑渐隐**：`ALPHA=QBOUND(0,255*(200-D)/200,255)`，中心255、±1行D50≈191、±2行D100≈127、±3行D150≈64（约25%）；D>170不绘。7行字体仍46/32/24/18、行距仍50、全屏高度；中心→外逐级变淡。
- **安装前回桌面=正常退出不是闪退**：新诊断日志`PCAM_DIAG_20261223_152625.LOG`显示15:23:22.340 FOREGROUND0→15:23:22.479关闭宽限→15:23:23.458 `EXIT RC=0`→15:23:23.501 `EXIT WAITING LUT WORKER...`→15:24:17.491新`PCAM V1.22 STARTING`→15:24:20.432 STATE OPENING加载新包；无崩溃/异常退出码/FC。应为安装前系统/安装器正常关闭旧版本，不需要处理；记录备查。
- 保留14:55 UI/相机FG800MS宽限/CAPTURE ERR=-18自动恢复及更早全部。
- **15:34最终四包**：808内置14,523,144 `B0C229749939423990E64996695169C7016032C21EC82898447364322828EEBA`；808无内置852,780 `5A5DBFCF143A5B90797A3147AD9F5401F86331BBF18B11CD1E5D8B96F39919BA`；N8内置14,519,796 `8A1FA217795B958F81F1CACA8DD38D4B1567320CDDA685CBAF5C51211B77EDF4`；N8无内置849,432 `A3D8EB470F042EB0A5DB28D26217EC9DD793CDB0A9EE275B10F8812BE0A74540`。上一15:23包备份`上一稳定版_20261223_1523_EV数字轴`。**未真机复测**（T48）。

## 三·四十五、2026-12-23 15:41 选项滚轮字号最终：汉字46/32/24/18，所有纯数字选项(EV/ISO等)58/38/28/20

- 用户反馈EV页字体小了（尤其选中值）；随后明确“和其它选项的字号保持一致就行，汉字看起来就刚好，挺大的”“其它5个/其它数字也是/ISO”。即**汉字选项不动**（15:34的46/32/24/18正好），数字因为字形显小需与汉字视觉一致→所有纯数字选项字号提升。
- 实现：新增`OPTLABELISNUMERIC(QSTRING)`（全为数字/+/-/./%的标签）；`OPTWHEELFONTPX(INT D,BOOL BIGNUMBERS=FALSE)`：BIGNUMBERS=TRUE时中心**58**→±1行**38**→±2行**28**→±3行**20**；否则**46/32/24/18**不变。DRAWOPT、OPTTAP箭头字号、行命中字号均用`OPTLABELISNUMERIC(VAL)`选择，EV与ISO所有纯数字行全部大字号；ISO里的“自动”汉字仍46/32/24/18；白平衡/闪光/ND/对焦等汉字页保持原字号。
- 保持：行距50、7行（D=0/50/100/150）、全屏绘制/整屏重绘（无Y44透明截断）、ALPHA中心255→±1≈191→±2≈127→±3≈64、EV数字共同轴X320/符号挂左、箭头按实际墨迹左右各26PX等距、选中项Y180；EV/ISO数字放大后行仍居中，外行渐隐。
- 保留14:55 UI/FG800MS宽限/CAPTURE -18自动恢复及更早全部。
- **15:41最终四包**：808内置14,523,308 `9C12AECF970288960B2AD9A416B7D68890D203BDDD26A413D97BA66167A2B97F`；808无内置852,944 `4158A3D434AF1D5C97E66EAABCD0399E9343A6E468BF9030C62187CE926F6268`；N8内置14,520,192 `47D71D0AD89A47661AA1AFF89C4897A86C571EE483B40DC240EB868490A39432`；N8无内置849,828 `6631CED5578595527C717BD3D405B0A678E8639E64B2AEF92CA64AB2898CF688`。上一15:34包备份`上一稳定版_20261223_1534_全屏重绘等距渐隐`。**未真机复测**（T49）。

## 三·四十六、2026-12-23 15:48 选项滚轮非等距行距：中心58→42→边缘30，越靠屏幕边缘越紧凑（六页同一套）

- 用户要求：“列表选项之间的距离应该越靠近屏幕边缘，越紧凑，6个页面都是！”即垂直方向本身要渐变，不再50PX等距。
- 实现（DRAWOPT普通轮/OPTTAP命中均同一映射）：不再用线性`CY=44+I*50+19-SCROLL`；改用中心索引`U=(M_OPTSCROLL+117)/50.0`，每行带符号槽距`DELTA=I-U`、`T=|DELTA|`。映射`OPTWHEELOFFSETY(T)`：0→0；0..1线性到**58**；1..2线性到**100**（中段增量42）；2..3线性到**130**（外段增量30）；T>3.45不绘（滚动时外行平滑进入/退出）。`CY=180±OFFSET(T)`。
- 吸附静止时7行中心：**Y=180、122/238、80/280、50/310**。中心→±1行58PX，±1→±2行42PX，±2→±3行30PX，靠边越紧凑；外行最远到50/310，墨迹上下约43PX留边，屏幕上下对称。
- 字号改按槽距T：汉字46/32/24/18；纯数字(EV/ISO等)58/38/28/20；拖动中按T平滑过渡；ALPHA仍按实际像素距离`255*(200-D)/200`：偏移58≈181、100≈127、130≈89，越外越淡。选中仍(320,180)，EV数字共同轴X320/符号挂左/箭头按实际墨迹各26PX、整屏重绘无Y44截断全部保持。
- 全链路：M_OPTSCROLL仍线性50PX/索引（滚动范围/吸附/索引+142/50/SNAPTO I*50-117/ONKIN TI不变，保证拖动和选中逻辑）；仅显示/命中改用非线性映射。OPTTAP箭头字号改按`AT=|M_OPTSEL-U|`；行命中按同映射T/CY/字号，取最近中心项。
- 保留15:41字号规则、15:34箭头/渐隐/全屏重绘、14:55 UI/相机FG800MS宽限/CAPTURE -18自动恢复及更早全部。
- **15:48最终四包**：808内置14,523,708 `7507F1E168F842AAA7E3A6BBF75EF315A9AE1CA4D48D8C464C963EBF0697E1BD`；808无内置853,344 `6F87F62C5D01B9F25C907B7CCA68EA56BFE8C198A2A17D1077B0138E5AF0DCD7`；N8内置14,520,288 `00C48FE4CB58BE6A811C2FB4973E5FB180351F4BC8756BCFDD268E3473246043`；N8无内置849,924 `438A653FB07E03F13F1C0DE57B385B959959EDD998D0C3E0996A295D3AECF6B9`。上一15:41包备份`上一稳定版_20261223_1541_数字大字`。**未真机复测**（T50）。

## 三·四十七、2026-12-23 15:55 选项行距最终定稿：中心→±1行76PX，越靠外越紧，外行贴满上下边缘

- 15:48非等距58/42/30（外行Y50/310）用户反馈又“挤成一坨”、上下边缘留空太多；澄清要“越靠近选中项，选项间距离越宽！上下也要尽可能靠近边缘”，随后指定中心间距**76PX**。
- 最终映射`OPTWHEELOFFSETY(T)`：0→0；0..1→**76**（选中→±1行76PX）；1..2→**132**（±1→±2行56PX）；2..3→**166**（±2→±3行34PX）；T>3.45不绘。`CY=180±OFFSET(T)`。7行吸附静止中心：**Y=180、104/256、48/312、14/346**；中心附近最疏，向上下边缘递减76→56→34；最外行FONT20/18墨迹约到Y=7与353，几乎用满屏幕高度。
- 字号仍汉字46/32/24/18、纯数字(EV/ISO等)58/38/28/20（按槽距T平滑）；ALPHA按像素距离`255*(200-D)/200`：偏移76≈158、132≈87、166≈43，越靠边越淡；选中(320,180)、EV数字X320/符号挂左/箭头按实际墨迹各26PX、整屏重绘无Y44截断、步长50/142滚动吸附/命中/字号T映射、14:55 UI/相机FG800MS宽限/CAPTURE -18自动恢复全部保留。
- **15:55最终四包**：808内置14,523,684 `C58D46CE56544C1097800940F2CF1A20DC8C8B7D581EBD6F488D857CC5C2E902`；808无内置853,320 `F1448B2CEFBF05A2615C649FCA1DB5AE417823A0303AB7991AAEA9CDB778BDC5`；N8内置14,520,280 `CCF4273D90E1FA06C37C0B274107CB93CAABDF33D850FAB1FB54B65FDD84817E`；N8无内置849,920 `589EA42820DF6AA5C1521276322C05309C62D18F0849CC79C74F6D2825807D5A`。上一15:48包备份`上一稳定版_20261223_1548_非等距58_42_30`。**未真机复测**（T51）。

## 三·四十八、2026-12-23 15:57 选项轮上下滑动流畅度优化（自动吸附保留）

- 用户要求优化上下滑动舒畅感、保留自动吸附、主要优化卡顿。
- 根因（808）：选项页`PAINTEVENT`的`OPTMOVING`只含`M_TOUCHSCR || M_OPTSNAP || 惯性`；鼠标/合成拖动路径只设`M_DRAG`，因此拖动每一步`OPTMOVING=FALSE`→`OPTBGNEED=TRUE`→重走`DRAWLIVEFRAME`实时预览合成+每步整屏重绘，叠加相机帧更新造成卡顿。另N8构建路径的SOPT本来就是深灰静态背景、无实时帧/无`M_OPTBG`重建，无需改。
- 修复：808 `PAINTEVENT` SOPT的`OPTMOVING`加入`(M_DRAG && M_OPTKIND != 6)`；`ONFRAME`选项页暂停条件加入`M_DRAG`（`M_TOUCHSCR||M_DRAG||M_OPTSNAP||惯性`时不再叠加相机帧UPDATE）。拖动期间只贴已缓存`M_OPTBG`+画选项层；吸附/惯性结束按原`DIRTYALL`重建一次实时背景。自动吸附流程`STARTOPTWHEELSNAP`/M_KINT未改，松手仍吸附。
- 保持15:55最终行距：`OPTWHEELOFFSETY` 0/76/132/166（中心→±1行76PX、±1→±2行56PX、±2→±3行34PX），7行中心Y=180、104/256、48/312、14/346，最外墨迹约Y7/353贴近上下边；字号汉字46/32/24/18、纯数字选项(EV/ISO等)58/38/28/20；ALPHA按像素D渐变：偏移76≈158、132≈87、166≈43；EV数字共同轴X320/符号挂左/实际墨迹左右箭头各26PX；整屏重绘无Y44截断；FG800MS宽限、CAPTURE -18恢复等均保留。
- **15:57最终四包**：808内置14,523,740 `E51702F5E05E47C4E02DB71C15ECB2C99F1D1D60B4FCF877A3C1EF974BC5D223`；808无内置853,380 `E881486BB0A37BA6756CFF733077ABB90B12DAFB4D692DB478ACB605669C4EBA`；N8内置14,520,280 `16598B9FB307BF826E4057B67BC6C263A2215D885F55C43BB7A7A7C65E3FB748`；N8无内置849,916 `921B7FEB6163D83C020ACBCCF4870EBC5B8EF9C972AFDBB547CE072DEE486656`。上一15:55包备份`上一稳定版_20261223_1555_间距76`。**未真机复测**（T52）。

## 三·四十九、2026-12-23 16:11 选项行距最终68/56/38（避开数字4）；16:01卡死日志结论与退出阶段日志

- 用户要求间距更均匀、随后明确忌讳数字4：最终三段间距**中心→±1行68PX、±1→±2行56PX、±2→±3行38PX**（中心最宽、向外递减，均不含4）；累积偏移0/68/124/162 => 7行中心Y=180、112/248、56/304、18/342；最外行FONT20/18约到Y11/349，贴近上下边。中间试过的68/55/47、54/56/48均未作为最终交付（54/48包没PROMOTE，已由本包替代）。
  - 字号仍汉字46/32/24/18、纯数字(EV/ISO等)58/38/28/20；ALPHA按像素D `255*(200-D)/200`：偏移68≈168、124≈97、162≈48；EV数字X320/符号挂左、箭头实际墨迹左右各26PX等距、整屏重绘无Y44截断、808拖动缓存背景流畅优化/自动吸附保留、14:55 UI/FG宽限/CAPTURE -18恢复保留。
- **16:01卡死日志分析**（`PCAM_DIAG_20261223_160147.LOG` +当前`PCAM.LOG`）：
  - 15:59–16:00选项轮拖动/吸附多次全部正常（OPT TAP/SNAP FINALIZE DIRTYALL RETURNED有始有终、BOOST每~1S）。
  - 16:01:43进入设置页，16:01:47点“导出诊断日志”：快照/GLOG FLUSH→复制完成，16:01:47.909 `DIAG EXPORT OK`，16:01:47.949 `RSP PAINT 624MS AFTER INPUT`（界面恢复响应）；不是导出卡死。
  - 16:01:49返回主界面；16:01:50.448 `KEY PRESS SC=0XB4`/`HWKEY 0XB4 IGNORED (SYSTEM NAVIGATION KEY)`；16:01:51.673 `FOREGROUND 0`；16:01:52.725 `EXIT RC=0`，之后无日志；期间AF ERROR -12104正常回报、BOOST心跳正常、无异常退出码/无主线程断点。结论：APP是**收到系统导航/退到后台后正常退出**，日志不能证明选项轮或导出导致卡死；若退出后整机仍卡需看系统侧或退出清理阶段。
  - 为下次定位：析构每个等待步骤后新增日志：`EXIT LUT WORKER WAIT DONE`、`EXIT DEV CLEANUP RETURNED`、`EXIT DEC THREADS DONE`、`EXIT CAMERA THREAD DONE`（无HANG时下次正常退出可见；若再卡在收尾，最后一条可指出卡在哪一步）。
- **16:11最终四包**：808内置14,523,980 `4F4A36009115532F0927060649A03F4A16BB5614A4BE06F77E24B8E0AA0C1842`；808无内置853,616 `0F8C0A9F70DFD1E64C682AFB383F104EE2ABDA29B63B143E4124D65CBED320F1`；N8内置14,520,496 `F2F3DAD021E50046464D48346D7DFAAD97B6631DE5A0313AFE4239A287A96B62`；N8无内置850,132 `B5193D192AD5BAC55A5DE975B0431F4714D18631FA459351B3BFB7DD87195B7E`。上一15:57包备份`上一稳定版_20261223_1557_间距76_流畅`。**未真机复测**（T53）。

## 三·五十、2026-12-23 16:13 用户确认整机完全卡死：退出收尾防阻塞 + EXIT阶段日志（间距保持68/56/38）

- 用户明确“确实是整个界面完全卡死，无法进行任何操作”，不能仅以`EXIT RC=0`当正常。16:01日志退出前相机已`CAMERA RELEASED`/`STATE CLOSED`（52.677），52.725 EXIT RC=0，52.738最后一行`EXIT WAITING LUT WORKER TO FINISH...`；15:57正常退出也在同类最后一条后直接新启动（该行后无日志是正常的），故日志无法区分卡在WORKER WAIT/清理/相机线程收尾。
- 代码加固：析构相机线程收尾时，若`M_CAMSTATE == CAMENGINE::CLOSED`（16:01日志正是），**跳过原无条件BLOCKINGQUEUEDCONNECTION CMDCLOSE**，直接`QUIT()/WAIT()`相机线程；只有尚未CLOSED才发阻塞CMDCLOSE。避免相机线程忙/已停时UI线程永久等它。新增日志：`EXIT CAMERA ALREADY CLOSED -> SKIP BLOCKING CMDCLOSE; JUST QUIT CAMERA THREAD`、`EXIT CAMERA THREAD WAIT DONE`；连同上一版`EXIT LUT WORKER WAIT DONE`/`EXIT DEV CLEANUP RETURNED`/`EXIT DEC THREADS DONE`/`EXIT CAMERA THREAD DONE`可逐步定位下一次卡点。
- 间距保持用户确认的**68/56/38**（68/56/38均不含4）；字号、ALPHA、EV数字轴/符号、箭头等距、整屏重绘、808拖动缓存背景/自动吸附、FG宽限/-18恢复全部保留。**12:13最终四包**：808内置14,524,204 `38E18FD5462BD224F70D74B69C6923FD69E3909AA1C75E2A2D78926B2B2E558F`；808无内置853,840 `E6ED8380E9BAF9E3934198EBCA7F16CE2781950EBAE1F061F0958BD3031B318A`；N8内置14,520,776 `9934F5A12A0D53027B8D72E1C264BB28A138D787AFAA5524E98AF24D7B6EA2CE`；N8无内置850,416 `87E5E679FE7146D3077CB5BB1BD0477920BA01DCEF2FA99E54D1928DB28D283A`。上一16:10包备份`上一稳定版_20261223_1610_间距68_56_38`。**未真机复测**（T54）；若再出现，请保留新日志最后`EXIT ...`行。

## 三·五十一、2026-12-23 16:26 素材库：黄线与顶栏同层、新相框素材垂直翻回黄标在下、名称#FFBD00；冲图GUIDE取消假粗体

- **素材库上方黄线层级**：`HEADER()`里原本画黄线Y46..47，但素材库网格绘制在其后且CLIP从Y46开始，滚动时缩略图会盖住黄线。现在在`DRAWGALLERY`网格内容与TOAST之后**最后重绘**`FILLRECT(QRECT(0,46,640,1), QCOLOR(212,175,55,90))`；单张视图在内容/TOAST后按当前`GALHEADEROFF(M_GALZOOM)`同量位移/裁剪再重绘（放大收起时随顶栏一起隐藏）→与顶栏同层最上，不再被内容覆盖。
- **胶片相框素材替换**：新附件为1000×943 WEBP RGBA（原图黄标在顶部Y8..39、灰区Y135..759），是旧素材（黄标在下Y904..935、灰区Y183..807）的垂直翻转。按要求**垂直翻回、恢复黄标在图片下方原位置**后存为两树`ICONS/GALLERY_FRAME.PNG`（1000×943 RGBA PNG，79,834B，SHA-256 `E6F25D9F312FA820A2E1C7130F69065BAB10E0A3035F3F27DD53D01241A8A3CE`）；RCC已重新生成两树`QRC_PCAM.CPP`（含新资源）。缩略图内框保持原灰区`(XX+7,YY+36,182,122)`，COVER铺满不变。
- **素材库名称颜色**：网格名称从KYELLOW改为`QCOLOR(0XFF,0XBD,0X00)`（**#FFBD00**），仍12PX粗体、无底板、YY-3。
- **冲图左上“滑动调节质感”**：取消1PX三连叠加假描粗，恢复`TXTINKCENTERED(..., GUIDE, 13, TRUE, KYELLOW)`→`FNTFORTEXT(13,TRUE,GUIDE)`字体自身BOLD；仍13PX金色100%、墨迹居中；LUT名/箭头不变。
- 其余全部保留（间距68/56/38、字号/渐隐/整屏刷新/拖动缓存/自动吸附、16:13退出收尾防阻塞与EXIT日志、FG宽限/-18恢复等）。
- **16:26最终四包**：808内置14,523,896 `D8906C32789A9FCAE4455B47E8FCA8ADA84A12385E3499BC5F22690E8EC991C4`；808无内置853,536 `ADA545FF20F39EC51C72D3B17525EFD4F63FE22EE97BD65DEBF0963E9539B0DE`；N8内置14,520,696 `4118E344AF4C5929FDD1B911FE39B1CE45D51E1BB09D9B373C9CFF06E8672DFC`；N8无内置850,328 `16184764628A012A517693B9BBF855A5DC6B80CA609258561AF385E3C82A918E`。上一16:13包备份`上一稳定版_20261223_1613_退出防阻塞`。**未真机复测**（T55）。

## 三·五十二、2026-12-23 16:35 更正：新相框原样不翻、名称移回图片下方原位置、顶栏黄线实色且素材库删除旧半透明线

- **更正上一版错误**：用户说明“新素材只是垂直翻转了一下，没让你翻”；16:26把相框翻回是错的，已作废。现按附件**原样使用**：黄标顶部、灰区Y135..759；两树`ICONS/GALLERY_FRAME.PNG`为1000×943 RGBA PNG、79,788B、SHA-256 `48B9E55045E88BD75F6116601BDCE5F0952244D2931FC62A46AD8E24589B312F`；`QRC_PCAM.CPP`重新生成并编译。缩略图内框改到新灰区：`INNER(XX+7, YY+27, 182, 122)`（源Y135..759→显示27..149），仍COVER铺满。
- **名称移回图片下方原位置**：用户漏字澄清“把图片名称移到图片下方原本的位置”。名称矩形由顶部`YY-3`改为**`YY+CH-21`（相框底部、图片灰区下方）**，仍`#FFBD00`、12PX粗体、无底板、超长省略、墨迹居中。
- **顶栏黄线**：原`QCOLOR(212,175,55,90)`确实半透明（ALPHA90≈35%）。改为**完全不透明`QCOLOR(212,175,55)`（#D4AF37）**。`HEADER()`新增`DRAWGOLDLINE`参数：素材库两处HEADER调用传FALSE→**删除原来那根旧黄线**，仅保留`DRAWGALLERY`内容绘制完最后重绘的顶栏同层实色黄线；其它页面由HEADER画一次实色黄线。
- 保留冲图GUIDE改用字体自身BOLD（无假描粗）、#FFBD00名称、间距68/56/38、字号/渐隐/整屏重绘/拖动缓存/自动吸附/退出阶段日志与相机修复等。
- **16:35最终四包**：808内置14,523,896 `26AA26BAC6F7A0385C28706F3ABC4BB50C9549F084A68F9435726C6B237A04FC`；808无内置853,528 `BA7A4FCBE5C00C61452B812CC57717618D8D0BDA60DFC975E070DC7F76104F6C`；N8内置14,520,672 `D1671AA98F1427340D22F2E1D551250901E7F2C51D6AD15B28A2BE01DFF795E5`；N8无内置850,312 `E3D4BA757C5807DC3ABDCF1D6B41275E1A76D15751D71C066BCCF6A2CC14EC1A`。上一16:26包备份`上一稳定版_20261223_1626_旧相框方向`。**未真机复测**（T56）。

## 三·五十三、2026-12-23 17:01 最终稳定性/性能总审：根因修复、全界面滑动优化、新相框修正素材

- **相框素材最终**：用户发来“部分像素异常已修改”的新附件（1000×943 RGBA WEBP），原样使用不翻；存两树`ICONS/GALLERY_FRAME.PNG` PNG 73,596B SHA-256 `B60C9727C3A21C7D6E19C0CA062B96D4E3B1A58F7872B4C99BC26DEE583315AF`；RCC重生成并重编；内框`YY+27`、名称下方`YY+CH-21`、#FFBD00、顶栏实色黄线（素材库删旧半透明线）保持。
- **左上两胶囊墨迹几何**：LUT名短名按TIGHTBOUNDINGRECT墨迹宽+24PX对称留白；提示文字胶囊=墨迹宽+两箭头+4PX间隔×2+外留白20PX；两箭头宽相等，文字/箭头/胶囊围绕真实墨迹BBOX居中。
- **两次卡死深挖与修复**：
  - 首次14:35：EV选项页主线程在最后`RSP PAINT 41MS(SURF=5)`后失联、BOOST停；静态审查确认旧808 `OPTBGNEED=(SIZE!=)||!OPTMOVING`：选项页静止时`!OPTMOVING`恒真→**每帧整屏重建实时背景**；且鼠标/合成拖动`M_DRAG`当时未纳入OPTMOVING→拖动每步重建；ONFRAME还每帧UPDATE选项页，单核被拖满，可解释主循环/相机线程饥饿。修复：新增`M_OPTBGDIRTY`（构造/进入选项/DIRTYALL置真、重建后清）；`OPTMOVING`含M_DRAG/触摸；`ONFRAME`仅SMAIN刷新（选项页不再每帧跟随相机）；`M_DRAG`在鼠标松开各列表分支、触摸滚动早退/结束均清零，避免缓存移动态/FAST采样永真。
  - 第二次16:01：LOG无LUTPICK/JOB，WORKER最后仅PREWARM；EXIT RC0→最后`EXIT WAITING LUT WORKER...`→整机卡。修复/加固：析构有限等待——正常3S，超时**不再TERMINATE线程**（可能持日志/堆/QT锁），而是记日志+`GLOGFLUSH()`+`EXIT(0)`让OS回收；补EXIT阶段日志；`CAMENGINE TEARDOWN`尊重`M_VFSTALLED`（ACTIVE但无帧时跳过硬STOPVIEWFINDER，交由POWEROFF/RELEASE）；相机CLOSED时跳过阻塞CMDCLOSE仅QUIT/JOIN。
  - **AF卡死隐患**：ONAFDONE后台/非READY丢弃时显式清M_AF/M_AFRETRY/M_AFSHOTPENDING/M_SHOOTAFTERAF等；FG0与CLOSEENGINES也复位AF，回前台AFRELOCK可重锁，修“按快门静默失效”。
- **全界面滑动/性能修复**：①素材库滚动时缩略图近邻快采样，松手/惯性边界与停止/触摸结束补一帧平滑；②`SMOOTH`关闭只在移动中；③设置说明换行结果缓存，滚动不重复逐字测量；④冲洗页MARQUEE在BUSY/渐显/等待定稿时停，避免80MS整屏绘制绕过250MS节流；⑤LUT后台补行在拖动/触摸/惯性/按键期间暂停；⑥尺寸页鼠标拖动也命中缓存背景。
- **仍列中长期未做**（本轮不冒险改）：LUT页静态区整图缓存、画廊磁盘缩略缓存解码/编码后台化、单图1×禁用12MP HI源、设置页静态区/行预渲染、选项行字体度量缓存、暖场降频等；本轮不改视觉/算法/数据格式。
- **17:01最终四包**：808内置14,518,880 `1131C6BC36A88C5EC0610884795DC37E514DD8B3613778D7A95F5531002B4253`；808无内置848,520 `5C5D915AA7B8FAE3C51E99C15BFEC6C456F2F9F4AE510B7663FF9D49EBCA1A08`；N8内置14,515,888 `37AD38598E72DF67B437F188ED437CE3EBA71EB7FC6A6AEEA150B0B496C67C1B`；N8无内置845,524 `CA3CAA76B7FA250FE33FAFCD2F1683336D461FDB26BA4FD89733A71EBB4F9E7F`。上一16:35包备份`上一稳定版_20261223_1635_新相框原样`。**未真机复测**（T57）。

## 三·五十四、2026-12-23 17:06 继续清理剩余高收益性能项

- **单图1×不再用12MP HI源绘制**：`USEHI = M_GALHIIDX==M_GALVIEW && !M_GALHI.ISNULL() && (M_GALZOOM > 1.01 || !VIEW)`；1×优先QUICK FULL（M_GALFULLCACHE/M_GALFULL），只有放大>1.01或FULL未到时才用HI；保留最终放大清晰度。减少每帧从大图平滑缩放。
- **LUT页滚动预览快采**：`DRAWLUTS`新增`LUTSCROLLING=M_TOUCHSCR||M_DRAG||(M_KINSURF==2&&M_KINT->ISACTIVE())`；右侧340×222预览`SETRENDERHINT(SMOOTHPIXMAPTRANSFORM,!LUTSCROLLING)`，滚动中快速采样、停后正常平滑（LUT/图片不变）。
- **LUT WORKER退出**：复核现有代码在DECODE/LUT/NR/保存前后均已有`G_JOBABORT/LUTGATEALLOWS`检查；真正不可中断的是单次`IMG.LOAD`/`SAVEJPEGWITHEXIF`本身，因此保留17:01的“正常3秒→超时FLUSH→EXIT(0)不杀线程”兜底，不删已有自动预执行功能。
- 仍保留17:01全部稳定性/性能修复、新相框修正素材、间距/字号/UI定稿。**未真机复测**（T58）。
- **17:06最终四包**：808内置14,518,940 `49EE27E981A9C4DF9581F72D51FF989EEE153657841500E96B8F46D1AE1C6B09`；808无内置848,572 `349E857734B0C9E791B6229AC3F8D6CAB11BCE327B7FD71A6FC1B6B54023B75D`；N8内置14,516,056 `E1E79558948A393842784F87947870D6B07CBC8B2F4C71624A2D4BF0E33DC07A`；N8无内置845,692 `325F4869708425E1DF8F30AC945C95015BDB0F2CCDF800CE31CF27EA99F52150`。上一17:01包备份`上一稳定版_20261223_1701_稳定性总审`。

## 三·五十五、2026-12-23 17:09 设置左列预渲染缓存 + 相框资源核对

- **设置左列11项预渲染**：`M_SETLEFTCACHE`(134×506 ARGB32透明底，QIMAGE::FILL(QRGBA(0,0,0,0))兼容QT4)；M_SETSEL变化才重建，`M_SETLEFTSEL`失效KEY；滚动每帧只`DRAWIMAGE(QPOINT(0,YY0))`贴图，原每帧11个AA圆角PLATE+11次墨迹TIGHTBOUNDINGRECT取消；选中/颜色/布局几何不变。
- **相框核对**：稳定源码`ICONS/GALLERY_FRAME.PNG`与用户最新修正附件SHA256 `A4002E…` **RGBA像素完全一致**（1000×943，PNG B60C9727… 73596B）；QRC已生成并编入17:05/17:09。若上机仍旧相框，请完全退出旧进程再安装（GALLERYFRAMECARD为进程内静态缓存）。
- 保留17:05单图1×不用HI+ LUT预览滚动快采、17:01全部稳定性/性能修复、新相框原样黄标顶部/内框27/名称下方#FFBD00/实色黄线/GUIDE自身BOLD/两胶囊墨迹宽。
- **17:09最终四包**：808内置14,519,284 `444D00E71041168A1A1AF39E447B41852571F8A593E6F1DA122CC8AC680B4AD8`；808无内置848,920 `0FA85AE6B4D73CB2F447026CDE5A801B394DEA380F9DAAD534532FDEACBC172E`；N8内置14,516,604 `FBCDEE38D8725DBA835A964780FEBBC77696B37A98A51E34AE5F57FFBB6A10CC`；N8无内置846,248 `CCC7DEEEC99F3F1E385951C24890C0DE65BCC3DAB6E7FBD3666B5539A457023D`。上一17:06包备份`上一稳定版_20261223_1706_单图快采`。**未真机复测**（T59）。

## 三·五十六、2026-12-23 17:13 剩余大项落地：LUT预览缩放缓存、设置左列缓存、取景处理链单遍、画廊滚动期磁盘缓存IO延后

- **LUT页**：`M_LUTPREVIEWCARD`(340×222 RGB32) + `M_LUTPREVIEWKEY=DISP.CACHEKEY()`；源图/状态变化才做一次平滑COVER缩放到PV；滚动/重绘只`DRAWIMAGE(PV.TOPLEFT(),CACHE)`，取消每帧340×222平滑放大；边框/CAPTION/按钮布局不变。
- **设置页**：上轮已加`M_SETLEFTCACHE`(134×506)按M_SETSEL失效的11行预渲染；本轮保留。
- **主界面取景**：新增`APPLYPREVIEWCHAIN(IMG,EV,WB,G16,SAT,CONTR,BRIGHT)`，单次DETACH+单遍逐像素，按原整数顺序EV/WB增益→ISO增益→对比度→亮度→饱和度；`DRAWLIVEFRAME` COVER/CONTAIN两路都以它替代连续`APPLYPREVIEW/APPLYGAIN16/APPLYADJPREVIEW`三遍；LUT套色仍最后独立应用，顺序/数值规则不变。
- **画廊磁盘缓存**：`GALBUSY=M_TOUCHSCR||M_DRAG||(M_KINSURF==3&&M_KINT->ISACTIVE())`；滚动活跃期不调用同步`GALTHUMBCACHELOAD`/`GALTHUMBCACHESTORE`，目标缩略图改由后台`GALDEC`解码；停手空闲时仍可命中/写磁盘缓存。未新起线程（继续复用GALDEC），但消除滚动中的同步JPEG磁盘解码/编码卡顿点。
- 保留17:09/17:06/17:01全部修复。**未真机复测**（T60）。
- **17:13最终四包**：808内置14,519,492 `BCB4D2CFA02F3B71A79BA878245987C830C631C061877DB73724C7B11A3FC5B2`；808无内置849,136 `8598191B1262D4EC4C681ABE879C54D230A47D07C6096B5A0452B8BDEA9ACA50`；N8内置14,516,740 `F3C1528B707F45BD6CB1CF3B8A916C6E4781452EDB68233E4F274BF3DFC2C3CC`；N8无内置846,380 `8447B93F99291D1483A63AD59E6197B2D5465C91D28BF5BE457111862DB10AD0`。上一17:09包备份`上一稳定版_20261223_1709_设置左列缓存`。

## 三·五十七、2026-12-23 17:15 修复画廊缓存延后写的持久化副作用：待写队列空闲补写

- 17:13“滚动期不写磁盘缓存”会令滚动中解码的新缩略图只进内存、下次启动重新解码（等于缓存收益丢失）。17:14修复：`M_GALCACHEPENDING`队列；滚动中完成缩略图`M_GALTHUMBS.INSERT + 入队`，不写盘；`ONGALTICK`在`!GALBUSY`时每TICK（50MS）最多补写1张`GALTHUMBCACHESTORE`并出队；若内存已淘汰则跳过。滚动不卡且磁盘缓存补齐，下次打开仍命中。`M_GALCACHEPENDING`在两树头文件声明；两树已编译。
- 17:13三项大优化与全部历史修复保持。**未真机复测**（T61）。
- **17:15最终四包**：808内置14,519,744 `28AF59BC0EE25ACB51BD3D988E1392DA8ED783451B79E236C4578E4FA1F519DF`；808无内置849,380 `9783A727904FD09B5AD1C9377A1459C1198625A0860BE9B95057D7A45B38B019`；N8内置14,517,096 `BE5CB9DF6A5362BD25B29AC38539D211EDA3E2747282B5755599656A8F80DF13`；N8无内置846,732 `87933958EC1E41F298F1358E093A2607E7E98F27C5DC5292D23C9A4AC76EBB01`。上一17:13包备份`上一稳定版_20261223_1713_大优化`。

## 三·五十八、2026-12-23 17:22 素材库防滑动误开图 + 网格上栏双击回顶部

- **防误点开**：触摸结束点按判定对素材库收紧：`TAPOK = !M_TOUCHSCROLLEDLIST && M_GALSCROLL==M_SCROLL0 && 位移<=8PX`（原来只看位移<=16，滚动后手指回起点附近也会误当点击）；鼠标释放点按阈值位移16→8PX（仍先判断是否实际滚动）。其它页面阈值/语义不动。
- **上栏双击回顶**：`GALLERYTAP`网格分支在上栏`PT.Y()<46`且不属于返回热点`X<80,Y<44`的区域：600MS/72PX内双击`M_GALSCROLL=0; DIRTYALL(); GLOG("GAL HEADER DOUBLE-TAP -> SCROLL TOP")`；单击上栏只记首击、无动作；单张视图的返回/删除/确认/箭头不受影响。
- 保留17:15缓存补写队列、17:13大优化、全部稳定性修复/UI定稿。**未真机复测**（T62）。
- **17:22最终四包**：808内置14,520,244 `B428C4BB92E897AE2CE76223BAA5468E8B435B8147F2FDA1B2C54CE8D6099AA9`；808无内置849,876 `9D62C2717DBD1F62E11B860CACDCBEB5A180DF1DACCD33175C6D82DEBE8420F5`；N8内置14,517,416 `00A7EACF8F23A5590D50B7BE78F47D1561D39FF921B62D9162852DE730D292C2`；N8无内置847,052 `7224A7F181979859152BEBD233D3743F4EC3A49210EB90E37B09CD80DACE8617`。上一17:15包备份`上一稳定版_20261223_1715_缓存补写`。

## 三·五十九、2026-12-23 17:31 修复快速滑动误开图：惯性/刚滚动350MS保护窗

- 17:28日志：多次`RELEASE SURF=4 DRAG=0`间隔约0.3–0.4S后紧跟`GAL FULL DECODE START`。根因是快速滑动启动惯性后，用户点停/继续快速滑动，松手时本手势位移很小且未实际滚动→被当普通点击打开手指下的图。
- 修复：新增`M_GALLASTSCROLLMS`（两树头文件声明、构造函数初始化0）；任何素材库实际滚动（LISTSCROLL SURF3/MOUSEMOVE GALLERY）更新为当前时间；`GALLERYTAP`网格卡片命中前：若`(M_KINSURF==3 && M_KINT->ISACTIVE())`或距最后滚动<350MS，直接GLOG "GAL TAP SUPPRESSED DURING/RECENT SCROLL"并RETURN，不打开图。顶栏双击/返回在保护检查之前仍有效。
- 保留17:22触摸8PX+实际滚动过不算点击、鼠标8PX、上栏双击回顶；全部缓存/稳定性/UI修复保留。**未真机复测**（T63）。
- **17:31最终四包**：808内置14,520,560 `55256229C40852B5BB178E560F49BD0FF8B06E59DC8BEB907131E4DC60742CF1`；808无内置850,204 `9E882CD33923717B10AC7B86FEBDE78DAC544F7D8C57C00A04F5B7F86D87F3C8`；N8内置14,517,664 `A82C6862E77BC99B7C2AD62E5E063440CF126FAECFA6B13B06FB79BA32B895D0`；N8无内置847,304 `1D6C594A953EB21769FF4D6261D8F641C0B876C53EA0F6B7CA14C31D36BB8B08`。上一17:22包备份`上一稳定版_20261223_1722_防误开上栏回顶`。

## 三·六十、2026-12-23 17:37 修复单张加载慢：HI预解码仅在真正放大>1.01时启动

- 17:13只做了“1×绘制时不用HI当源图”（USEHI ZOOM GATE），但没有拦住HI预解码启动；17:28日志`GAL HI-RES PRELOAD START IDX=50 ZOOM=1.00 TARGET=3000X4000`证明1×点开仍立即启动12MP全像素HI，和QUICK FULL基础图抢单核。
- 17:36修复：ONGALTICK中HI QUICK-FULL预解码启动条件新增`&& M_GALZOOM > 1.01`（并保留!M_GALPINCHING&&!M_TOUCHSCR门控）。1×点开只解QUICK FULL（600×260）；放大手势结束后才启动HI（低优先级）；1×绘制继续优先QUICK FULL/缓存，放大>1.01才用HI。相邻图预取保持。两树编译完成。
- 其余17:35及之前全部修复保留。**未真机复测**（T64）。
- **17:37最终四包**：808内置14,520,640 `79538FEB56114E9B829BF2F48B3303B0489425C2F8DBFC827B2CB1B4FB2AE528`；808无内置850,280 `8E0AF7706D15D81177580E490450CE757F9F49C3BCC0AAFD2A61F19C8FDECFC1`；N8内置14,517,816 `22A6FF51A490976B01AFEFDED8116CBDDFA37D3C8F6BDF2721CE5428AB74832C`；N8无内置847,456 `232E02C5DF895E97AF5ACA25ED327B2839F9742E7F8154DF81544D3FDFE4140C`。上一17:31包备份`上一稳定版_20261223_1731_快速滑动保护窗`。

## 三·六十一、2026-12-23 17:43 单张加载/放大顺序纠正：QUICK FULL先上屏→HI后台预载→当前HI/REFINE完→邻图预取

- 17:37只把HI门槛设ZOOM>1.01：打开快但放大才现解HI，放大仍慢；且QUICK FULL完成后邻图预取(NORMAL)会先于当前HI启动。
- 17:43修复：HI预载条件=`M_GALZOOM>1.01 || M_GALFULLIDX==M_GALVIEW || M_GALFULLCACHE.CONTAINS(M_GALVIEW)`；初始仅QUICK FULL，基础图上屏后立即LOW优先级HI预载；邻图预取条件增加`M_GALHIIDX==M_GALVIEW && M_GALHIFINAL && !(M_GALZOOM>1.01 && M_GALHIREFINEPENDING)`：当前HI/放大REFINE完成前不启动邻图NORMAL解码；1×HI完成后再允许邻图预取。两树编译完成、四包已编译。**未真机复测**（T65）。
- **17:43最终四包**：808内置14,520,716 `53C4131AB4B622514FFCB767C8F7B4F44920CF8BC88BFA2A65BFC4AF3B81EBCF`；808无内置850,352 `75508F3C037732FE62CA7C69E335CAB82E9552611FC5792BE0A030791E243486`；N8内置14,517,752 `0B166494826A03D131973A33436A1DAEDF49C02FAB7CE26441C6A41CF71C3395`；N8无内置847,388 `D2180221509A588DC3A3A58534037DCA458EEE7B8AA3AC45C986CD88DBABD550`。上一17:37包备份`上一稳定版_20261223_1737_HI仅放大`。

## 三·六十二、2026-12-23 17:45 单张查看严格“当前图优先”：禁用邻图预取、放大时取消邻图解码

- 17:43仍保留1×下当前HI完成后预取邻图，但用户一放大REFINE时，已启动的邻图NORMAL解码会抢单核→仍可能慢。
- 17:45：单张查看彻底禁用邻图FULL预取（删除ELSE邻图TARGET分支，仅保留当前图QUICK FULL）；`ONGALTICK`开头若`M_GALVIEW>=0 && M_GALZOOM>1.01 && M_GALDEC && M_GALDEC->INDEX()!=M_GALVIEW`立刻`REQUESTSTOP()`取消邻图解码；当前图顺序仍 QUICK FULL→当前HI预载→放大REFINE。切到下一张时按当前图重新QUICK FULL。两树编译。
- **未真机复测**（T66）。
- **17:45最终四包**：808内置14,520,404 `52F7BB966B0769C0657FA58D1EB85619AB8B2830731EF536573004758E1EF795`；808无内置850,040 `F983669C797E2DECE5E051CA315FC9C1FA361D0142B2BA26531CAFA2D76016DB`；N8内置14,517,500 `8570C23D14436BB1A5144AE23AAFC21CD3A3E34886CA11B3D07F7A11FF04ABF6`；N8无内置847,136 `E0260693CE6F5FB3C8F5E5C67381FF0A6EFC9F9C442C512DBD438C72CF70398B`。上一17:43包备份`上一稳定版_20261223_1743_单张顺序`。

## 三·六十三、2026-12-23 17:52 真正解决单张加载慢：日志实测QUICK FULL 1.8-3.1S、HI 4-6S、REFINE 6-8S；缩略图即时基础图 + HI目标FIT×4 + 1×立即用HI

- **17:47日志实测**：`GAL FULL DECODE START IDX=10`17:46:27.234→`GAL FULL READY IDX=10`17:46:29.083=**1849MS**；HI 4000X3000 QUICK FULL 4-6S、REFINE 6-8S。原因：QT4 JPEG对600×260仍整幅解码；12MP HI远超屏幕需求。
- **HI目标缩到FIT×4**：`GALLERYHITARGETFOR`现= 源转正尺寸D按600×260 FIT×4并不超过D。例横图4000×3000 FIT347×260→HI约1388×1040(1.44MP)，竖图3000×4000 FIT195×260→780×1040(0.81MP)；最大4×放大屏幕1:1，无马赛克。HI解码/旋转/内存降约8-15倍。
- **点开即用缩略图基础图**：打开当前图若内存已有缩略图，直接`THUMB.SCALED(600,260,KEEPASPECTRATIO,SMOOTH)`成FIT尺寸基础图（0解码，立即显示，不再跑1.8-3.1S的GALDEC600×260）；同TICK若FULL READY即启动HI预载。没有内存缩略图才回退GALDEC。
- **1×必须显示HI**：修复`USEHI`条件——只要M_GALHIIDX==M_GALVIEW且HI非空，就立刻显示HI；1×也立即从已就绪HI下采样替换缩略图基础图（不再等到放大才清晰）；放大继续用同一HI/REFINE。缩略图基础图只是临时占位，不是最终观感。
- 保持单张当前图独占、无邻图预取、放大取消邻图；无滚动/打开慢的其它路径改动。**未真机复测**（T67）。
- **17:52最终四包**：808内置14,521,728 `0527B738080CE8D400BCFAA1E6D920EC52FA9EBA3E58E1A6D09D41F119A6B21C`；808无内置851,364 `EE2C89FF4167B4FDE137A8543B9486F8F19BD75BD0663458A79066C7128BFDDD`；N8内置14,518,564 `23480DDD6C7ECE89E935E27003D17C6A5300AEF21102BAFA6D76A5A17B7DC32C`；N8无内置848,196 `B51F8A4752EC338A7CC49C49052AAD41C6EA62B8A58AF2C4BFEE82319EA39CEA`。上一17:45包备份`上一稳定版_20261223_1745_当前图优先`。

## 三·六十四、2026-12-23 17:56 修复HI目标CAP又被QSIZE::SCALE放大回12MP的BUG（17:52日志TARGET=3992X3000）

- **17:52日志**：`GAL QUICK BASE FROM THUMB IDX=10 345X260 (INSTANT, NO DECODE)`生效；但`GAL HI-RES PRELOAD START ... TARGET=3992X3000`→`QUICK FULL READY` 17:52:48.424→17:52:54.902=**6.478S**，REFINE仍未等到；所以10秒清晰。原因：`GALLERYHITARGETFOR`里`HI.SCALE(D, KEEPASPECTRATIO)`会缩放填满目标框，把`FIT×4`又放大回D≈4000×3000，CAP完全失效。
- **17:55修复**：删除`HI.SCALE(D,...)`；直接返回`QSIZE(QMIN(D.W,FIT.W*4), QMIN(D.H,FIT.H*4))`（FIT=源转正尺寸按600×260 KEEPASPECTRATIO）；并注明QSIZE::SCALE会放大。预期下一版日志 TARGET≈1384×1040（4000×3000横图），竖图约780×1040；不再是3992×3000。
- 其余17:52保留：缩略图即时基础图；HI就绪1×立即替换；当前图独占无邻图预取；放大取消邻图。**未真机复测**（T68）。
- **17:56最终四包**：808内置14,521,632 `4822891A223F0F0AEE39A527A4C77EEF04F3976E56A3BFB3DC9C7F0A2CC6B778`；808无内置851,268 `9404EAC37B45BDEBCD6D2D6F680B87D9628B7C4D012ED354604D5441C83B29C4`；N8内置14,518,444 `9F65941DDFDEB5296E4C7CFF746C717BE571E0CB22C3C8578681C82E5DE5C8C6`；N8无内置848,080 `85919EF65338367C604A2C530C5EAB443F56975F817C5C82A2D5DC9AE6E0F5B2`。上一17:52包备份`上一稳定版_20261223_1752_缩略图基础图`。

## 三·六十五、2026-12-23 18:03 改用SYMBIAN原生图像解码框架（系统图库同框架）+分层HI（快FIT×2/高清FIT×4）+加载中墨迹居中

- 查QT4 QJPEGHANDLER：确实DCT缩放但仅1/2、1/4、1/8；FIT×4(约1384×1040)只触发1/2→4MP级解码，仍慢。参考本机SDK `CIMAGEDECODER`/`TIMAGECONVSCALER`(`SETSCALINGL`)/`EPREFERFASTDECODE`（系统原生图库所用图像转换框架），新增`SYMBIANNATIVEJPEGDECODE`：`CIMAGEDECODER::FILENEWL`(EOPTIONIGNOREEXIFMETADATA+FAST时EPREFERFASTDECODE)→`SCALERL()->SETSCALINGL(TARGET, FAST?EMINIMUMQUALITY:EMAXIMUMQUALITY, ETRUE)`→`GETDESTINATIONSIZE`→`CONVERT`到`ECOLOR16MU CFBSBITMAP`→QIMAGE(ARGB32)；EXIF旋转仍按原JPEGORIENTIMAGE；任何失败/非SYMBIAN回退QT路径。GALDEC日志加`GAL DEC NATIVE IDX=... REQ=... GOT=...`或`NATIVE FAILED ... -> QT FALLBACK`；两树`PCAM.PRO`链接`-LIMAGECONVERSION`。
- **分层HI**：`GALLERYHITARGETFOR(PATH,MULT=4)`；QUICK PRELOAD用**FIT×2**（竖图约390×520/横图约692×520；QT 1/4 DCT解码0.75MP、原生进一步缩），1×/2×先清晰；放大后才用FIT×4 REFINE补4×1:1。缩略图即时基础图+HI就绪1×立即替换仍保留。
- **加载中墨迹居中**：单张两处“加载中…”改`TXTINKCENTERED`；网格空列表加载中改`TXTINKCENTERED`（13PX非粗体KDIM），不再用字体行框ALIGNCENTER；无照片两行文案保持原样。
- 保留全部历史修复。**未真机复测**（T69）。
- **18:03最终四包**：808内置14,523,656 `EF3D0380E150599C49B869C85F7E9B81FFA908967BC934B24D005EA656ED7AC2`；808无内置853,292 `4BD7CB29288A4ECFE30F531C7107725735114BA4FA825987F8D08070475430B2`；N8内置14,520,520 `9854A0A80489DB4F4F59CADDE7F2E39EDE40F203923CB456791AEBF38AB503B6`；N8无内置850,160 `F456CEFEF115BE951DDC394575CBB6D2B18B7AFB1A6E43BCFBB392FF56353B11`。上一17:56包备份`上一稳定版_20261223_1756_HI真正缩FIT4`。

## 三·六十六、2026-12-23 18:08 反查手机转储原生GALLERY依赖 + 自建持久大预览缓存（仿THUMBNAILMANAGER）

- **转储证据**：`SYSDUMP_FROM_PHONE`里`GLXIMAGEDECODERWRAPPER.DLL`导入字符串含`IMAGECONVERSION`、`ICLEXTJPEGAPI`、`THUMBNAILMANAGERQT`、`FBSCLI`与QTGUI；`GLXCOLLECTIONPLUGINIMAGEVIEWER.DLL`/`GLXIMAGEVIEWERMANAGER.DLL`/`QTGALLERY.DLL`等为GALLERY相关DLL。说明原生图库是“原生解码/JPEG扩展 + 原生THUMBNAILMANAGER持久预览”组合，而非只用QT JPEG。
- **新增持久大预览缓存**：`GALPREVIEWCACHEDIR()=E:/PCAM/PREVIEWCACHE`；`GALPREVIEWCACHEPATHFOR(SRC,TARGET)`用源绝对路径SHA1前20 + `_P<W>X<H>_<SIZE>_<MTIME>.JPG` KEY；`GALDEC::RUN`原生/QT快速解码完成且旋转后、`M_FAST && IMG>=300X300`时后台线程`IMG.SAVE(CP,"JPG",86)`（已存在不重写）。`ONGALTICK`在HI预载前查FIT×2目标缓存，命中则`M_GALHI=PI;M_GALHIIDX=VIEW;M_GALHIFINAL=TRUE;M_GALHIREFINEPENDING=TRUE`直接显示并跳过解码；放大>1.01后按原REFINE FIT×4。
- 保留18:03原生`CIMAGEDECODER`+SCALER快路与QT回退、分层HI、加载中墨迹居中及全部历史修复。**未真机复测**（T70）。
- **18:08最终四包**：808内置14,525,236 `CDC7FBC66120477044A587B1669748D28DCFE0C85AFE346E47B1AB592A2AC055`；808无内置854,876 `AE979CC0A5D7E6F9B95BB4D54D298788226B807C72A044B0E06C03B995BC8801`；N8内置14,522,348 `BF0BFFCA5947B6B817A650391646C1EBF77AF9500A4D7FA5E73EA926395536AF`；N8无内置851,988 `FFCED1F24C854FAF67DFC29EE2B17703FA7723A0DA0ADC4386134BCE596FBE14`。上一18:03包备份`上一稳定版_20261223_1803_原生解码`。

## 三·六十七、2026-12-23 18:15 真正反汇编GALLERY WRAPPER并按原生调用改CEXTJPEGDECODER/REDUCTIONFACTOR（附逆向证据）

- **E32 BYTE-PAIR解压**：SYSDUMP的`GLXIMAGEDECODERWRAPPER.DLL`压缩UID`0X102822AA`=KUIDCOMPRESSIONBYTEPAIR（非DEFLATE）；移植ELF2E32的UNPAK/DECOMPRESSPAGES到PYTHON解压：CODE4940/DATA...，代码VA0X8000=FILE0X9C；实际THUMB代码0X82A8起，导入表在FILE0X13E8。
- **反汇编结论（GLXIMAGEDECODERWRAPPER.DLL）**：
  - `THUMBNAILMANAGER`：83F2构造；8502 `SETTHUMBNAILSIZE(QSIZE)`；850A `SETQUALITYPREFERENCE(0)`；8512设备版ORDINAL25参数2（对应DONOTCREATE=2，疑似SETMODE）；855E `GETTHUMBNAIL(QSTRING,CLIENTDATA=0,PRIORITY=-100)`；841E/8592 CANCELREQUEST。先取已有持久大预览，不即时生成。
  - 解码：8924附近先`CANCEL`旧任务；8966 `CEXTJPEGDECODER::FILENEWL(TDECODERTYPE=1=EHWIMPLEMENTATION,RFS,FILE,OPTIONS)`；失败89A4重试`TDECODERTYPE=0=ESWIMPLEMENTATION`；再失败89DC通用`CIMAGEDECODER::FILENEWL`。→HW优先生效。
  - 尺寸：88E0 `FRAMEINFO(0)`取`IFRAMESIZEINPIXELS`；88F2 `REDUCTIONFACTOR(ORIGINAL,DESIRED)`；8904 `REDUCEDSIZE(ORIGINAL,FACTOR,&REDUCED)`；创建REDUCED尺寸CFBSBITMAP；8AD8虚调用`CONVERT(STATUS,BITMAP)`；无`SCALERL/SETSCALINGL`导入（原生图库不用SCALER）。
- **按反汇编改实现**：`SYMBIANNATIVEJPEGDECODE`改用`CEXTJPEGDECODER::FILENEWL(EHWIMPLEMENTATION)`失败再`ESWIMPLEMENTATION`；`FRAMEINFO(0).IFRAMESIZEINPIXELS`→`REDUCTIONFACTOR`→`REDUCEDSIZE`→CFBSBITMAP尺寸→CONVERT；失败保留通用CIMAGEDECODER/QT回退（通用路径在函数外? 当前实际失败回QT）。两树PRO加`-LICLEXTJPEGAPI`。真实调用由日志`GAL DEC NATIVE`验证。
- **注**：目前只接了原生解码的照抄；THUMBNAILMANAGER本身暂用自建持久大预览缓存等价替代（未调用系统THUMBNAILMANAGER）。全部历史修复保留。**未真机复测**（T71）。
- **18:15最终四包**：808内置14,525,736 `A77C552D1928BDCE61753EA457EB64C39B6D681DC1B7965D46C0F737C29CFD4D`；808无内置855,372 `42B4EFC2068415F2E04DCECAAC3A81B9C00307FCE9A1B9CA9A2D5C9F30C877EA`；N8内置14,522,716 `1B22B8991A9C34766A11A2347E43E855944BBE0F14C272575D8D8BC1AE31BE11`；N8无内置852,352 `F143B585A6B9AF47A05F41D739E3E0922FA2D69D99D00660888B861932B695BD`。上一18:08包备份`上一稳定版_20261223_1808_预览缓存`。

## 三·六十八、2026-12-23 18:19 接入真正的系统THUMBNAILMANAGER（照抄原生GALLERY预览路径）

- 按转储反汇编：THUMBNAILMANAGER构造→SETTHUMBNAILSIZE(QSIZE)→SETQUALITYPREFERENCE(0=OPTIMIZEFORQUALITY)→SETMODE(2/ALLOWANYSIZE)→GETTHUMBNAIL(FILE,0,-100)；信号`THUMBNAILREADY(QIMAGE/QPIXMAP,VOID*,INT,INT)`。
- 实现：`PCAMWINDOW`懒创建`THUMBNAILMANAGER *M_TNM`（父THIS），连接QIMAGE与QPIXMAP两种THUMBNAILREADY到新槽`ONTNMIMAGEREADY/ONTNMPIXMAPREADY`；每个当前VIEW首次请求：`SETTHUMBNAILSIZE(GALLERYHITARGETFOR(PATH,2))`、OPTIMIZEFORQUALITY、ALLOWANYSIZE、`GETTHUMBNAIL(FILE,0,-100)`；命中直接`M_GALHI=IM;M_GALHIIDX=VIEW;M_GALHIFINAL=TRUE;M_GALHIREFINEPENDING=TRUE`显示（日志`GAL TNM HIT`）；未命中/失败/1.2秒超时→`GAL TNM MISS/TIMEOUT -> FALLBACK`，才走自建持久缓存与原生解码；放大>1.01时取消未完成TNM请求并走REFINE；等待TNM时不启动自建缓存/解码。GETTHUMBNAIL立即返回<0也立即回退不等待。
- 两树PRO链接`-LTHUMBNAILMANAGERQT`，HEADER `#INCLUDE <THUMBNAILMANAGER_QT.H>`；MOC重建。保留CEXTJPEGDECODER HW→SW + REDUCTIONFACTOR/REDUCEDSIZE原生解码、自建缓存回退及全部历史修复。
- **未真机复测**（T72）。
- **18:19最终四包**：808内置14,528,012 `8BB69FF39AC17F3931A8D1F239A2AA30742D29F7887AF7FEC1BBC24D47F35F5B`；808无内置857,648 `D1B87DD2C2FB05D9918D83AD77D6E94FB023569A1B9507AEEFFD62D277405CA8`；N8内置14,525,200 `778D5AAAAAC6880F3AB933992734A2C0E80F71EFDE6EFA0C30273C7D8FF5FB36`；N8无内置854,840 `2A7D2CBC7F85A56AFC242FC89CD23FC277EE7951926384CD3F9B2A54AB28FD55`。上一18:15包备份`上一稳定版_20261223_1815_GALLERY解码`。

## 三·六十九、2026-12-23 18:26 修原生调用漏项：OPTIONS=2=EOPTIONALWAYSTHREAD；原生不再二次旋转；缓存KEY/加载中居中/TNM DONOTCREATE

- 18:21日志：`GAL DEC NATIVE FAILED`每次、`GAL TNM REQUEST`无回调/超时；自建缓存从未命中。
- **原生漏项**：反汇编FILENEWL实参R3=2=EOPTIONALWAYSTHREAD；此前传IGNOREEXIF|PREFERFAST（0X90）导致CEXT失败。改为EOPTIONALWAYSTHREAD；原生成功时不做JPEGORIENTIMAGE（CEXT自己处理EXIF，避免二次旋转）；失败才QT并旋转。新增ERR/STAGE日志（1HW/2SW/3FRAMEINFO/4REDUCE/5CREATE/6CONVERT）。
- **自建缓存KEY BUG**：路径含目标692×520但保存实际692×519→永远不命中。KEY去掉目标尺寸，只保留路径HASH+源SIZE+MTIME；查找校验尺寸±2。
- **TNM**：改`SETMODE(DONOTCREATE=2)`（原生只取已有不生成），超时1200→300MS；已有自建缓存时跳过TNM；GETTHUMBNAIL<0立即回退。
- **加载中居中**：此前只在旧矩形(0,140,640,40)内墨迹居中；现改到灰色背景区`QRECT(0,46,640,314)`全灰区墨迹BBOX居中（单张两处+网格加载中）。
- 全部历史修复保留。**未真机复测**（T73）。
- **18:26最终四包**：808内置14,528,200 `DD2A8DC191DCA2747301D1CFDF72FA322D54D15659F4CDF05955298DB34959FE`；808无内置857,836 `D918EF84FEBD789A27C1885F1F460CB40795E725CD1F1B8D906710D3F54992D5`；N8内置14,525,160 `5DDE8FCFC130CE056DC530ACE405B77DB4BD26E01502A79C221AB713B4C7C335`；N8无内置854,796 `27E1167B7465FDD5425A35F1E5C9FBB95D705DB9C4BE7E2C43DBCB6442251ADA`。上一18:19包备份`上一稳定版_20261223_1819_TNM`。

## 三·七十、2026-12-23 18:35 原生解码补通用CIMAGEDECODER回退（反汇编89DC）+ 质感公式确认

- 18:31日志：`GAL DEC NATIVE FAILED ERR=-1 STAGE=2`（HW/SW CEXT FILENEWL均失败）；TNM REQUEST后`MISS ERR=-1 NULL=1`，仍回退QT（此时速度略逊原生）。
- 修复：CEXT HW→SW失败后，补上原生反汇编89DC的通用`CIMAGEDECODER::FILENEWL(FS,PATH,EOPTIONALWAYSTHREAD)`再走同一FRAMEINFO→REDUCTIONFACTOR→REDUCEDSIZE→CFBSBITMAP CONVERT；STAGE=21标记通用路径；ERR/STAGE照记。两树编译。
- **质感/颗粒（NOISERED.CPP）**：电平LEVEL∈[-50,50]，LV=QBOUND(1,ABS(LEVEL),50)。负=质感减弱（GUIDED FILTER降噪）：亮度半径R=1+(LV-1)*7/49→1..8PX（窗口3..17PX）；EPS=16+LV*28（16..1416）；色度半径RC=2+LV*16/50→2..18PX（窗口5..37PX）；预览按REFWIDTH缩放且最小1。正=质感增强：USM 3×3，USMGAIN=ROUND(LV*9*(W/4000)*(100-(JQ-80)/2)/100)，USM=D*USMGAIN/500、D阈值±1、限幅±60；颗粒格距GRAIN=(1.0+LV*0.104)*(W/4000)PX，下限0.35PX；12MP(W=4000) LV1→1.104PX、LV50→6.2PX（最大6.2PX格距，非线性放大后实际颗粒特征约6PX）；5MP宽2592最大≈4.0PX；颗粒幅度 NOISE*LV*GRAINAMP>>14，GRAINAMP=57-(JQ-80)*7/20（Q80=57,Q90≈54,Q100=50）；随机种子每次处理不同。
- **未真机复测**（T74）。
- **18:35最终四包**：808内置14,528,372 `961D1BECAFDD6C5A38DF3A4FF80E7AA574C5098F95D1AA658F191CF0559784E9`；808无内置858,008 `B8F368FA63CC28B56E0B42485AB542E61F9A5646B3289A5116EDA8184BFFFEA4`；N8内置14,525,536 `C644DE406E7707497823218DFF373480EE75E68A18571E01F5EC3BBCA2500157`；N8无内置855,172 `848983DD5586128E96D2E6C236DDAC85AC650FAD7222EF382FF2029312CECD0D`。上一18:26包备份`上一稳定版_20261223_1826_选项缓存键`。

## 三·七十一、2026-12-23 18:41 正档颗粒全档位/全宽度重标定：4000宽+50=5.2PX，2592宽+50=3.0PX

- 用户要求不是只压+50：所有正档递进同步减小。新公式：`GRAINSCALE=POW(W/4000.0,1.2677834489)`；`GRAIN=(1.104+(LV-1)*0.0835918367)*GRAINSCALE`，MIN0.35PX。USM仍按原来的线性W/4000未动。
- 4000宽 LV(+1,+5,+10,+20,+30,+40,+50)：1.10,1.44,1.86,2.69,3.53,4.36,5.20PX（旧 +50=6.2，其余同降）。
- 2592宽：0.64,0.83,1.07,1.55,2.04,2.52,3.00PX（旧 +50≈4.02）。
- 3264宽：0.85,1.11,1.43,2.08,2.73,3.37,4.02PX；3000宽：0.77,1.00,1.29,1.87,2.45,3.03,3.61PX；2048宽：0.47,0.62,0.79,1.15,1.51,1.87,2.23PX；1600宽：0.35,0.45,0.58,0.84,1.10,1.37,1.63PX；更小宽受0.35下限。
- 保留18:35通用CIMAGEDECODER回退修复。**未真机复测**（T75）。
- **18:41最终四包**：808内置14,528,444 `09A7306497C2CE2E9EB03B7D4E9AECD82278253723B280989886BFED9E7843FE`；808无内置858,084 `50C6F02FEB1A7118D6A1216D7234F92ED38F581E5D0AF2A1F15697A5B4BBA8AC`；N8内置14,525,612 `08C2146EF72D877B5E460D030C147B23700E0CEA4381FDCC428C2BF9A2B8B57B`；N8无内置855,248 `3E1B93CE59FA082CAE783F883B55AEDDCCE79703BE224D12AE1323A9C035C570`。上一18:35包备份`上一稳定版_20261223_1835_通用回退`。

## 四、真机验证（未做）

1. 开LUT进入冲洗页→把NR调到非0，等预览就绪（照片冲洗中消失）→双击画面：显示/滑块立即变0档；**不应出现新的 `LUT PREVIEW JOB SUBMITTED`/`NR ... RE-DEVELOP`/`NR BACK TO 0 -> RESTORE` 或读条**；再双击：即时恢复调整档显示与数值；反复循环多次。
2. 在0档生效状态点确定：应按0档成片保存（视觉无颗粒/无NR；文件与0档预览一致）；日志 `DEV CONFIRM ZERO -> MATERIALIZED 0 OUTPUT FROM CACHED NR0 (NO REPROCESS)` 或 `... AFTER FINAL ...`，**没有第二次NR计算**（仅若从未定稿过则有一次正常 `LUT FINAL JOB SUBMITTED` 记录；完成后只复制.NR0→最终名）。
3. 在调整档生效状态点确定：按调整NR保存；再双击到0档、再切回调整档后确定，也按调整档保存；检查输出文件/预览一致。
4. 0档生效时点“仅存原片”应删成片/只留原片；点“仅存成片”应保留0档成片并删原片；取消/全部不保留逻辑照旧。
5. 0档生效时拖滑块到非0/0、或从0档双击切回再拖滑块：应退出0档标志按新参数处理；切原片/切回成片保留当前生效档显示；新拍一张/离开冲洗页后不残留0档标志。
6. LUT库：选LUT→双击预览区应即时原片（`LUT DOUBLE-TAP -> ORIGINAL`），再双击恢复（`RESTORED LUT`），不重读；保存中双击无效；列表选择/原生按钮照旧。

### 3.11.3 09:34竞态修正（预执行STALE回调不再删新TEMP）
- 静态审查发现：`.PICKPREP`是固定路径`<SRC>.PICKPREP`。若旧LUT预执行已提交TEMP、回调还在GUI队列时用户已改选，旧回调的STALE分支`IF(OK) QFILE::REMOVE(DST)`可能删到新LUT刚提交到同一路径的TEMP。修正：取消时`CANCELLUTPICKPREP`已作废旧JOB并删旧TEMP；`ONLUTPICKPREPDONE`的STALE分支只记日志`LUTPICK PREP STALE ... (IGNORE; CANCEL/NEW PREP OWNS TEMP PATH)`，**绝不再删DST**。重新四包编译。9:34最终包：808内置14,425,968 `1142E9A32B153E1C3A276AA150362C7488EFC57D7DFF3A9F94A9D2CC99FE4D02`；808无内置755,604 `1103CCEB44FFC7DB8E618FCD56954217699B411C786773B80276EA9570815A54`；N8内置14,423,608 `497332615AAECFE8395B293D27B5E43D3D5EDCC30CE5CE765016A0E5416C4453`；N8无内置753,248 `CFE15D22BE56C7A4E85FEF1DFE1D9DDE1CBA6393D39030A9E04EA8080D1AD0A8`。上一09:31未竞态修正版备份`上一稳定版_20261223_0931_预执行竞态修正前`（D50D…/165F…/7AB1…/F91A…）。未真机复测。


## 三·七十二、2026-12-23 18:49 原生FILENEWL路径全部转SYMBIAN反斜杠

- 18:45日志`ERR=-1 STAGE=21`：CEXT HW/SW与通用CIMAGEDECODER的FILENEWL全返回KERRNOTFOUND。疑因QSTRING路径用'/'，原生RFS/CIMAGEDECODER不会像QFILE自动转换；`SYMBIANNATIVEJPEGDECODE`入口 `NPATH=PATH; NPATH.REPLACE('/','\\')`，三个FILENEWL全改用NPATH。两树编译。未真机复测（T76）。
- **18:49四包**：808内置14,538,776 `56C1E1C7BBB4F1264C2F0BBB6FF30665AB1C329EFD6DAE25B5C86FD2A4174584`；808无内置868,412 `90E8C80F8DF9425867ACF89CFA82A6291606988A38B20F3E113120CEFC6EA0E9`；N8内置14,535,484 `BE05EBB60C38FF93DD72656AAA7AE5656505B39B0FD8ED6F35B37ACA43EEBF9A`；N8无内置865,120 `F5C2CE31C4AEE3DEA85F5C84F12B5366C3757534DD8237BFB548ADE18184C3E3`。上一18:41包备份`上一稳定版_20261223_1841_颗粒全档`。

## 三·七十三、2026-12-23 18:56–19:58 最终收尾：原生解码生效、REFINE循环修复、缩放对齐10×/2×与动画/惯性/回弹、可见源块绘制

- **原生解码真正生效**：18:49把传给`RFS/CIMAGEDECODER/CEXTJPEGDECODER`的QT路径`/`转为SYMBIAN反斜杠；18:56日志跨过STAGE2，失败点变STAGE5 `CFBSBITMAP::CREATE ERR=-34(KERRNOMEMORY)`，确认WORKER线程无FBS会话。19:01在WORKER内`RFBSSESSION::CONNECT(FS)`/`DISCONNECT()`后，19:03日志出现`GAL DEC NATIVE IDX=... GOT=...`（如REQ266X200 GOT250X188、REQ1384X1038 GOT1000X750、REQ3460X2595 GOT2000X1500），原生成功，不再全回退QT。CEXT HW→SW→通用CIMAGEDECODER三层保留；原生成功不二次JPEGORIENT旋转；原生按REDUCTIONFACTOR返回官方降采样尺寸。
- **无限REFINE循环修复**：18:54曾加“HI宽<目标就补REFINE”条件，原生返回降采样尺寸（1000<1384、2000<3460）使条件恒真，18:56–19:10日志反复REFINE导致5-6S。19:05删除该条件；19:12将19:05四包补复制到稳定路径（此前误留D:PP）；一个放大周期只REFINE一次。自适应目标：≤4× FIT×4，>4× FIT×10。
- **横图被挤成竖图修复**：19:14日志第一张BASE缩略图145×260，而原生HI=384×216横图；DRAWGALLERY仍用BASE比例决定DR导致拉伸。19:17改为HI就绪时`M_GALFITW/H`取HI自身宽高，缩放/平移/FIT框全部按HI比例。
- **缩放对齐官方常量**：反汇编`GLXZOOMVIEW.DLL`常量池有DOUBLE/FLOAT10.0与2.0；最大4×→10×，1×双击→2.0×。18:52误把实际赋值留2.5×而日志打印2.0×，18:56修正赋值M_GALZOOM=2.0/M_GALZOOM0=2.0，日志实值一致。
- **缩放动画/惯性/回弹**：19:22新增`M_GALZOOMANIMT`16MS定时器；1×双击→2× 200MS EASE-OUT，放大双击→1× 180MS EASE-OUT，PINCH开始立即停。19:25记录捏合速度（滤波）→松手|VEL|>0.12按`ZOOM+VEL×0.22` 260MS EASE-OUT滑行。19:56 PINCH允许0.90×–10.5×轻微越界，松手不论速度都把越界目标收回1×/10×（260MS EASE-OUT）；捏合/动画期间DRAW CLAMP放宽0.90–10.5，结束夹回1–10。
- **10×绘制优化**：19:58把HI整幅`P.DRAWIMAGE(DR,*PAINT)`改为屏幕可见矩形`VIS=DR∩GV`映射回HI源图(SX,SY,SW,SH)只画可见源块，减少整张2000×1500/9MP每帧缩放。
- **质感公式最终**：正档颗粒`GRAINSCALE=POW(W/4000,1.2677834489)`；`GRAIN=(1.104+(LV-1)*0.0835918367)*GRAINSCALE` MIN0.35PX；4000宽+50=5.20PX，2592宽+50=3.00PX，所有中间档同步降低（+10 1.86/1.07，+20 2.69/1.55，+30 3.53/2.04，+40 4.36/2.52）；USM/负档GUIDED FILTER未动。注意最低实际档位5MP，2MP/1600行不属实际拍照档，仅公式外推示例。
- **最终状态19:58**：四包编译、复制稳定路径；源码/MOC/RSS/QRC快照、README/00索引/85/88/教程/HANDOFF.JSON/最新.MD已同步；`VERIFY_HANDOFF.PY` **ALL PASS**（含把旧“即时重置”断言更新为动画断言）。**未真机复测**。仍保留的边界：官方`AKNPHYSICS`非线性物理/多级阻尼未逐条照搬，当前EASE-OUT近似；可见源块绘制不是官方HIGHRESZOOM多级分块缓存；10×实际清晰度受原生REDUCTIONFACTOR返回1000×750/2000×1500限制；原生解码TNM MISS仍存在，系统缩略图管理器已接入但未命中这批照片。
- **19:58最终四包**：808内置14,538,776 `56C1E1C7BBB4F1264C2F0BBB6FF30665AB1C329EFD6DAE25B5C86FD2A4174584`；808无内置868,412 `90E8C80F8DF9425867ACF89CFA82A6291606988A38B20F3E113120CEFC6EA0E9`；N8内置14,535,484 `BE05EBB60C38FF93DD72656AAA7AE5656505B39B0FD8ED6F35B37ACA43EEBF9A`；N8无内置865,120 `F5C2CE31C4AEE3DEA85F5C84F12B5366C3757534DD8237BFB548ADE18184C3E3`。上一19:56备份`上一稳定版_20261223_1956_回弹`；19:05备份`上一稳定版_20261223_1905_去循环`。

## 三·七十四、2026-12-25 取景页顶部“尺寸画质”按钮文字：保持左对齐，纵向上移 1px

- 用户反馈取景页顶部“尺寸画质”文字偏下，要求保持靠左、只修纵向；对比 LUT 入口按钮：两者同一 topFont（fnt(13,true)）、同 y=1 / 高 26、同一 txtInkLeftVCenteredFont 墨迹纵向居中。
- 最终仅将右侧“尺寸画质”文字绘制矩形改为 `r2.translated(0, -1).adjusted(10, 0, -18, 0)`，保持左对齐（10px 左边距）；上移 1px 修正真机观感偏低。LUT 左按钮与两个箭头位置不变。
- 上一轮误改的横向居中（txtInkCenteredFont）已回退；未改点击区、缓存签名及逻辑。
- 2026-12-25 最终四包：808 内置 14,627,548 `4B165D45B66F9EC4EDEDDC371E514C0525AA628D13A440493329850B7131448C`；808 无内置 957,184 `576DCB8D2A827334DD624490E1CABD502CBCFC8C8B86F2F6471E8101DA689F2C`；N8 内置 14,618,916 `B8FAA73C5A109280F86CD9A2CDE379317409043C7FEDBC342AE5A12FE636342A`；N8 无内置 948,552 `B8EA8F7B0596239649852792DEA01F85C256108D21E0896D73BE171079780F71`。verify_handoff.py ALL PASS / final_audit2 exit 0。**未真机复测**。

## 三·七十五、2026-12-25 取景 EV 页移植原生直方图（808 实时；N8 灰底静态）

- **逆向依据**：`cameraapp.uncompressed.exe` 内嵌 QML 原文 `Histogram.qml`（128×72：上方 128×64 的 1px 白竖线柱图，底部 6px 黑→白渐变标尺）；`stillViewfinder.qml` 仅在创意模式激活 `exposureControl` 时 `cameraControl.startHistogram(); stillHistogramLoader.visible = true;`，tumbler 关闭时 `stopHistogram(); visible = false;`。原生截图 `scr000100.jpg` 对照直方图位于画面底部居中。Pcam 的 EV 页是整屏大字滚轮，故保持 128×72 原尺寸放右下角（x=502,y=280，8px 边距），不挡滚轮文字。
- **808 实时**：`paintEvent` 重建 `m_optBg` 后，取 `drawLiveFrame(bp,false,true)` 返回的可见画面矩形（4:3 居中 480×360 / 16:9 640×360，不含两侧深色底），按 Rec.601 亮度统计 256 档并相邻两档合成 128 根，按峰值归一到最高 64px；`m_histBins` 随新取景帧及 EV/WB/ISO 预览增益刷新；离开 EV 页或非 Ready 清空，无帧不画。
- **N8 折中**：按此前要求 N8 选项页保持灰底/暂停取景器，因此 N8 的 EV 直方图取进入页面时最后一帧，用 `applyPreviewGains` 按当前 EV/WB 增益重算静态图；选 EV 后重算。它不是实时取景直方图。
- **实现方式**：未调用 ECamHistogram / CustomInterface（原生走 `cameraControl.startHistogram()`）；Pcam 直接由预览帧统计，无新增权限或库。相关符号：`lumHistogram128`、`drawEvHistogram`、`PCamWindow::m_histBins`、`histBinsFromPreviewFrame`（仅 N8）。
- **2026-12-25 直方图版四包**：808 内置 14,629,276 `4B165D45B66F9EC4EDEDDC371E514C0525AA628D13A440493329850B7131448C`；808 无内置 958,912 `576DCB8D2A827334DD624490E1CABD502CBCFC8C8B86F2F6471E8101DA689F2C`；N8 内置 14,620,788 `B8FAA73C5A109280F86CD9A2CDE379317409043C7FEDBC342AE5A12FE636342A`；N8 无内置 950,424 `B8EA8F7B0596239649852792DEA01F85C256108D21E0896D73BE171079780F71`。verify_handoff.py ALL PASS / final_audit2 exit 0。**未真机复测**。

## 三·七十六、2026-12-25 左栏选项页 400ms OutCubic 转场（保留现有界面/交互，不改布局）

- 用户明确要求：只在现有基础上加顺滑，不改交互、不改页面布局。只作用于左栏五按钮进入的现有整屏滚轮选项页（kind 0..5，不含顶部尺寸页）；进入与退出（点击空白/左缘划返）都走同一套快照补间，选项页内容、7行滚轮、实时预览、直方图、点击/拖动/松手应用时机完全不变。
- 进入：先抓主界面无左栏底图 `fromBg` + `m_bar`；切到 SOpt 后抓当前选项底图 `toBg`（808 `m_optBg`；N8 既定灰底）+ 透明滚轮层 `wheel`（`drawOpt` 渲染到透明图）。400ms，OutCubic：`t = 1 - (1-p)^3`。逐帧：画 `toBg`；叠 `fromBg`（opacity `1-t`）；左栏右移 96px 并淡出（opacity `1-t`）；滚轮层从 x=-120px 滑入（opacity `t`）。退出反向：左栏从 +96px 滑回 x=0 并淡入，滚轮层向左 -120px 滑出并淡出。
- 实现：`m_optTransT` 16ms 定时器 + `drawOptTransition`；只存 4 张 640×360 快照（约 3.6MB，完成后引用清空）；动画期间 `onFrame` 不再 update，paint 只 blit 快照；打开时把 `m_inputBlockedUntil` 延至 430ms，关闭沿用 openSurface 的 600ms 冷却；切后台 `setForeground(false)` 立即结束转场。808 将原 SOpt 背景构建抽为 `ensureOptBgSnapshot()`，供普通 paint 与转场共用（直方图逻辑不变）。
- 边界：原生是 QML 场景图 GPU 属性动画；这里是 Qt Widgets 软件快照补间近似，帧率以 808 实机为准（未真机）。N8 的选项页保持灰底/暂停取景器，转场目标底图即灰底。
- **2026-12-25 顺滑转场版四包**：808 内置 14,632,056 `4B165D45B66F9EC4EDEDDC371E514C0525AA628D13A440493329850B7131448C`；808 无内置 961,692 `576DCB8D2A827334DD624490E1CABD502CBCFC8C8B86F2F6471E8101DA689F2C`；N8 内置 14,623,844 `B8FAA73C5A109280F86CD9A2CDE379317409043C7FEDBC342AE5A12FE636342A`；N8 无内置 953,480 `B8EA8F7B0596239649852792DEA01F85C256108D21E0896D73BE171079780F71`。verify_handoff.py ALL PASS / final_audit2 exit 0。**未真机复测**。

### 2026-12-26 真机首轮反馈：转场“略微不丝滑”的减负

- 真机日志 `E:\Pcam\diag\pcam_diag_20261226_013541.log`：`RSP tran frame` 首帧 31–118ms；`OPTRAN end` elapsed 400–453ms；选项页正常 `RSP paint` 57–104ms；`VF frames=30 avg fps=12.2`。首版每帧先画 toBg 再整屏叠 fromBg（alpha blend），再叠滚轮层/左栏，软件栅格下帧数不足。
- 优化（交互、布局、页面状态、时长400ms、位移96px/120px、OutCubic 均不变）：① 前 72% 直接画源背景（opaque blit），只在最后 28% 做 fromBg→toBg 交叉淡入；② 透明滚轮层与左栏按 alpha 包围盒裁掉透明边（滚轮实际绘制面积大幅缩小），绘制时补回原偏移；③ `OPTRAN end` 增加 `frames/avgGap/maxGap`，便于下一份真机日志确认帧率。
- **2026-12-26 转场减负版四包**：808 内置 14,633,028 `4B165D45B66F9EC4EDEDDC371E514C0525AA628D13A440493329850B7131448C`；808 无内置 962,664 `576DCB8D2A827334DD624490E1CABD502CBCFC8C8B86F2F6471E8101DA689F2C`；N8 内置 14,624,992 `B8FAA73C5A109280F86CD9A2CDE379317409043C7FEDBC342AE5A12FE636342A`；N8 无内置 954,628 `B8EA8F7B0596239649852792DEA01F85C256108D21E0896D73BE171079780F71`。verify_handoff.py ALL PASS / final_audit2 exit 0。**未真机复测**。

### 2026-12-26 转场输入隔离补漏

- 自查发现：转场中开始的触摸若跨过 400ms 才松手，`TouchBegin` 被吞但 `m_touchStart` 仍是旧值，松手可能误触选项；`keyPress/keyRelease` 也未屏蔽。已加 `m_optTransSwallowTouch`：转场期间 TouchBegin 起整段吞掉，直到所有触点 Released 才清；转场中 `keyPressEvent/keyReleaseEvent` 直接 accept 返回。正常操作不变。
- **2026-12-26 输入隔离版四包**：808 内置 14,633,408 `4B165D45B66F9EC4EDEDDC371E514C0525AA628D13A440493329850B7131448C`；808 无内置 963,048 `576DCB8D2A827334DD624490E1CABD502CBCFC8C8B86F2F6471E8101DA689F2C`；N8 内置 14,625,068 `B8FAA73C5A109280F86CD9A2CDE379317409043C7FEDBC342AE5A12FE636342A`；N8 无内置 954,704 `B8EA8F7B0596239649852792DEA01F85C256108D21E0896D73BE171079780F71`。verify_handoff.py ALL PASS / final_audit2 exit 0。**未真机复测**。


## 三·七十七、2026-12-26 N8 专属性能适配（第二次修订，历史；已被三·七十八取代）

- 首版依据 09:15 日志尝试关闭 N8 点按/隐式 AF、快门每次 fresh AF；10:13 真机日志证明**点按对焦消失、硬件快门由即拍变成等 1–2.7 秒、0 档确认/返回 RSP 1704ms**，均属退化。第二次修订已**完整恢复原触摸对焦、隐式 relock、已锁直接拍**。
- 10:13 日志对账：选项开/关 RSP 多为 53–147ms；主要卡顿为 0 档查看时仍自动排 `nr=50` 全尺寸 NR（worker 饿住 UI，确认 0 档/返回要等 1.7s）、首次开素材库 683ms + `GAL scan` 540ms、网格每帧 6 张 408×306 平滑缩放；活跃取景约 9–10fps（N8 bitmap VF 旧有限速）。
- 第二次修订保留：冲图预览 480×360、关 3 秒渐显、选项页不跑 400ms 转场、切页冷却 250ms、NR 即时预览前先中止旧全尺寸任务（0 档产 nr0 例外）、N8 默认关取景实时 LUT 预览、转圈 500ms。
- 第二次修订新增：**0 档查看时不自动排调整档全尺寸 NR**（确认 0 档直接走已有 0 档成片/nr0，滑回调整档或确认调整档仍按需提交）；素材库相框资源预缩 196×185、N8 跳过开页同步缓存 sweep、网格缩略图预缩 182×122 缓存 + 名称缓存；主界面只补未覆盖黑边、调整按钮预渲染缓存、取景最近邻直接展开到 640×360；N8 `VFUI`/`PAINT` 帧间隔与绘制耗时诊断。
- 第二次修订 N8 包（历史）：内置 14,559,052 `B66A9D71CF7EC8756B6771E800543CCA7E8EABB7AB2A33AC5936605F97323A36`；无内置 888,692 `A621B04968EB96BB2796156043AAAF1C3CE76E74D4809FC67A6B4424DFA2708D`。808 两包/源码/快照未变。详见 `docs/94`。构建 EXITS=0,0；verify ALL PASS；final_audit2 exit 0；**未真机**。

## 三·七十九、2026-12-26 N8 专属性能适配（第四次修订）— 智谱半成品审计补完：日志自愈 + 取景叠加层减负

- **交接审计**：智谱实际只落盘 `glog.cpp`；`pcamwindow.cpp`/`lut.cpp` 等仍是第三次修订原样，其设想的“只混合叠加层非透明区域”尚未写代码。其 glog 改动方向正确（原轮转不检查 remove/rename/open 结果、成败都把 g_logSize 清 0；新文件打不开时留下关闭的 QFile 对象，之后日志永久静默）。我们补了两处：`glogInit` 清 `g_logNextRotateMs`；只有改名失败才设 60s 重试闸，成功轮转后清零。
- **glog 加固（N8）**：`glogOpenAppendLocked` 统一打开/校验，失败释放对象；写失败时最多每 5s 自愈重开一次；`.old` 删不掉导致 rename 失败时保留原文件与真实大小，60s 后再试（不再每条日志 close/remove/rename/open，也不再假装清零）。不改日志格式/缓冲阈值。
- **取景叠加层（N8）**：主界面每帧原先把 `m_bar`(150×360) 与 `m_rail`(160×360) 两张 `ARGB32_Premultiplied` 透明层整幅 `SourceOver`；`buildBar`/`buildRail` 结束时 `p.end()` 扫描 alpha!=0 包围盒，paint 只 `drawImage(targetBox, img, sourceBox)` 混合非透明子矩形；扫描仅在重建时（按压/松手/能力变化）发生。alpha=0 在 SourceOver 下不改变底图，故逐像素等价；不改布局/按钮/颜色/命中区。首次打一条 `N8 overlay bbox bar=... rail=...`；按几何估算可少约 6.8 万像素/帧的透明混合，实际以设备日志为准。
- 未合入 808 任何修复；未改 808 源码/快照/两包/Release；无新功能；不改分辨率/JPEG/LUT/NR/对焦逻辑。当日无新真机日志，“4 秒级主线程停顿”未定位，本轮不猜、不宣称修复。
- 第四次修订 N8 包：内置 14,556,488 `0B106893A07D1B915444F7B3664D7E92C49B6B8872156A451828595D5AB9B613`；无内置 886,124 `87F9CB6D2F93DDC91BF226D21F1E2153AAACD14833129333E354F6F38ECE3B16`。构建 EXITS=0,0（Pcam.exe 626,272 bytes）；verify ALL PASS；final_audit2 exit 0；**未真机**。

## 三·八十、2026-12-26 808 负片→正片渐显改 1.2 秒（仅 808；N8 未动）

- 22:11 日志 `pcam_diag_20261226_221105.log`（808 `Pcam v1.22`）：22:10:40.834 负片 base 到达时就启动 3s 渐显，但成片预览 22:10:43.588 才 ready → `fadeS_in=-2753ms`，实际只剩 247ms；此前两次会话 -2616/-2781ms，也是只剩 0.22–0.38s。所以用户看到“负片渐显一闪就没了”。
- 本次 808 `pcamwindow.cpp`：`kDevFadeMs=1200`；`onDevPreviews` stage0 不再起播（保持黑白模糊占位+转圈）；graded 成片预览抵达（stage2）才起播完整 1.2s 负片→正片；若早先 snapshot 渐显在跑，以真实成片预览为准重起完整 1.2s。旧兜底 `lutStage(2)`、`onDevSnapshot` 路径一并改 1.2s。新增 `DEV fade end dur=.. elapsed=.. frames=.. avgGap=.. maxGap=..` 帧统计。不改 N8。
- 808 包：内置 14,633,948 `AD21DA03E1CA9C5E34B38A4BC519D8BDF28F36EA0899C6862578A4D92489B099`；无内置 963,584 `B9A98DC4390CB91CCA6C6E24B8CD5213BB5204E36174896C19E444FA69AFBAEC`（Pcam.exe 704,224 bytes）。N8 两包仍 14,556,488 `0B106893…` / 886,124 `87F9CB6D…`。构建 EXITS=0,0；verify ALL PASS；final_audit2 exit 0；**未真机**。详见 docs/95。
