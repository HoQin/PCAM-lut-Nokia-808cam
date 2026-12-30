"""由课程 Markdown 与配套界面示意图生成单文件教材。Python 3.10+、lxml、Pandoc 3。
默认只输出检查结果。显式传入 --write 才更新 HTML 和教材目录的 SHA256SUMS.txt。
"""
from pathlib import Path as P
from urllib.parse import unquote
import re, os, subprocess, base64, hashlib, sys, html
from lxml import html as H
book=P(__file__).resolve().parent.parent
root=book.parent
doc=root/'docs（开发文档）'
target=book/'Pcam_双机维护自学教材.html'
figures_path=book/'工具/插图'
read=lambda p:p.read_text(encoding='utf-8-sig')
esc=lambda s:html.escape(str(s),quote=True)
def one(p,pat):
 items=list(p.glob(pat))
 if len(items)!=1:raise ValueError((p,pat,len(items)))
 return items[0]
def c(i):return one(book,f'{i:02d}_*.md')
def d(i):return one(doc,f'{i:02d}_*.md')
def ap(k):return one(book,'附表'+k+'*.md')
quiz=one(root,'Pcam独立题册*.md')
items=[]
def add(slug,section,title,p=None):items.append((slug,section,title,p))
add('home','从这里开始','第一课 · 拍摄与回看',book/'README.md')
add('guide','从这里开始','操作与设置速查',d(6))
add('plates','从这里开始','对照界面找代码')
add('lab','从这里开始','六个排查练习')
for i in range(18):
 section=['认识工程']*4+['启动与拍摄']*5+['交互与成像']*4+['排查与维护']*5
 add('c%02d'%i,section[i],f'{i:02d}  '+read(c(i)).splitlines()[0][4:].lstrip(' 　.、'),c(i))
for a,n in zip('ABCDE',['术语与易混概念','目录与数据位置','函数与符号','按症状查故障','从操作查到代码']):add('app'+a,'速查附表',a+'  '+n,ap(a))
add('exercises','练习与复习','综合练习题',quiz)
add('solutions','练习与复习','答案与评分')
byfile={p.resolve():slug for slug,_,_,p in items if p}
byfile[target.resolve()]='home'
def render_markdown(src,slug,p):
 # 本文大量使用路径和 C++ 名称，禁用原生 HTML，避免尖括号误作标签。
 src=re.sub(r'(?m)^(#+[ \t]+.*?)[ \t]+$',r'\1',src)
 out=subprocess.run(['pandoc','--from=gfm-raw_html','--to=html5','--wrap=none','--no-highlight'],input=src.encode('utf8'),capture_output=True,check=True)
 rootnode=H.fragment_fromstring(out.stdout.decode('utf8').replace('\r\n','\n'),create_parent='div')
 head=rootnode.find('.//h1')
 if head is None:raise ValueError(p)
 for e in rootnode.xpath('.//*[@id]'): e.attrib.pop('id',None)
 for el in rootnode.xpath('.//a[@href]'):
  href=unquote(el.get('href'))
  if re.match(r'^(?:https?://|mailto:)',href):el.set('rel','noreferrer');continue
  rel=href.split('#')[0].split('?')[0]
  if not rel:
   el.set('href','#'+slug);continue
  f=(p.parent/rel).resolve()
  if f in byfile:el.set('href','#'+byfile[f])
  else:
   if not f.exists() and p.parent == book and not rel.startswith('../'):raise FileNotFoundError(str(f)+' @ '+str(p))
   el.tag='span';el.attrib.clear();continue

 for el in list(rootnode.xpath('.//table')):
  labels=[t.text_content().strip() for t in el.xpath('./thead/tr/th')]
  for row in el.xpath('./tbody/tr'):
   for td,label in zip(row,labels):td.set('data-label',label)
  par=el.getparent();holder=H.Element('div',{'class':'scroll','tabindex':'0'});par.replace(el,holder);holder.append(el)
 for el in rootnode.xpath('.//colgroup'):el.getparent().remove(el)
 return ''.join(H.tostring(el,encoding='unicode') for el in rootnode)

def uri(f):
 return 'data:image/png;base64,'+base64.b64encode(f.read_bytes()).decode()
def photos(*pairs):
 s='<div class="shots">'
 for fname,alt in pairs:
  name=figures_path/(fname+'.png')
  size='tall' if 'portrait' in fname or fname.startswith('N8/') else 'wide'
  s+=f'<figure class="{size}"><button class="photo" aria-label="放大查看{esc(alt)}"><img width="{360 if size=="tall" else 640}" height="{640 if size=="tall" else 360}" src="{uri(name)}" alt="{esc(alt)}"></button><figcaption>{esc(alt)}</figcaption></figure>'
 return s+'</div>'
