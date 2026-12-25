# AF 逆向资料备份（2026-12-19）

## 来源
- 808 修改版固件目录 D:\诺基亚808\808相机优化解锁补丁camera808_jpegquality_v2_0550\quality\sys\bin\ 的 cameraapp.exe、cxengine.dll。
- 固件DIY D:\诺基亚808\固件DIY 无 E32 解压/ARM 反汇编器；只作固件/ROFS 工具。

## 文件
- originals\cameraapp.compressed.exe  / cameraapp.from_mod_folder.exe — 447,631 B 原压缩 E32
- originals\cxengine.compressed.dll — 83,584 B 原压缩 E32
- decompressed\cameraapp.uncompressed.exe — 733,572 B，SHA256 f7f20a5b55159e7a8a7e786df44e5bca17cb9ff143e77b15f63b36bc392a6f3f
  （前 0x9c 是原 header，body 解压；header 压缩 UID 未改，不是可直接运行的镜像）
- decompressed\cxengine.uncompressed.dll — 153,660 B，SHA256 459eaa9b23da752b42860bcdaaeca4160f1046d3f6f8e2bc44f9617dd1e80f51
- tools\e32_inflate_fixed.py — 已验证的 E32 解压脚本（Symbian 自定义 Huffman-Deflate；不是 zlib）
- ref_src\elf2e32-master — 参考源码（inflate.cpp/huffman.cpp）

## E32 解压关键
- cameraapp iCodeOffset=0x9c; 压缩类型 0x101F7AFC. 0x9c后是 Symbian Huffman-Deflate：先 329 个 Huffman 码长(285 litlen+44 dist)，再 bitstream。
- InternalizeL 终止必须 while len(lengths)+rl < 329（把 pending RLE-0 rl 算进去）；错版本多读4个meta code、流错位10bit。正确：bit pos 524，EOS 3579798/3579800；body 733416=0xB30E8 与 header iUncompressedSize 相符。
- 运行: python e32_inflate_fixed.py input output

## 反汇编线索（capstone，ARMv5 little endian，code VA 0x8000=file0x9c）
- 官方 cameraapp 是 Qt/QML app，使用 Nokia 私有 Cxe（Camera X）引擎，不是直接用我们的 ECam 接口。
- cameraapp Qt meta strings + QML: CxqStillCaptureControl: startAutofocus(), cancelFocus(bool), setFocusLocked(bool), setFocusROI(int,int), resetFocusROI(), resetROI; focusLocked/focusROIActive/autofocusEnabled; focus states StillFocusing/StillFocusReady; CxqVideoCaptureControl: doTouchFocus(int,int), toggleContinuousFocus(), touchFocusReady/Successful.
- cxengine.dll 是实际 Cxe 库，imports ecam* (ecamadvsettings, ecamroi, ecam, ...)，说明它底层仍 ECam但编排不同。
- SDK cxengine.dso 只有 createEngine (wrong ordinal 1 on 808!). Cxe 的其它方法是 ordinal 导出，无公开头。
  - cxe-api-reverse 找出：ordinal 166 VA 0x8c8a 懒建 engine 单例；engine[0]=vptr,[8]=private；ordinal147 VA0x8cf6 返回 FocusControl = private+0x20；FocusControl ctor 0xc37c, vptr 0x27da4, private=[obj+8]。
  - cameraapp 0x10ee6: ldr r1,[r4,#0x44]; ldr r0,[r4,#0x14]; movs r3,r5(&this+0x24); movs r2,r6; blx 0x885c(ord55) → FocusControl startAutofocus(mode,1,&ROI{this+0x24..});
  - ord55 VA0xc3ce: ldr r0,[r0,#8]; bl 0x16c50，0x16c50 写 private：mode(+0x24)、bool(+0x28)、ROI两int(+0x2c/+0x30)。setFocusROI 0x10f78 只存本地 [0x24]/[0x28]，setFocusLocked 0x10f68只存 bool，startAutofocus 才下发。
  - 仍需继续：沿 0x16c50 看 Cxe 到底调哪些 ECam API、如何判成功。note cxe_ecam_calls.txt / cxe_focus_private_annot.txt / cxe_camiface_annot.txt 为 agent 的后续反汇编注释（若存在）。

## 恢复提示
- DSH 工作区的 pcam 源码/构建/wrapper 备份仍在 D:\Pcam_v1.22_final；官方逆向文件不要放进 SIS。
- 未发新包。
