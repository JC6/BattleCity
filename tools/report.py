"""Summarize the actual package contents and measurements in one offline HTML file."""
import csv
import gzip
import json
import sys
import xml.etree.ElementTree as ET
from hashlib import sha256
from html import escape
from pathlib import Path
from zipfile import ZipFile

package, results, junit, log = map(Path, sys.argv[1:])
apk = package / 'BattleCity.apk'
web = package / 'BattleCity-Web.zip'
with ZipFile(apk) as archive:
    assert [p for p in archive.namelist() if p.startswith('lib/') and p.endswith('.so')] == [
        'lib/armeabi-v7a/libbattlecity.so']
with ZipFile(web) as archive:
    bundle, = [name for name in archive.namelist() if name.startswith('core/')]
    assert sha256(archive.read(bundle)).hexdigest() == Path(bundle).stem
    downloads = [archive.read(name) for name in ('index.html', 'offline.js', bundle, 'index.html')]
    wallpaper = 2 * len(archive.read('battle_surround.jpg'))
    raw = sum(map(len, downloads)) + wallpaper
    wire = sum(len(gzip.compress(data, 6)) for data in downloads) + wallpaper

suites = [ET.parse(path).getroot() for path in junit.glob('TEST-*.xml')]
assert suites and not any(int(s.get(key)) for s in suites for key in ('skipped','failures','errors'))
tests = sum(int(s.get('tests')) for s in suites)
rows = []
for name in ('menu', 'controls'):
    with (results / 'menus' / (name + '.csv')).open() as src:
        records = list(csv.DictReader(src))
        assert records and all(row['passed'] == 'True' for row in records)
        rows.append(len(records))

def table(headers, items):
    header = ''.join(f'<th>{escape(k)}</th>' for k in headers)
    body = ''.join('<tr>' + ''.join(f'<td>{escape(str(v))}</td>' for v in row) + '</tr>' for row in items)
    return f'<table><thead><tr>{header}</tr></thead><tbody>{body}</tbody></table>'

packages = table(['文件', '大小', 'SHA-256'], [(p.name, f'{p.stat().st_size:,} B',
                 sha256(p.read_bytes()).hexdigest()) for p in (web, apk)])
measurements = []
for engine in ('edge', 'chromium', 'webkit'):
    path = results / engine / 'stats.json'
    if engine == 'edge' and not path.exists():
        continue
    item = json.loads(path.read_text())
    ok = (item['fps'] >= 55 and item['p95'] <= 33.4 and abs(item['speed']-1) <= .01
          and item['audio'] == 'running' and not item['underruns'])
    label = {'edge':'Windows Edge 无头模式', 'chromium':'Chromium 无头模式', 'webkit':'WebKit 无头模式'}[engine]
    measurements.append([label, f"{item['fps']:.1f}", f"{item['p95']:.1f} ms",
                         f"{item['speed']:.2%}", item['audio'], item['underruns'],
                         '通过' if ok else '未达标'])
performance = table(['浏览器','FPS','P95 帧间隔','游戏速度','音频','断流次数','性能'], measurements)
startup = ''
if (results / 'speed.json').exists():
    speed = json.loads((results / 'speed.json').read_text())
    startup = '<h2>Chromium 限速启动</h2>' + table(['带宽','冷启动','缓存重开'], [
        (f'{k} Kbps', f'{speed[k]/1000:.2f} 秒', f'{speed["warm"+k]/1000:.2f} 秒')
        for k in ('1000','512')])
    startup += '<p>本机服务器使用 gzip，每次请求延迟 80 毫秒。全程无按键，从导航开始计时至浏览器绘制第一帧标题动画。首帧像素与第 62 帧基准核对。</p>'
details = log.read_text()
details = details[min(details.index('35 maps,'), details.index('WebAssembly matches')):]
report = f"""<!doctype html><html lang="zh"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>坦克大战 {package.name} 验收记录</title>
<style>
body{{max-width:1000px;margin:auto;padding:3vw;font:16px/1.6 system-ui;color:#162f42}}
h2{{margin-top:2em}}table{{border-collapse:collapse;width:100%;font-size:14px}}
th,td{{padding:.5em;text-align:left;border-bottom:1px solid #cad9dd;overflow-wrap:anywhere}}
th{{background:#e7f1f3}}pre{{white-space:pre-wrap;padding:1em;background:#f3f6f7}}
</style><h1>坦克大战 {package.name} 验收记录</h1>
{packages}
<p>首次访问及安装离线缓存合计约 {raw:,} 字节，启用 gzip 后预计为 {wire:,} 字节。已计入重复请求的页面和背景。</p>
<h2>回归检查</h2>
<p>Android TV 手柄单元测试通过 {tests} 项。Web 菜单通过 {rows[0]} 个区域和 {rows[1]} 项控件对照。</p>
<pre>{escape(details)}</pre>
<p>画面按所列三段回放的可见区域摘要核对。音效事件比较帧号、顺序和值，周期误差只统计音频寄存器写入。</p>
{startup}<h2>双人模式性能</h2>{performance}
<p>目标为至少 55 FPS，P95 帧间隔不超过 33.4 毫秒，游戏速度偏差不超过 1%，音频运行且无断流。
Chromium 和 WebKit 使用无头环境。浏览器测试和电视单元测试无法确认真实电视的显示、音频和蓝牙连接表现。</p></html>"""
(package / 'Acceptance.html').write_text(report)