def intro():
 return '''<h1>Pcam 双机维护自学教材</h1>
<p>从取景到保存，用一张照片学会排查 Nokia 808 和 N8 的相机问题。</p>'''+photos(('808/camera-home','取景页 · 上方选色表，右侧按快门'),('808/develop','冲图页 · 选择保留项，点下方的勾'))+'''
<h2>先做一次完整的拍摄</h2>
<ol>
<li><strong>准备一个容易辨认的主体。</strong>在纸上写一个大字，放在光线充足的地方。打开 Pcam，确认实时画面会随镜头移动。本文的界面图可以点开放大。</li>
<li><strong>拍一张带色表的照片。</strong>点取景页上方的 LUT 入口，选一张色表。回到取景页，点纸上的字对焦，再按一次快门。没有色表时，先按<a href="#guide">操作说明</a>准备。</li>
<li><strong>保留两份再回看。</strong>进入冲图页，点「当前成片」对照原片，选「全部保留」并确认。打开素材库，分别查看两张图的内容和文件名。退出再打开，确认两份都能读到。</li>
</ol>
<h2>为什么要查三次</h2>
<p>预览可以直接从内存产生。看见彩色图，只能证明画面已经算出来。文件写完之后，素材库还要更新索引并画出小图。哪一步先出错，决定你应该读哪段代码。</p>
<ul><li><a href="#c06">按了快门却没有原片</a>　从相机回调追到文件写入。</li><li><a href="#c10">有原片却找不到成片</a>　核对色表、质感任务、保留选项和提交结果。</li><li><a href="#c12">文件在，素材库却看不到</a>　沿索引、缩略图、选中照片与完整绘制逐项排查。</li></ul>
<h2>接下来怎么学</h2>
<p>初次读源码，先看<a href="#c00">导读</a>和<a href="#c02">源码地图</a>。准备动手时，打开<a href="#plates">界面对照</a>和<a href="#lab">排查练习</a>。带着故障来查，直接用<a href="#appD">故障索引</a>或<a href="#c16">案例实训</a>。</p>
<p>按 / 搜索全书，按 Esc 退出搜索。左上角可收起目录，右上角 Aa 调字号。允许本地存储时，浏览器会记住阅读位置。正文和插图均可离线阅读。</p>'''
def figure_page():
 s='<h1>对照界面找代码</h1><p>图中是桌面环境绘出的应用界面，采用示例照片。先在图上找操作入口，再读对应代码。镜头、曝光和闪光灯的实际表现要用手机验证。</p>'
 for title,txt,ref,arr in [
 ('点按对焦与数字变焦','先在取景中央点按主体，再沿短边滑动。框色反映相机回执，变焦条反映请求的倍率。分别跟踪对焦尝试和变焦回执，最后检查实际照片。','c07',[('808/camera-focus-success','有反馈后仍要检查实拍细节'),('808/camera-zoom','拖动取景画面，观察变焦条')]),
 ('尺寸和画质各管什么','选择画质时留意高亮。再换一个尺寸，观察取景是否重新建立。将 JPEG 像素和文件字节分开记，压缩程度还会受到场景细节影响。','c08',[('808/camera-size-selected','尺寸页 · 找到当前比例与像素'),('808/camera-adjust','调整面板 · 分别检查三项数值')]),
 ('设置与切换方向','打开屏幕方向设置，切到后台再恢复。对照文字能否看见、选项高亮是否保留、触点是否对得上。重新启动后还要验证配置落盘。','c09',[('808/settings-orientation','方向设置 · 观察高亮和文字'),('808/settings-storage','存图位置 · 确认目标盘可写')]),
 ('色表和成片','选择一张色表后拍照。在冲图页只调一个档位，回零再调一次。比较预览与真正保存的文件，确认使用的是同一份输入。','c10',[('808/lut-library','选取色表，记下名字'),('808/develop-texture','调节质感，再回到零档')]),
 ('素材库与删除保护','先用编号副本。观察一张正在切换的图，记录实际看见下一张、可以按下删除和完成删除的时间。被拦住的按下不能在稍后自动执行。','c12',[('808/gallery-grid','核对网格与文件对应关系'),('808/gallery-delete-locked','删除键不可用时先核实当前画面')]),
 ('换颜色与换照片','从照片出发，选不同的颜色。从色表出发，比较不同的照片。分别试一次取消和保存，回到单图验证按钮、翻图和双击。','c11',[('808/pick-color-save','择色套图 · 固定照片，选择颜色'),('808/pick-photo-save','择图套色 · 固定颜色，选择照片')]),
 ('竖屏与手势','横竖屏互换时，核对控件、图像和触点是否使用同一坐标系。先按图标中心，再从空白处开始滑动。','c09',[('808/gallery-grid-portrait','竖屏素材库'),('808/develop-portrait','竖屏冲图页')]),
 ('N8 的取景和冲图','按相同操作对照 N8。核对该机实际提供的尺寸和对焦档位。N8 冲图预览目标框为 480×360，未使用 808 的整屏渐显。','c05',[('N8/main_6','N8 取景页'),('N8/develop_6','N8 冲图页')])]:
  s+=f'<h2>{title}</h2><p>{txt} <a href="#{ref}">查看原理</a></p>'+photos(*arr)
 return s
