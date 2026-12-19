"""Print a GitHub Actions summary, including partial results on failed builds."""
import csv
import json
import os
import sys
import xml.etree.ElementTree as ET
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile

from web_package import transfer

package, results, junit, log = map(Path, sys.argv[1:])
errors = []
commit = os.getenv('GITHUB_SHA', '')[:8]
print(f'## Battle City {package.name} {commit}\n')


def table(headers, rows):
    print('| ' + ' | '.join(headers) + ' |')
    print('|' + '---|' * len(headers))
    for row in rows:
        print('| ' + ' | '.join(map(str, row)) + ' |')
    print()


apk = package / 'BattleCity.apk'
if apk.is_file():
    with ZipFile(apk) as archive:
        libraries = [name for name in archive.namelist() if name.startswith('lib/') and name.endswith('.so')]
        if libraries != ['lib/armeabi-v7a/libbattlecity.so']:
            errors.append('APK 原生库或架构不符合预期')
    print(f'**{apk.name}** · {apk.stat().st_size:,} B · Android TV 14+ · armeabi-v7a\n')
    print(f'SHA-256 `{sha256(apk.read_bytes()).hexdigest()}`\n')
else:
    errors.append('APK 未生成')

web = package / 'BattleCity-Web.zip'
if web.is_file():
    with ZipFile(web) as archive:
        bundle, = [name for name in archive.namelist() if name.startswith('core/')]
        files = {k:archive.read(k) for k in ('index.html','offline.js',bundle,'battle_surround.jpg')}
        if sha256(files[bundle]).hexdigest() != Path(bundle).stem:
            errors.append('Web 资源摘要不匹配')
        raw, wire, total, installed = transfer(files)
        table(['Web 下载量', '原始大小', 'gzip 估算'], [
            ['首次加载', f'{raw:,} B', f'{wire:,} B'],
            ['含离线安装', f'{total:,} B', f'{installed:,} B']])
else:
    errors.append('Web 未生成')

print('### 回归检查\n')
if log.is_file():
    lines = [line for line in log.read_text().splitlines() if line.startswith(
        ('WebAssembly ', '30 simulated ', '35 maps,', '27 cues,', 'solo ', 'coop ', 'loop ', 'demo '))]
    if lines:
        print('```text\n' + '\n'.join(lines) + '\n```\n')
    if not any(line.startswith('demo ') for line in lines):
        errors.append('核心回归未完成')
else:
    errors.append('缺少核心回归记录')

suites = [ET.parse(p).getroot() for p in junit.glob('TEST-*.xml')]
if not suites or any(int(s.get(k)) for s in suites for k in ('skipped','failures','errors')):
    errors.append('手柄单测未完成或有失败')
else:
    print(f"- Android TV 手柄单测通过 {sum(int(s.get('tests')) for s in suites)} 项")
for name, label in [('menu','菜单区域'),('controls','菜单控件')]:
    path = results / 'menus' / (name + '.csv')
    records = list(csv.DictReader(path.read_text().splitlines())) if path.exists() else []
    passed = sum(r['passed'] == 'True' for r in records)
    print(f'- Web {label}通过 {passed}/{len(records)}')
    if not records or passed != len(records):
        errors.append(label + '对照未通过')
print('\n电视手柄测试在 JVM 运行，实机蓝牙、画面和音频需单独验证。\n')

path = results / 'speed.json'
if path.exists():
    speed = json.loads(path.read_text())
    table(['Chromium 限速', '冷启动', '离线重开'], [
        [f'{k} Kbps', f'{speed[k]/1000:.2f} 秒', f'{speed["warm"+k]/1000:.2f} 秒']
        for k in ('1000','512')])
else:
    errors.append('缺少弱网启动记录')

print('### 双人实战性能\n')
rows = []
for engine in ('chromium','webkit','edge'):
    path = results / engine / 'stats.json'
    if engine == 'edge' and not path.exists():
        continue
    data = json.loads(path.read_text()) if path.exists() else {}
    if not data.get('complete'):
        errors.append(f'{engine} 功能验收未完成，请查看浏览器测试日志')
    else:
        print(f'- {engine} 通过键盘回放、暂停、回退、存读档和离线重开检查')
    attempts = data.get('attempts', [])
    for i, item in enumerate(attempts, 1):
        rows.append([engine, i, f"{item['fps']:.1f}", f"{item['p95']:.1f} ms",
                     f"{item['speed']:.2%}", item['audio'], item['underruns'],
                     '通过' if item['passed'] else '未达标'])
    if not 1 <= len(attempts) <= 3 or not attempts[-1]['passed']:
        errors.append(engine + (' 连续三轮未达标' if len(attempts)==3 else ' 性能验收未完成'))
print()
table(['浏览器','轮次','绘制 FPS','P95','游戏速度','音频','断流','结果'], rows)
print('目标为至少 55 FPS、P95 不超过 33.4 ms、速度偏差不超过 1%、音频运行且无断流。\n')
if errors:
    print('### 未通过\n')
    for error in errors:
        print('- ' + error)
    sys.exit(' / '.join(errors))
