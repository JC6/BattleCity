"""Reproduce the Switch comparison from extracted GitHub Actions artifacts."""
import argparse
import hashlib
import json
import os
import shutil
import sys
from html import escape
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tests/nes'))
from ending_parity import BASELINE as ENDING_BASELINE, ROUTES, verify as verify_endings
from runtime_report import picture, rows, table
from package import verify
from switch_menu_acceptance import FIXTURE, FOCUS_FIXTURE, control_samples, measure
from switch_shell_capture import FIXTURE as SHELL_FIXTURE, report as shell_report


def sha(file):
    with file.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()


def add_evidence(archive,name,source=None,data=None):
    # A GitHub artifact can be extracted on any filesystem. Archive order,
    # permissions and timestamps must not depend on the extraction machine.
    info=ZipInfo(Path(name).as_posix(),(1980,1,1,0,0,0))
    info.create_system=3
    info.external_attr=0o100644<<16
    info.compress_type=ZIP_DEFLATED
    with archive.open(info,'w') as target:
        if source is None:
            target.write(data)
        else:
            with source.open('rb') as stream:
                shutil.copyfileobj(stream,target)


def verify_tv_receipts(tv,apk):
    receipt={'abi':'armeabi-v7a','sha256':sha(apk)}
    for folder in (tv,tv/'nintendo',tv/'timing',tv/'menu-samples/720/current',tv/'menu-samples/1080/current'):
        assert json.loads((folder/'installed-package.json').read_text())==receipt, folder
    assert json.loads((tv/'result.json').read_text())['result']=='passed'
    pads=json.loads((tv/'nintendo/result.json').read_text())
    assert pads['result']=='passed' and set(pads['cases'])=={'pro','joycons','mixed','port-order','late-pro'}