lab="""<h1>六个排查练习</h1><p>从看见的现象出发。先在纸上写一句你能确定的事实，再想想什么还不能确定。展开下方的推理，对照自己漏了哪条证据。</p>
<h2>01　已经看到山景，为什么还不能确认？</h2>
<p>拍摄后灰阶图很快出现，接着有了彩色图。点确定仍要等。有人认为可以在出现彩色图时直接返回。</p>
<div class="track"><span>按快门</span><span>灰阶占位</span><span>内存预览</span><span>原片写成</span><span>效果提交</span></div>
<p>这是一种可能的时序。预览和写盘可以交错。请圈出最早能证明相机原片已经存好的步骤。</p>
<details><summary>看推理和一个反例</summary><p>只有核对本次文件写入结果才有证据。灰阶占位可来自取景，彩色图可由内存中的 JPEG 得到。假设卡在写入中途离线，预览仍可能先出现。因此需要同时检查文件就绪与当前任务状态，不能用“画面出来了”替换保存保护。</p><p>到源码里找 <code>onImageBuffer</code>、<code>onCaptured</code> 和 <code>devUiReady</code>。若仅选原片，也要核对字节和写入结果。<a href="#c06">拍摄</a> · <a href="#c10">冲图</a></p></details>
<h2>02　横屏快划时突然开了一张图</h2>
<p>一段触摸记录里，上一笔结束后 505 ms 出现下一段，持续 27 ms。它恰好在列表顶部，假设只看前 500 ms，就会漏掉它。现场日志缺少完整的手指轨迹。</p>
<details><summary>为什么不能把所有点击统一延迟半秒？</summary><p>505 ms 是相邻动作的间隔，27 ms 是后一个触点自身的时长。先查是否有连续快划、移动采样和靠近边界的证据。横屏满足条件的窗口扩为 620 ms，普通静止点按不受这一条限制。另一种情况是主指仍在动，第二指混入，此时要保留主指移动并禁止选图。两种情况的修法不同。</p><p>反向测试要检查停下来后正常点图、轻点停止惯性和顶栏双击回顶。把所有点击统一推迟，会掩盖问题并损害正常使用。<a href="#c09">看时间表</a> · <a href="#c12">看手势分支</a></p></details>
<h2>03　第一次没有照片，第二次却成功了</h2>
<ol><li>19:05:53.230 发起 DCM_0047，约 1 ms 后错误 −18，0 字节。</li><li>19:05:55.349 发起 DCM_0048。</li><li>19:05:57.595 取得 JPEG，19:05:58.836 写入成功。</li></ol>
<p>先算两次发起的间隔，再判断是否足以证明存储卡太慢。</p>
<details><summary>核对时间、原因与边界</summary><p>两次发起相隔 2.119 秒。第一次没有可写图像，写入线程传递了上游错误。后一次是新的拍摄，不能补回原来的瞬间。只凭这一个错误码不能分辨原生回调失败和取数据失败。新日志要看 <code>CAPTURE failure stage</code>。</p><p>再做一个思想实验。若用户已经离开应用，迟到的 Ready 还能让手机拍一张吗？不应该。补拍需要匹配来源、前台和新打开状态，还受次数限制。<a href="#c13">读日志</a> · <a href="#c14">并发验证</a></p></details>
<h2>04　删除后下一张出现了，为什么再点没删掉</h2>
<p>第一次删除后 33 ms 已有合格画面，150 ms 又按了一次。等到 600 ms 没有再按。此时一共应当删掉几张？</p>
<details><summary>核对防误触与等待解码</summary><p>只应删除第一张。450 ms 内未受理的按下不会在稍后自动执行。已经受理但等待释放文件的请求另有身份和时限。翻到下一张不能沿用上一张的动作。<a href="#c12">查看删除条件</a></p></details>
<h2>05　入口 200 ms 是不是启动只要 200 ms</h2>
<p>重启后入口缓存命中，任务到画出是 200 ms，进入网格到六格显示是 1173 ms。能否把两个数字相加？</p>
<details><summary>先给两个计时标起点</summary><p>一个从入口读取开始，另一个从页面切换开始。中间还有取景和用户停留。两者都没覆盖完整冷启动。<a href="#c17">跟着时间戳手算</a></p></details>

<h2>06　退到后台，回来的图为什么不对</h2>
<p>甲图在后台解码时用户选了乙图。乙先完成并显示。甲稍后返回，文件路径依然有效。只检查“解码成功”够吗？</p>
<details><summary>检查回调应答的对象</summary><p>要先比较当前页面、请求序号和图像身份。路径存在只能说明文件在，不能说明它属于这次选择。把两个回调顺序对调再测一次。离开页面并重进时也要做同样的检查。<a href="#c14">读并发与边界</a></p></details>
<h2>用四句话记录一个新问题</h2><blockquote>我在什么机型和设置下做了什么？本应看到什么，实际看到了什么？日志或代码能证实哪一步？下一次用哪个对照操作能推翻我的猜测？</blockquote><p>能回答后，到<a href="#exercises">独立题册</a>完成一组自测。答案在单独的页面。</p>"""

