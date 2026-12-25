# 把 P cam 上传到 GitHub（零基础教程）

> **最终版（v1.22 r120 定稿）**

本教程对应 2026-12-17 的最终整理目录 `D:\Pcam_v1.22_final\`。P cam 已经是一个独立软件，**不要在原 ΔCam 仓库开分支**，直接新建一个属于你自己的仓库。

## 上传前先看这三点

1. **只上传 `D:\Pcam_v1.22_final\` 里的内容**：`Pcam_v1.22.sis`、`docs\`、`scripts\`、`src\`。不要上传 `D:\app\` 里的其它试包，也不要上传 `D:\Pcam_v1.2_beta\` 里的中间产物（`.o`、`.mif`、`rollback\`、备份 SIS 等）。
2. **最终目录是干净快照**：源码不包含 `.o`、`Pcam.mif`、`Makefile`、`qrc_pcam.cpp`、`unsigned.sis`、`app_zh.pkg` 等构建产物；也不包含 `pcam.cer` / `pcam.key` 签名证书和私钥。**不要把证书私钥上传到公开仓库。**
3. **文件数**：完整目录共 10 份文档 + 1 个构建脚本 + 101 个源码/资源文件 + 1 个 SIS = **113 个文件，约 20 MB**。最大的是两个字体文件，各约 9.3 MiB（小于网页单个文件 25 MiB 的上限）。GitHub 网页一次最多上传约 100 个文件，所以下面「网页上传」拆成三轮；嫌麻烦就直接用方法二 GitHub Desktop。

`scripts\build_all.py` 顶部还留着开发机的路径（包括 `C:\Users\ASUS\...` 与旧工作区 `pcam-beta` 的路径）。它在仓库里是原样存档、供对照；要重新构建需要改成你自己的路径。若介意路径里的用户名，可在上传前把这几行改成 `YOUR_SDK_DIR` 之类的占位符。

---

## 准备：注册 GitHub（只做一次）

1. 打开 https://github.com，点右上角 **Sign up**，用邮箱注册，设置用户名和密码。
2. 打开邮箱，点 GitHub 验证邮件里的按钮，激活账号。
3. 登录后，点右上角 **+** → **New repository**。
   - **Repository name**：填 `Pcam`（如果被占用，可填 `Pcam-808`）
   - **Description**：可填 `P cam — Nokia 808 PureView pure camera (Symbian Belle, Qt 4.7.4)`
   - 选 **Public**（公开）还是 **Private**（私有）由你决定
   - 下面的 **Add a README file / Add .gitignore / Choose a license** 全部不勾，保持空仓库，方便直接上传
4. 点绿色 **Create repository**，进入空仓库页面。

---

## 方法一：网页直接上传（不装软件，分三轮）

### 第 1 轮：文档、脚本与安装包

1. 在新仓库页面，点蓝色文字 **uploading an existing file**。
2. 打开资源管理器进入 `D:\Pcam_v1.22_final`，选中并拖入浏览器上传框：
   - `docs` 文件夹（10 份最终文档）
   - `scripts` 文件夹（里面是 `build_all.py`）
   - `Pcam_v1.22.sis`
3. 等进度条走完。下方 **Commit changes** 的说明填：`P cam v1.22 r120：文档、脚本与安装包`。
4. 点绿色 **Commit changes**。此时仓库根目录应有 `docs/`、`scripts/`、`Pcam_v1.22.sis`。

### 第 2 轮：`src/assets`（9 个文件）

`src` 有 101 个文件，不能整个拖进网页。把文件夹「分两轮、保持 `src/...` 层级」上传，做法是先在电脑上准备一个只含 `src` 的临时目录：

1. 新建 `D:\Pcam_upload_assets\src`，把 `D:\Pcam_v1.22_final\src\assets` 整个复制进去，得到 `D:\Pcam_upload_assets\src\assets\...`。
2. 回到仓库页面，点 **Add file** → **Upload files**。
3. 从 `D:\Pcam_upload_assets` 里把 **`src` 文件夹**（不是里面的 `assets`）拖进上传框。这样网页得到的就是 `src/assets/...` 的层级。
4. 下方说明填 `P cam v1.22 r120：图标源稿与备份`，点 **Commit changes**。

### 第 3 轮：`src/app`（92 个文件）

1. 新建 `D:\Pcam_upload_app\src`，把 `D:\Pcam_v1.22_final\src\app` 整个复制进去，得到 `D:\Pcam_upload_app\src\app\...`。
2. 仓库页面点 **Add file** → **Upload files**，从 `D:\Pcam_upload_app` 里把 **`src` 文件夹**拖进上传框。
3. 说明填 `P cam v1.22 r120：应用源码与资源`，点 **Commit changes**。

GitHub 会把新文件合并进已有的 `src/`，不会删掉上一轮的 `src/assets/`。三轮后仓库根目录应有且只有：`docs/`、`scripts/`、`src/`、`Pcam_v1.22.sis`。

**以后想更新**：打开仓库 → **Add file** → **Upload files** → 把改过的文件或文件夹按相同路径拖进去 → 写说明 → Commit。只改某一份 Markdown 时，可以直接点开文件 → 右上角铅笔 → 编辑 → Commit changes。

---

## 方法二：用 GitHub Desktop（推荐，适合传整个目录和以后频繁更新）

1. 下载安装 GitHub Desktop：https://desktop.github.com ，安装后用刚才的 GitHub 账号登录。
2. 菜单 **File → New repository**：
   - **Name** 填 `Pcam`
   - **Local path** 选一个空目录，例如 `D:\Pcam_repo`（Desktop 会在它下面新建 `Pcam` 仓库文件夹，以界面显示的最终路径为准）
   - 点 **Create repository**
3. 在 GitHub Desktop 里点 **Repository → Show in Explorer**，打开这个仓库文件夹。
4. 打开 `D:\Pcam_v1.22_final`，**全选里面的内容**（`docs`、`scripts`、`src`、`Pcam_v1.22.sis`）复制到刚打开的仓库文件夹。注意不要多套一层 `Pcam_v1.22_final` 目录。
5. 回到 GitHub Desktop，左下角 **Summary** 填 `P cam v1.22 r120 最终版`，点 **Commit to main**。
6. 点顶部 **Publish repository**，如果希望公开，取消勾选 **Keep this code private**，再点 **Publish repository**。如果已经先在网页建了空仓库，则用 **File → Clone repository** 把空仓库克隆到本地，复制文件后点 **Commit** → **Push origin**。

**以后想更新**：把改过的文件复制进这个仓库文件夹 → GitHub Desktop 里填说明 → **Commit to main** → **Push origin**。三步完成。

---

## 上传后的检查

- 仓库首页能看到 `docs`、`scripts`、`src` 三个文件夹和 `Pcam_v1.22.sis`。
- 点开 `docs`，应有从 `00_文档索引.md` 到 `09_图标说明_最终版.md` 的 10 份文档；先看 `01_README_最终版.md`。
- 点开 `Pcam_v1.22.sis`，大小应为 **336,040 字节**；二进制文件不能在线预览属正常，点 **Download**／**Download raw file** 即可下载安装。
- 点开 `src/app/pcamwindow.cpp` 等文本文件能正常显示，说明文本上传成功。

## 建议的仓库结构（上传后长这样）

```
Pcam/
├─ README.md                      # （可选）把 docs/01_README_最终版.md 复制一份放根目录，仓库首页就会显示介绍
├─ docs/
│  ├─ 00_文档索引.md
│  ├─ 01_README_最终版.md
│  ├─ 02_开发修改完全指南_最终版.md
│  ├─ 03_更新说明_完整迭代史_DCam汉化至r120.md
│  ├─ 04_历史问题总结_最终版.md
│  ├─ 05_稳定性审查报告_最终版.md
│  ├─ 06_使用说明_最终版.md
│  ├─ 07_GitHub上传说明_最终版.md
│  ├─ 08_DCam汉化说明_最终版.md
│  └─ 09_图标说明_最终版.md
├─ scripts/
│  └─ build_all.py
├─ src/
│  ├─ app/
│  │  ├─ pcamwindow.cpp / pcamwindow.h
│  │  ├─ camengine.cpp / camengine.h
│  │  ├─ lut.cpp / lut.h
│  │  ├─ noisered.cpp / noisered.h
│  │  ├─ glog.cpp / glog.h
│  │  ├─ …其余源码与工程文件…
│  │  ├─ icons/
│  │  ├─ DeltaGrid-Vector-Regular.ttf / DeltaGrid-Vector-Bold.ttf
│  │  ├─ Pcam_icon_GOOD.svg
│  │  └─ 图标说明.txt
│  └─ assets/
│     ├─ Pcam_icon.svg
│     ├─ …图标源稿…
│     └─ icon_backup/
└─ Pcam_v1.22.sis
```

`README.md` 是可选项：GitHub 只自动把仓库**根目录**的 `README.md` 显示在首页；不加也不影响文档存放，只是需要先点进 `docs/` 才能看到 `01_README_最终版.md`。如果加，请使用内容相同的副本，不要移动或改坏 `docs/` 里的原文件。

## 常见问题

| 问题 | 答案 |
|---|---|
| 网页上传提示文件太多 | GitHub 网页一次约 100 个文件；按上面的三轮上传，或改用 GitHub Desktop |
| 上传失败 / 很慢 | 国内访问 GitHub 可能不稳定，稍后重试或换网络；文件多时直接用 GitHub Desktop |
| 单个文件会太大吗 | 当前最大文件是两个字体，各约 9.3 MiB；网页单个文件上限 25 MiB，可正常上传 |
| 建仓库时漏选了 Public，想改公开 | 仓库 **Settings → General → Danger Zone → Change repository visibility**；不介意的话也可以删掉重建 |
| 不想公开代码 | 建仓库时选 **Private**；已有仓库可在 Settings 里改可见性 |
| 首页看不到项目介绍 | 把 `docs/01_README_最终版.md` 复制一份到仓库根目录并改名 `README.md`（可选） |
| 忘记仓库地址 | 登录 GitHub → 右上角头像 → **Your repositories** 里找 |
| 想删掉仓库重来 | 仓库页面 → **Settings** → 最下面 **Danger Zone** → **Delete this repository**，按提示确认 |
| 不小心传了旧包 / `.o` / 证书 | 立刻在仓库中删除对应文件；如果是私钥，视为已泄露，应重新生成签名证书 |
| 为什么不能一次拖整个 `D:\Pcam_v1.22_final` | 113 个文件超过网页一次约 100 个的限制；按三轮传，或用 GitHub Desktop |


> **归档提示（2026-12-17 清理后）**：文中提到的 `D:\Pcam_v1.1_final\`、`D:\Pcam_v1.2_beta\`、`D:\Pcam_v1.22_beta\` 是整理前的旧备份目录，已按用户要求删除；它们的文档原稿见 `D:\Pcam_v1.22_final\原始文档存档\`。以后沿用旧路径仅作历史描述；新的修改/归档请改到 `D:\Pcam_v1.22_final\`。