def package(run,previous,out,identity):
    out.mkdir(parents=True,exist_ok=True)
    tv=run/'tv-device-results'
    ending_counts=verify_endings(run/'web-clock-and-endings',tv/'timing')
    cartridge=run/'cartridge/game.nes'
    digest=sha(cartridge)
    apk=run/'game-tv-armeabi-v7a/tv-armeabi-v7a.apk'
    web=run/'game-web/BattleCity-Web.zip'
    verify(web,cartridge)
    verify(apk,cartridge)
    files={f.name:f for f in (cartridge,run/'cartridge/game.lbl',web,apk)}
    verify_tv_receipts(tv,apk)
    stages=[r for n in range(5) for r in rows(run/f'stage-replay-{n}/stages.csv')]
    assert {int(r['stage']) for r in stages}==set(range(1,36)) and len(stages)==35
    loop=rows(run/'campaign-loop/loop.csv')
    assert len(loop)==1 and loop[0]['stage']=='1-70-1'
    assert all(r['result']=='passed' and r['cartridge_sha256']==digest for r in stages+loop)
    clocks=[]
    for engine in ('chromium','webkit'):
        for hz in ('native','60','120'):
            data=[json.loads(l) for l in (run/f'web-clock-and-endings/{engine}-{hz}.jsonl').read_text().splitlines() if l.startswith('{')]
            data=[r for r in data if 'run' in r]
            assert [r['run'] for r in data]==[1,2,3]
            assert all(.99<=r['speed']<=1.01 and .99<=r['audioSpeed']<=1.01 for r in data)
            clocks.extend(data)
    tv_clock=[json.loads(line) for line in (tv/'timing/clock.jsonl').read_text().splitlines()]
    assert [r['run'] for r in tv_clock]==[1,2,3]
    assert all(r['emu']>0 and abs(r['pcm']-r['emu'])<.2 for r in tv_clock)
    endings=[]
    for platform,folder in [('web',run/'web-clock-and-endings'),('tv',tv/'timing')]:
        for case in ROUTES:
            capture=folder/f'{platform}-{case}'
            events=rows(capture/'events.csv')
            assert events and (capture/'game.wav').stat().st_size>44
            titles=[r['value'] for r in events if r['event']=='two-player-title']
            if case.startswith('coop-'):
                assert titles[-1]=={'coop-stage18':'40400/68100/68100','coop-stage42':'15000/68100/45800'}[case]
            endings.append([platform,case,len(events),titles[-1] if titles else '—'])
    study=ROOT/'tests/nes/fixtures/switch-terminal'
    visual=rows(study/'audap-visual.csv')[0]
    audio=rows(study/'audap-audio.csv')[0]
    measured=measure(run,previous,out/'menu-sizes.csv')
    failed=[r for r in measured if r['role']!='calibration' and not r['passed']]
    controls=control_samples(run,previous,out/'menu-controls.csv')
    html=['<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>Battle City · Switch 复刻验收</title>',
          '<style>body{font:16px/1.55 system-ui;max-width:1180px;margin:auto;padding:28px}table{border-collapse:collapse;display:block;overflow:auto}td,th{border:1px solid #adb4ba;padding:4px 8px}img{max-width:100%;height:auto}img[alt^="六个连续帧"]{width:288px;image-rendering:pixelated}figure{display:inline-block;width:42%;margin:1em}</style>',
          '<h1>Battle City · Web 与 Android TV 验收</h1>',
          f'<p>验收提交与运行 {escape(identity)}。Android TV 14 模拟器通过 ARM 转译运行正式 ARMv7 安装包。</p>',
          '<h2>菜单相邻焦点回归</h2>'+table(('平台','屏高','画面','超过重复波动的色值'),
                    [[r['platform'],r['height'],r['scene'],r['channels_above_noise']] for r in controls]),
          '<h2>Switch 菜单</h2><p>像素交并比按相同分辨率的前一版、当前版和两次重复截图计算。独立留验包含两位作者的系统菜单，以及英文合集共用的画面设置。</p>',
          table(('平台','屏高','区域','前一版','当前版','验收'),[[r['platform'],r['height'],r['region'],f"{r['previous']:.2%}",f"{r['current']:.2%}",r['passed']] for r in measured if r['role']=='anchor']),
          f'<p>锚点及留验共 {sum(r["role"]!="calibration" for r in measured)} 项，其中 {len(failed)} 项未达到预设条件。逐项结果见数据包。</p>',
          '<h2>回归</h2>',f'<p>35 个独立关卡，连续 70 关（{loop[0]["reference_updates"]} 次更新），以及两端的当前存档与手柄回归。</p>',
          table(('浏览器','刷新模式','轮次','游戏速度','PCM 速度'),[[r['engine'],r['cadence'],r['run'],f"{r['speed']:.2%}",f"{r['audioSpeed']:.2%}"] for r in clocks]),
          table(('电视轮次','游戏速度','PCM 速度'),[[r['run'],f"{r['speed']:.2%}",f"{r['audioSpeed']:.2%}"] for r in tv_clock])]
    for scene in ('system-menu','screen-settings'):
        for h in (720,1080):
            html.append(picture(run/f'web-clock-and-endings/screens/{scene}-{h}.png',f'Web · {scene} · {h}p'))
    html.extend(shell_report(cartridge,out/'switch-shells',run/'campaign-loop/shells.log',run/'campaign-loop/barrels.log'))
    html.extend(['<h2>结算画面与音频</h2>',
                 f'<p>五条结局的 {sum(ending_counts.values())} 个事件逐行匹配两端与已验收基线，包括帧号、模拟时间、事件名称和值。改变事件值、移动一帧和删除一行的三个打包负例均在首个差异处中止。</p>',
                 table(('平台','结局','记录事件','双人标题分数'),endings),
                 f'<p>新核对的英文 Switch 第二关实录显示 15 击毁。TOTAL 15 首次连续可读为 {float(visual["total_s"]):.3f} 秒，'
                 f'GAME OVER 为 {float(visual["game_over_s"]):.3f} 秒，间隔 {float(visual["interval_s"]):.3f} 秒。'
                 '<a href="https://www.youtube.com/watch?v=qb1BUVeAquI&amp;t=624s">原始实录</a></p>',
                 f'<p>结束音乐的频谱相似度为 {audio["spectral_cosine"]}。在 2.4% 阈值下，录像的可听尾音为 '
                 f'{audio["tail_2_4pct"]} 秒，复刻为 {audio["local_tail_2_4pct"]} 秒。录像在 0.6% 和 1.2% 阈值下均未达到持续静音条件。'
                 '这份混合音轨仍无法将差异定位到具体的音符或声道。</p>',
                 '<p>连续两次回退的落点、无人操作待机、隐藏留言的进入与退出，以及大号结算数字 2、3、4、7，'
                 '仍待英文 Switch 目标版本直接核验。电视端数据来自模拟器。</p></html>'])
    report=out/'Switch-TV-Comparison.html'
    report.write_text('\n'.join(html))
    archive=out/'Switch-TV-Measurements.zip'
    with ZipFile(archive,'w',ZIP_DEFLATED,compresslevel=6) as z:
        for f in (out/'menu-sizes.csv',out/'menu-controls.csv',FIXTURE,FOCUS_FIXTURE):
            add_evidence(z,f.name,source=f)
        for folder in [tv,run/'web-clock-and-endings',run/'campaign-loop',*sorted(run.glob('stage-replay-*'))]:
            for f in sorted(folder.rglob('*')):
                if f.is_file() and f.name not in ('artifact.json','emulator.log','logcat.txt','device.log'):
                    add_evidence(z,f.relative_to(run),source=f)
        for f in sorted((previous/'web-clock-and-endings/screens').glob('*.png')):
            if any(f.name.startswith(scene+'-') for scene in ('system-menu','screen-settings','slot-focus','confirm-focus','load-focus','settings-focus')):
                add_evidence(z,'previous/web-clock-and-endings/screens/'+f.name,source=f)
        for f in sorted((previous/'tv-device-results/menu-samples').rglob('*.png')):
            add_evidence(z,'previous/'+str(f.relative_to(previous)),source=f)
        for f in (ENDING_BASELINE,ENDING_BASELINE.with_name('negative-controls.json'),ENDING_BASELINE.with_suffix('.md')):
            add_evidence(z,'ending/'+f.name,source=f)
        for folder in (SHELL_FIXTURE,out/'switch-shells'):
            for f in sorted(folder.iterdir()):
                add_evidence(z,'switch-shells/'+f.name,source=f)
        for f in sorted(study.iterdir()):
            add_evidence(z,'switch-terminal/'+f.name,source=f)
        add_evidence(z,'identity.txt',data=(identity+'\n').encode())
    for name,source in files.items():
        dest=out/name
        if dest.exists() and sha(dest)==sha(source):continue
        if dest.exists():raise ValueError(f'Destination already contains a different {dest}')
        try:os.link(source,dest)
        except OSError:shutil.copyfile(source,dest)
    (out/'SHA256SUMS').write_text(''.join(f'{sha(f)}  {f.name}\n' for f in sorted([out/n for n in files]+[report,archive])))
    if not all(r['passed'] for r in controls):
        raise SystemExit('Menu control regression; see menu-controls.csv')
    if failed:
        raise SystemExit('Reserved menu acceptance failed: '+str([(r['platform'],r['height'],r['region'],r['seconds']) for r in failed]))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('current','previous','output'):parser.add_argument(name,type=Path)
    parser.add_argument('--identity',required=True)
    args=parser.parse_args()
    package(args.current,args.previous,args.output,args.identity)