questions=[('怎样从一句反馈找到可以复查的证据？', '分开记录源码事实、手机记录、人的感受和仍需验证的推测。'), ('为什么拍完先看到图片，却还不能保存？', '画出界面、相机和文件三个并行过程。'), ('看到一个按钮，怎样找到真正执行的代码？', '从触点、命令、回调一路追到结果。'), ('改了代码，装上去为什么像没变？', '找到参与编译的输入和真正安装的文件。'), ('相机已就绪，为什么还没有取景画面？', '分开检查打开、首帧、后台与恢复。'), ('为什么有的选项只在一台手机出现？', '看设备报告的能力和程序采用的范围。'), ('按一次快门会经历几次回调？', '按文件名和序号隔离原片、迟到结果与补拍。'), ('两次对焦记录是否说明按了两次？', '按一次用户意图还原 808 和 N8 的尝试。'), ('滑块位置和相机实际值为什么可能不同？', '核对起手坐标、目标值、回执与实际回读。'), ('快划为什么可能变成一次点击？', '从物理位置到逻辑坐标，区分主指、尾事件和真正的开图。'), ('原片、零档、预览和定稿差在哪？', '读懂手势接管、高清对照、保留选择和失败留图。'), ('一张表怎样改变一个像素？', '手算插值，再查最后一次选择怎样进入成片。'), ('何时才算整张照片都看清了？', '分辨算得慢、排队久和界面没有响应。'), ('两份日志一样，真的是导出错了吗？', '先划分会话，再按时间和任务标识还原事件。'), ('为什么取消了任务还会收到结果？', '分别判断任务有效、资源空闲和文件安全。'), ('为什么桌面通过还需真机复测？', '列出正向、反向和失败恢复用例。'), ('怎样让别人也能复现同一个故障？', '从一个现象出发，设计对照并核对结果。'), ('面对一个问题该用什么工具？', '用只读检查确定范围，然后再选择需要改写文件的操作。')]

shell=r"""<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="color-scheme" content="light dark"><title>Pcam 双机维护自学教材</title><link rel="icon" href="@@ICON@@">
<style>
:root{--paper:#fff;--side:#f6f7f9;--line:#e3e5e9;--text:#202328;--muted:#606873;--link:#225f9f;--selection:#e2ecf8;--hover:#eaecef;--code:#f4f5f7;--mark:#ffefad;--bar:283px;--size:17px;--head:54px;color-scheme:light}
@media(prefers-color-scheme:dark){:root{--paper:#1b1c1f;--side:#222428;--text:#e5e7ea;--line:#383c42;--muted:#b0b5bf;--link:#9bc8fc;--selection:#284260;--hover:#303439;--code:#26292e;--mark:#634e18;color-scheme:dark}}
*{box-sizing:border-box}html{scroll-padding-top:calc(var(--head) + 18px);-webkit-text-size-adjust:100%}
body{margin:0;color:var(--text);background:var(--paper);font:15px/1.55 system-ui,-apple-system,"Segoe UI","Microsoft YaHei UI","PingFang SC","Noto Sans CJK SC",sans-serif}
[hidden]{display:none!important}svg{width:19px;height:19px;fill:none;stroke:currentColor;stroke-width:1.65;stroke-linecap:round;stroke-linejoin:round;flex-shrink:0}
a{color:var(--link);text-decoration:none;overflow-wrap:anywhere}a:hover{text-decoration:underline;text-underline-offset:4px}
button,input{font:inherit;color:inherit}button{display:inline-flex;justify-content:center;align-items:center;min-width:34px;min-height:34px;border:0;background:transparent;cursor:pointer;border-radius:6px;padding:0 7px}
button:hover,aside a:hover{background:var(--hover);text-decoration:none}button:disabled{opacity:.45;cursor:default}button:active{background:var(--selection)}
:focus-visible{outline:2px solid var(--link);outline-offset:1px}::selection{background:var(--selection);color:var(--text)}
aside{position:fixed;inset:0 auto 0 0;background:var(--side);border-right:1px solid var(--line);width:var(--bar);z-index:8;display:flex;flex-direction:column}
.brand{display:flex;align-items:center;min-height:60px;padding:8px 13px 5px 19px;gap:9px}.brand a{color:var(--text);font-size:16px;font-weight:600;display:flex;gap:9px;align-items:center;flex:1}.brand a:hover{background:none}.brand img{width:30px;height:30px}
.find{height:35px;margin:9px 17px 13px;flex-shrink:0;position:relative;display:flex;align-items:center;gap:7px;background:var(--paper);border-radius:7px;border:1px solid var(--line);padding:0 10px;color:var(--muted)}
.find:focus-within{outline:1.5px solid var(--link)}.find svg{width:16px}.find input{color:var(--text);background:none;border:0;outline:0;font-size:14px;width:100%;min-width:0;padding:0}.find kbd{border:1px solid var(--line);padding:0 5px;border-radius:4px;font:12px/18px system-ui}
.find:focus-within kbd,.find input:not(:placeholder-shown)+kbd{display:none}
nav,#results{overflow-y:auto;padding:0 11px 30px;overscroll-behavior:contain;scrollbar-width:thin;scrollbar-color:var(--line) transparent}
aside h3{color:var(--muted);font-size:12.5px;font-weight:550;letter-spacing:.02em;margin:19px 10px 5px}aside h3:first-child{margin-top:5px}
nav a,#results a{display:flex;align-items:baseline;border-radius:6px;gap:8px;font-size:14px;color:var(--text);line-height:1.52;padding:7px 10px;margin:1px 0}
nav a span{font:13px/1.6 "Segoe UI",sans-serif;font-variant-numeric:tabular-nums;color:var(--muted);width:20px;flex-shrink:0}
nav a.current,nav a.current span{color:var(--link);font-weight:600}nav a.current{background:var(--selection)}
#results a{display:block}#results small{display:block;font-size:13px;line-height:1.6;margin:4px 0;color:var(--muted)}mark{color:var(--text);background:var(--mark)}#results button{margin:8px auto;font-size:13px}
main,header{margin-left:var(--bar)}header{position:sticky;top:0;z-index:5;background:var(--paper);height:var(--head);display:flex;align-items:center;gap:3px;padding:0 22px;border-bottom:1px solid var(--line);color:var(--muted)}
#place{flex:1;padding:0 9px;font-size:14px;overflow:hidden;white-space:nowrap;text-overflow:ellipsis}#progress{position:absolute;inset:auto auto -1px 0;height:2px;background:var(--link);opacity:.7}
#type{font:500 17px "Segoe UI",sans-serif}#settings{position:absolute;top:calc(100% + 4px);right:24px;background:var(--paper);border:1px solid var(--line);display:flex;gap:4px;padding:6px;box-shadow:0 4px 16px #0001;border-radius:9px}
#settings button{font-size:15px}#reset{font-variant-numeric:tabular-nums;color:var(--text)}
#dim,#closeNav{display:none}
@media(min-width:901px){body.focus aside{display:none}body.focus main,body.focus header{margin-left:0}}
article{max-width:888px;margin:0 auto;padding:43px clamp(28px,4vw,58px) 95px;min-width:0;font-size:var(--size);line-height:1.91;overflow-wrap:anywhere;line-break:strict}
h1,h2,h3,h4{line-height:1.45;text-wrap:pretty}article h1{font-size:1.92em;letter-spacing:-.025em;font-weight:650;margin:0 0 .5em}article h2{font-size:1.35em;letter-spacing:-.01em;margin:2em 0 .65em;font-weight:620}
.match{font-size:.84em;display:block;width:fit-content;margin:-.6em 0 1em}article h3{font-size:1.12em;margin:1.65em 0 .5em}article h4{margin:1.5em 0 .45em}
p{margin:.68em 0 1.02em}article b,article strong{font-weight:620}ul,ol{padding-left:1.55em}li{margin:.34em 0;padding-left:.18em}li>p{margin:.4em 0}ol li::marker{font-variant-numeric:tabular-nums;color:var(--muted)}
.lead{color:var(--muted);margin:0 0 1em;font-size:.97em}.local{margin:1.1em 0 1.4em;font-size:.89em;color:var(--muted)}
details{margin:1em 0}summary{cursor:pointer;color:var(--link);width:fit-content}summary::marker{font-size:.8em}.local a{display:block;padding:3px 0 3px 16px}
blockquote{border-left:3px solid var(--line);margin:1.25em 0;padding:0 0 0 1em;color:var(--muted);font-size:.95em}hr{border:0;border-top:1px solid var(--line);margin:2em 0}
.scroll{overflow:auto;margin:1.2em 0 1.5em;max-width:100%;overscroll-behavior-x:contain}
table{border-collapse:collapse;width:100%;text-align:left;font-size:.88em;line-height:1.75}td,th{min-width:6.5em;padding:10px 13px;border-bottom:1px solid var(--line);vertical-align:top}th{background:var(--side);font-weight:600}td:first-child{min-width:5em}
code,pre{font:0.9em/1.7 "Cascadia Mono",Consolas,"SFMono-Regular","Microsoft YaHei",monospace;tab-size:4}code{padding:.08em .26em;border-radius:4px;background:var(--code);overflow-wrap:anywhere}
pre{background:var(--code);padding:15px 18px;overflow:auto;border-radius:6px;font-size:.86em;max-width:100%}pre code{padding:0;font:inherit}
footer{display:flex;gap:20px;margin:3.3em 0 0;padding:18px 0 0;border-top:1px solid var(--line);justify-content:space-between;font-size:.88em}footer a:last-child{text-align:right}.file:after{content:" ↗";font-size:.8em}
.shots{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));align-items:start;gap:20px;margin:1.4em 0}
figure{min-width:0;margin:0;text-align:center}.photo{width:100%;padding:0;cursor:zoom-in;display:block}.photo img{width:100%;max-width:100%;border-radius:6px;display:block;height:auto}
.tall img{max-width:255px;margin:auto}figcaption{color:var(--muted);font-size:.8em;line-height:1.65;margin-top:8px}
#view{max-width:97vw;background:transparent;border:none;padding:0;overflow:visible}#view::backdrop{background:#080a0ddd}#view img{display:block;width:min(92vw,1152px);max-height:88vh;object-fit:contain;cursor:zoom-out}#dismiss{position:fixed;right:12px;top:12px;color:white;background:#111b}
#home>p:first-of-type{color:var(--muted);max-width:44em}#home h2{margin-top:1.5em}#home .shots{margin-top:1.6em}
.track{display:flex;gap:.6em;flex-wrap:wrap;color:var(--muted);font-size:.9em}.track span+span:before{content:"→";padding-right:.6em}
@media(max-width:900px){:root{--bar:min(316px,90vw)}aside{visibility:hidden}body.open aside{visibility:visible}body.open #dim{display:block;position:fixed;inset:0;background:#12181e55;z-index:7}body.open{overflow:hidden}#closeNav{display:flex}main,header{margin-left:0}header{padding:0 10px}nav a{padding-block:9px}.find input{font-size:16px}.find kbd{display:none}}
@media(max-width:600px){article{padding:28px 20px 65px;line-height:1.83}article h1{font-size:1.54em}article h2{font-size:1.21em}.shots{grid-template-columns:1fr;gap:14px}#place{font-size:13px}#print{display:none}td,th{padding:8px 10px;min-width:8.5em}td:first-child{min-width:6.5em}button{min-height:39px}#home .shots{margin-top:1.1em}}
@media screen and (max-width:640px){
 .scroll{overflow:visible}table,tbody,tr,td{display:block;width:100%;min-width:0!important}
 thead{position:absolute;clip-path:inset(50%);height:1px;width:1px;overflow:hidden}
 tr{padding:12px 0 15px;border-top:1px solid var(--line)}tr:last-child{border-bottom:1px solid var(--line)}
 td{padding:4px 0;border:0;text-align:left!important;line-height:1.76;font-size:1.04em}
 td:first-child{font-weight:610}td:first-child code{font-weight:600}
 td:before{content:attr(data-label);display:block;font-size:.82em;color:var(--muted);font-weight:400;line-height:1.5;margin:2px 0}
 td:empty{display:none}pre{white-space:pre-wrap;overflow-wrap:anywhere;word-break:normal;padding:12px}
}
@media print{aside,header,dialog,footer,#dim,.local{display:none!important}main{margin:0}article{padding:0;max-width:none;font-size:10pt;line-height:1.55}body{color:#111;background:white}h1,h2,h3{break-after:avoid}tr,figure{break-inside:avoid}.scroll,pre{overflow:visible}pre{white-space:pre-wrap}td,th{min-width:0!important}table{table-layout:fixed}a{color:inherit}}
</style></head><body>
<div id="dim"></div><aside aria-label="目录与搜索" id="panel">
<div class="brand"><a href="#home"><img alt="" src="@@ICON@@">Pcam 维护教材</a><button id="closeNav" aria-label="关闭目录"><svg viewBox="0 0 24 24"><path d="M6 6l12 12M18 6 6 18"/></svg></button></div>
<label class="find"><svg viewBox="0 0 24 24"><circle cx="10" cy="10" r="7"/><path d="m15 15 6 6"/></svg><input id="q" type="search" autocomplete="off" aria-label="搜索整本教材" placeholder="搜索教材"><kbd>/</kbd></label>
<nav aria-label="章节">@@NAV@@</nav><div id="results" hidden></div></aside>
<header><button id="drawer" title="展开或收起目录" aria-label="展开或收起目录" aria-controls="panel"><svg viewBox="0 0 24 24"><rect x="3" y="4" width="18" height="16" rx="2"/><path d="M9 4v16"/></svg></button><span id="place"></span>
<button id="type" title="调整字号" aria-label="调整字号" aria-expanded="false">Aa</button><div id="settings" hidden><button id="minus" aria-label="缩小字号">A−</button><button title="还原默认字号" id="reset"></button><button id="plus" aria-label="放大字号">A+</button></div>
<button id="print" title="打印本章" aria-label="打印本章"><svg viewBox="0 0 24 24"><path d="M6 8V3h12v5M6 17H3V8h18v9h-3M6 13h12v8H6zM17 10.5h1"/></svg></button><button id="topbtn" title="回到页首" aria-label="回到页首"><svg viewBox="0 0 24 24"><path d="m6 13 6-6 6 6M12 7v14M5 3h14"/></svg></button><div id="progress"></div></header>
<main>@@ART@@</main>
<dialog id="view" aria-label="查看大图"><img alt=""><button id="dismiss">关闭</button></dialog>
<script>
'use strict';
const $=s=>document.querySelector(s), pages=[...document.querySelectorAll('article')], nav=$('nav'), q=$('#q'), res=$('#results'), mobile=matchMedia('(max-width:900px)'),body=document.body;
const normal=s=>s.toLowerCase().replace(/[−–－]/g,'-'),index=[],key='pcam-book:'+location.pathname;
function get(k){try{return JSON.parse(localStorage.getItem(key+k))}catch{return null}}
function set(k,v){try{localStorage.setItem(key+k,JSON.stringify(v))}catch{}}
let cur=null,hit=null,size=17,timeout;
function save(){if(cur)set('pos',[cur.id,scrollY])}
function progress(){const h=document.documentElement.scrollHeight-innerHeight;$('#progress').style.width=(h>0?Math.max(0,Math.min(100,scrollY/h*100)):0)+'%';clearTimeout(timeout);timeout=setTimeout(save,250)}
function menu(open){
 body.classList.toggle('open',mobile.matches&&open);
 if(!mobile.matches)body.classList.toggle('focus',!open);
 $('main').inert=$('header').inert=mobile.matches&&open;
 $('#drawer').setAttribute('aria-expanded',open);
}
function closeMenu(){if(mobile.matches)menu(false)}
mobile.addEventListener('change',()=>{body.classList.remove('focus','open');menu(!mobile.matches)});
function select(restored){
 const anchor=restored||document.getElementById(location.hash.slice(1))||pages[0];
 cur=anchor.closest('article')||pages[0];
 pages.forEach(x=>x.hidden=x!==cur);
 const a=nav.querySelector('a[href="#'+cur.id+'"]');
 nav.querySelectorAll('a.current').forEach(x=>{x.classList.remove('current');x.removeAttribute('aria-current')});
 a.classList.add('current');a.setAttribute('aria-current','page');
 document.title=cur.dataset.title+' · Pcam 双机维护自学教材';$('#place').textContent=cur.dataset.title;
 closeMenu();setPop(false);
 const box=a.getBoundingClientRect(),parent=nav.getBoundingClientRect();
 if(box.bottom>parent.bottom||box.top<parent.top)nav.scrollTop+=box.top-parent.top-65;
 if(hit&&hit.page===cur){
 const item=hit.node;hit=null;const f=item.closest('details');if(f)f.open=true;
 item.scrollIntoView({block:'center',inline:'nearest'});item.animate([{backgroundColor:getComputedStyle(body).getPropertyValue('--mark')},{backgroundColor:'transparent'}],{duration:1650});
 }else if(anchor===cur)window.scrollTo(0,0);else anchor.scrollIntoView();
 progress()
}
function buildIndex(){if(index.length)return;
 for(const page of pages){
 let section=page.id,heading=page.dataset.title;
 for(const node of page.querySelectorAll('h1,h2,h3,p,pre,li,tr,figcaption,summary')){
  if(node.closest('footer,.local')||node.matches('li,tr')&&node.querySelector('p'))continue;
  if(node.matches('h2')){section=node.id;heading=node.textContent}
  const line=node.textContent.trim().replace(/\s+/g,' ');
  if(line)index.push({page,section,heading,line,node,low:normal(line)});
 }
 }}
function search(){
 const v=normal(q.value.trim());res.textContent='';res.hidden=!v;nav.hidden=!!v;
 if(!v){const current=nav.querySelector('.current');if(current)nav.scrollTop+=current.getBoundingClientRect().top-nav.getBoundingClientRect().top-85;return}
 buildIndex();const words=v.split(/\s+/),list=index.filter(x=>words.every(w=>x.low.includes(w)));
 const count=document.createElement('h3');count.textContent=list.length?'找到 '+list.length+' 段':'没有匹配，试试更短的词';count.setAttribute('role','status');res.append(count);
 let n=0;
 function batch(){
 for(const x of list.slice(n,n+40)){
 const line=document.createElement('a');line.href='#'+x.section;line.textContent=x.page.dataset.title;
 const snip=document.createElement('small'),start=x.low.indexOf(words[0]),m=document.createElement('mark');
 snip.append(x.line.slice(Math.max(0,start-18),start));m.textContent=x.line.slice(start,start+words[0].length);snip.append(m,x.line.slice(start+words[0].length,start+words[0].length+38));line.append(snip);
 line.onclick=e=>{e.preventDefault();hit=x;if(mobile.matches){q.value='';search()}if(location.hash===line.hash)select();else location.hash=line.hash};res.append(line)
 }n+=40;if(n<list.length){const next=document.createElement('button');next.textContent='显示更多';next.onclick=()=>{next.remove();batch()};res.append(next)}
 }batch();res.scrollTop=0
}
q.oninput=search;
function zoom(val){
 size=Math.max(14,Math.min(24,val));document.documentElement.style.setProperty('--size',size+'px');
 $('#reset').textContent=size+' px';$('#minus').disabled=size<=14;$('#plus').disabled=size>=24;
 set('size',size);progress()
}
function setPop(open){$('#settings').hidden=!open;$('#type').setAttribute('aria-expanded',open)}
$('#type').onclick=()=>setPop($('#settings').hidden);$('#minus').onclick=()=>zoom(size-1);$('#plus').onclick=()=>zoom(size+1);$('#reset').onclick=()=>zoom(17);
$('#drawer').onclick=()=>menu(mobile.matches?!body.classList.contains('open'):body.classList.contains('focus'));
$('#topbtn').onclick=()=>window.scrollTo(0,0);$('#closeNav').onclick=$('#dim').onclick=closeMenu;$('#print').onclick=()=>window.print();
document.addEventListener('keydown',e=>{
 if(e.key==='Escape'){if($('#view').open)return;if(!$('#settings').hidden)setPop(false);else if(q.value){q.value='';search()}else{q.blur();closeMenu()}}
 if(e.key==='/'&&e.target!==q&&!e.ctrlKey&&!e.metaKey&&!$('#view').open){e.preventDefault();menu(true);q.focus();q.select()}
 if(e.key==='Enter'&&e.target===q&&q.value&&!e.isComposing){e.preventDefault();res.querySelector('a')?.click()}
});
document.addEventListener('click',e=>{
 if(!e.target.closest('#settings,#type'))setPop(false);
 const a=e.target.closest('a');
 if(a&&!e.defaultPrevented&&a.getAttribute('href').startsWith('#')){
 if(a.hash===location.hash){e.preventDefault();select()}
 if(!a.closest('#results')&&q.value){q.value='';search()}
 }
 const pic=e.target.closest('.photo');if(pic){const src=pic.querySelector('img');$('#view img').src=src.src;$('#view img').alt=src.alt;$('#view').showModal()}
});
$('#view').onclick=()=>$('#view').close();
window.addEventListener('scroll',progress,{passive:true});window.addEventListener('resize',progress);window.addEventListener('pagehide',save);window.addEventListener('hashchange',()=>select());
history.scrollRestoration='manual';
const last=get('pos'),prev=Array.isArray(last)&&(!location.hash||(location.hash==='#'+last[0]&&performance.getEntriesByType('navigation')[0]?.type==='reload'))&&pages.find(p=>p.id===last[0]);
zoom(Number(get('size'))||17);menu(!mobile.matches);select(prev);
if(prev&&Number.isFinite(last[1]))window.scrollTo(0,last[1]);
</script></body></html>"""
def make():
 navs=[];pages=[];last=''
 for offset,(slug,section,title,p) in enumerate(items):
  if section!=last:navs.append('<h3>'+section+'</h3>');last=section
  # 章节序号与名称分开排版，方便扫读。
  shown=re.sub(r'^([0-9]{2}|[A-E])  ',r'<span>\1</span>',esc(title))
  navs.append(f'<a href="#{slug}">{shown}</a>')
  lead=''
  if slug=='home':source=intro()
  elif slug=='plates':source=figure_page()
  elif slug=='lab':source=lab
  else:
   if slug in ('exercises','solutions'):
    p=quiz
    parts=read(p).split('# 参考答案与评分标准')
    text=parts[0] if slug=='exercises' else '# 参考答案与评分标准'+parts[1]
   else:text=read(p)

   if slug=='guide':
    text=text.replace(' · [回到开发索引](<00_文档索引.md>)','')
    text=re.sub(r'(?m)^\| (?:手机 |Nokia ).*\n\|---.*\n\| Nokia.*\n\| Nokia.*\n','',text,1)
    text=re.sub(r'(?m)^.*图文使用指南 PDF.*\n','',text)
    text=re.sub(r'(?m)^N8 已完成构建.*$', '两台手机按各自机型核对。N8 的操作说明依据代码与桌面检查，实际硬件还需在该机上验证。',text)
   text=re.sub(r'(?m)^\*\*《Pcam .*?第\s*\d+\s*章\*\*.*?\n','',text)
   text=re.sub(r'(?m)^\[总目录\].*?$','',text)
   source=render_markdown(text,slug,p)
  if re.fullmatch(r'c\d\d',slug):
   q,tip=questions[int(slug[1:])]
   lead='<p class="lead">'+esc(q)+' '+esc(tip)+'</p>'
  if slug=='exercises':lead='<p>请先独立作答。<a href="#solutions">查看参考解法</a></p>'
  if slug=='solutions':lead='<p><a href="#exercises">回到练习题</a></p>'
  headings=[]
  def repl(m):
   num=len(headings)+1;uid=slug+'-s'+str(num);t=m.group(1)
   headings.append('<a href="#'+uid+'">'+esc(H.fragment_fromstring(t,create_parent='div').text_content())+'</a>')
   counterpart=''
   if num<=7 and slug in ('exercises','solutions'):
    other,label=('solutions','核对本节答案') if slug=='exercises' else ('exercises','回到本节练习')
    counterpart=f'<a class="match" href="#{other}-s{num}">{label}</a>'
   return '<h2 id="'+uid+'">'+t+'</h2>'+counterpart
  source=re.sub(r'<h2>(.*?)</h2>',repl,source,flags=re.S)
  if len(headings)>1 and slug!='home':
   lead+='<details class="local"><summary>本页目录　'+str(len(headings))+' 节</summary>'+''.join(headings)+'</details>'
  source=source.replace('</h1>','</h1>'+lead,1)
  prev,nxt=items[offset-1],items[(offset+1)%len(items)]
  prevlink='<a href="#'+prev[0]+'">← '+esc(prev[2])+'</a>' if offset else '<span></span>'
  footer='<footer>'+prevlink+'<a href="#'+nxt[0]+'">'+esc(nxt[2])+' →</a></footer>'
  pages.append('<article hidden id="'+slug+'" data-title="'+esc(title)+'">'+source+footer+'</article>')
 return shell.replace('@@ICON@@',uri(figures_path/'pcam_icon.png')).replace('@@NAV@@',''.join(navs)).replace('@@ART@@','\n'.join(pages))
if __name__=='__main__':
 content=make()
 parsed=H.fromstring(content)
 anchors=parsed.xpath('//@id')
 assert len(anchors)==len(set(anchors))
 assert not [r for r in parsed.xpath('//a/@href') if r.startswith('#') and r[1:] not in anchors]
 assert len(parsed.xpath('//article'))==len(items)
 print('pages',len(items),'links',len(parsed.xpath('//a')),'sections',len(parsed.xpath('//article/h2')),'photos',len(parsed.xpath('//article//img')),'bytes',len(content.encode('utf8')))
 if '--write' in sys.argv:
  target.write_bytes(content.encode('utf-8'))
  manifest=book/'SHA256SUMS.txt'
  paths=sorted([*book.glob('*.md'),*figures_path.rglob('*.png'),target,P(__file__).resolve()],key=lambda p:p.relative_to(book).as_posix())
  manifest.write_bytes(''.join(hashlib.sha256(x.read_bytes()).hexdigest().upper()+'  '+x.relative_to(book).as_posix()+'\n' for x in paths).encode('utf-8'))
