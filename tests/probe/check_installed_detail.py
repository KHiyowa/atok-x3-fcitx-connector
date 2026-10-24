#!/usr/bin/env python3
"""Real LE -> installed Fcitx -> Qt detail viewer, private Docker Xvfb only."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import struct
import sys
import time
import uuid

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/probe'))
import run_installed_gtk2 as r
sys.path.insert(0,str(ROOT/'tools'))
import ipc_client


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('addon','worker','viewer','bridge','external','output-dir'):
        p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--image',default='atok-installed-detail:resolute')
    p.add_argument('--automatic',action='store_true',help='Require End-free initial display and delayed replacement')
    p.add_argument('--require-example-markers',action='store_true',help='Require candidate-scoped example availability before any ensure')
    args=p.parse_args()
    out=args.output_dir.resolve();out.mkdir(parents=True,mode=0o700,exist_ok=False);out.chmod(0o700)
    private=out/'private';private.mkdir(mode=0o700)
    probe=private/'probe';probe.mkdir(mode=0o700)
    work=out/'work';work.mkdir(mode=0o700)
    stage=work/'stage';install=work/'install-root';install.mkdir(mode=0o755)
    paths=r.parse_install_paths(args.addon.parent/'atokx3-install-paths.txt')
    lib=paths['LIBDIR'];data=paths['FCITX_DATA_DIR'];addon_dir=paths['FCITX_ADDON_DIR']
    mounts=r.controller_mounts([(str(ROOT),True),(str(args.external.resolve()),True),
        (str(args.addon.resolve().parent),True),(str(args.worker.resolve().parent),True),
        (str(args.viewer.resolve().parent),True),(str(args.bridge.resolve()),True),(str(out),False)])
    # Keep the installer's approved /tmp/opencode gate intact while storing
    # large evidence outside the full host /tmp tmpfs.
    alias=Path('/tmp/opencode/detail-controller-'+uuid.uuid4().hex[:10])
    mounts.append((str(work),str(alias),False))
    controller_stage=alias/'stage';controller_install=alias/'install-root'
    controller=lambda cmd:r.run_in_controller('atok-x3-test:bookworm',mounts,cmd)
    stage_cmd=['python3',str(ROOT/'tools/package/stage_runtime.py'),str(args.external.resolve()),str(controller_stage),
        '--addon',str(args.addon.resolve()),'--worker',str(args.worker.resolve()),
        '--detail-viewer',str(args.viewer.resolve()),'--lib-dir',lib,'--data-dir',paths['DATADIR'],
        '--fcitx-addon-dir',addon_dir,'--fcitx-data-dir',data,'--with-gtk2',
        '--propertyaux-bridge',str(args.bridge.resolve())]
    (out/'stage.log').write_text(controller(stage_cmd))
    (out/'install.log').write_text(controller(['python3',str(ROOT/'tools/package/install_system.py'),
        '--root',str(controller_install),'--stage',str(controller_stage),'--apply']))
    home=install/'home/probe';home.mkdir(parents=True,mode=0o700)
    config=home/'.config/fcitx5/conf';config.mkdir(parents=True,mode=0o700)
    (config/'atokx3.conf').write_text('ShowExampleWindow=True\n')
    store=home/'.local/share/atokx3/le-store';assert not store.exists()
    # Test-only observer enrichment: preserve every payload for independent
    # snapshot/detail diagnosis without changing any relayed byte or production file.
    proxy_source=(ROOT/'tools/probe/native_worker_proxy.py').read_text()
    marker="'request': request, 'session': session}"
    assert proxy_source.count(marker)==1
    (probe/'native_worker_proxy.py').write_text(proxy_source.replace(marker,
        "'request': request, 'session': session, 'payload_hex': payload.hex()}"))
    shutil.copy2(ROOT/'tools/probe/native_xim_entry.c',probe/'native_xim_entry.c')
    (probe/'native-worker-proxy').write_text(r.proxy_wrapper_script(lib+'/atokx3/atok-worker'))
    (probe/'native-worker-proxy').chmod(0o755)
    (probe/'profile').write_text('[Groups/0]\nName=Detail test\nDefault Layout=us\nDefaultIM=atokx3\n'
        '[Groups/0/Items/0]\nName=keyboard-us\nLayout=\n[Groups/0/Items/1]\nName=atokx3\nLayout=\n'
        '[GroupOrder]\n0=Detail test\n')
    (private/'bootstrap.sh').write_text(r.bootstrap_script())
    (private/'passwd').write_text('root:x:0:0:root:/root:/bin/sh\nprobe:x:1000:1000:probe:/home/probe:/bin/sh\n')
    name='atok-detail-accept-'+uuid.uuid4().hex[:10]
    command=['docker','run','--rm','--init','--pull=never','--name',name,'--network=none','--read-only',
        '--user=1000:1000','--cap-drop=ALL','--security-opt=no-new-privileges','--pids-limit=128','--memory=1g',
        '--tmpfs=/tmp:rw,exec,nosuid,nodev,size=256m,uid=1000,gid=1000',
        '--tmpfs=/run:rw,exec,nosuid,nodev,size=64m,uid=1000,gid=1000,mode=700','--env=LANG=C.UTF-8',
        '--env=ATOK_FCITX_TRACE_DETAIL=1']
    for relative,target in [(addon_dir+'/atokx3.so',addon_dir+'/atokx3.so'),
        (data+'/addon/atokx3.conf',data+'/addon/atokx3.conf'),
        (data+'/inputmethod/atokx3.conf',data+'/inputmethod/atokx3.conf'),(lib+'/atokx3',lib+'/atokx3'),
        ('/usr/lib/iiim/le/atokx3','/usr/lib/iiim/le/atokx3'),('/opt/atokx3','/opt/atokx3'),
        ('/etc/opt/atokx3','/etc/opt/atokx3'),(paths['DATADIR']+'/atokx3',paths['DATADIR']+'/atokx3')]:
        command+=['--mount',f'type=bind,source={install/relative.lstrip("/")},target={target},readonly']
    for source,target,ro in [(home,'/home/probe',False),(out,'/evidence',False),(probe,'/probe',True),
        (private/'passwd','/etc/passwd',True),(private/'bootstrap.sh','/bootstrap/run.sh',True)]:
        command+=['--mount',f'type=bind,source={source},target={target}'+(',readonly' if ro else '')]
    command+=['--entrypoint=/bin/sh',args.image,'/bootstrap/run.sh']
    (out/'command.json').write_text(json.dumps(command,indent=2))
    result={'pass':False,'host_home_used':False,'host_display_used':False,'fresh_store':True}
    process=subprocess.Popen(command,stdout=(out/'container.log').open('wb'),stderr=subprocess.STDOUT)
    try:
        r.wait_for(lambda:(private/'dbus.address').exists(),30,'private desktop',process=process)
        inspected=json.loads(subprocess.check_output(['docker','inspect',name],text=True))[0]
        (out/'inspect.json').write_text(json.dumps(inspected,indent=2))
        assert inspected['HostConfig']['NetworkMode']=='none' and inspected['HostConfig']['ReadonlyRootfs']
        assert inspected['Config']['User']=='1000:1000'
        assert all(not m['RW'] for m in inspected['Mounts'] if m['Destination'] in
            ('/opt/atokx3','/etc/opt/atokx3','/usr/lib/iiim/le/atokx3',lib+'/atokx3'))
        env=r.desktop_env(private)
        def call(*cmd,check=True):return r.docker_exec(name,list(cmd),env=env,check=check)
        def windows(pattern):return call('xdotool','search','--onlyvisible','--name',pattern,check=False).stdout.split()
        def entry_text():
            try:return json.loads((private/'entry.json').read_text())['text']
            except (OSError,ValueError,KeyError):return None
        r.wait_for(lambda:'Loaded addon atokx3' in r.read_text(out/'fcitx.log'),30,'installed addon',process=process)
        call('sh','-c','export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig; '
            'gcc -m32 /probe/native_xim_entry.c $(pkg-config --cflags --libs gtk+-2.0) -o /run/atok/entry')
        call('sh','-c','GTK_IM_MODULE=xim XMODIFIERS=@im=fcitx /run/atok/entry /evidence/private/entry.json '
            '>/evidence/entry.log 2>&1 &')
        r.wait_for(lambda:windows('^ATOK native entry$'),20,'XIM entry')
        entry=windows('^ATOK native entry$')[0]
        call('xdotool','windowactivate','--sync',entry)
        call('sh','-c','fcitx5-remote -o; fcitx5-remote -s atokx3')
        r.wait_for(lambda:r.normal_session_ready(r._frames(private)),25,'real native worker')
        focus=call('xdotool','getwindowfocus').stdout.strip()
        call('xdotool','type','--clearmodifiers','--delay','80','taishou')
        call('xdotool','key','space','space')
        selected_at=time.monotonic()
        if args.automatic:
            time.sleep(1.15)
            assert not windows('ATOK.*用例'),'automatic initial window displayed before native selection delay'
        else:
            r.wait_for(lambda:any(f['type']==107 and struct.unpack_from('!3I',bytes.fromhex(f['payload_hex']))==(1,0,0)
                for f in r._frames(private)),10,'initial empty detail')
            assert not windows('ATOK.*用例'),'initial empty detail must not open a window'
            call('xdotool','key','End')
        r.wait_for(lambda:windows('ATOK.*用例'),15,'real Qt detail window')
        if args.automatic:
            assert time.monotonic()-selected_at>=1.4,'automatic first display was early'
            assert not any(f['direction']=='client_to_worker' and f['type']==3 and
                           struct.unpack_from('!I',bytes.fromhex(f['payload_hex']))[0]==0x23
                           for f in r._frames(private)), 'automatic display injected an End key'
        detail=windows('ATOK.*用例')[0]
        assert call('xdotool','getwindowfocus').stdout.strip()==focus,'show stole input focus'
        frames=r._frames(private)
        assert any(f['type']==107 for f in frames)
        assert not any(f['type']==102 for f in frames),'display committed preedit'
        call('sh','-c',f'xwd -silent -id {detail} | xwdtopnm 2>/dev/null | pnmtopng > /evidence/detail-window.png')
        call('sh','-c','xwd -silent -screen -root | xwdtopnm 2>/dev/null | pnmtopng > /evidence/detail-screen.png')
        call('xdotool','mousemove','--window',detail,'200','150','click','4')
        assert call('xdotool','getwindowfocus').stdout.strip()==focus,'scroll stole input focus'
        assert entry_text()=='','description leaked into entry'
        def latest_detail():
            replies=[f for f in r._frames(private) if f['direction']=='worker_to_client' and f['type']==107]
            return struct.unpack_from('!3I',bytes.fromhex(replies[-1]['payload_hex'])) if replies else None
        def snapshot():
            replies=[f for f in r._frames(private) if f['direction']=='worker_to_client' and f['type']==101]
            return ipc_client.snapshot(bytes.fromhex(replies[-1]['payload_hex'])) if replies else None
        if args.require_example_markers:
            initial_frames=r._frames(private)
            before_ensure=[]
            for f in initial_frames:
                if f['direction']=='client_to_worker' and f['type']==18: break
                if f['direction']=='worker_to_client' and f['type']==101:
                    state=ipc_client.snapshot(bytes.fromhex(f['payload_hex']))
                    if state['visible'] and state['candidates'][:3]==['対象','対照','大正']:
                        before_ensure.append(state)
            assert before_ensure,'candidate metadata was not published before ensure'
            flags=before_ensure[-1]['detail_flags']
            assert flags[0]&1 and flags[1]&1 and not flags[2]&1,'example markers mismatch known candidates'
        def stable_window(label):
            # Observe real visibility over time, not just the first map event.
            end=time.monotonic()+0.7
            while time.monotonic()<end:
                assert detail in windows('ATOK.*用例'),label
                assert call('xdotool','getwindowfocus').stdout.strip()==focus,label+' focus'
                time.sleep(0.03)
        def capture(label):
            call('sh','-c',f'xwd -silent -id {detail} | xwdtopnm 2>/dev/null | pnmtopng > /evidence/{label}.png')
            return (out/(label+'.png')).read_bytes()
        def detail_is_separate():
            replies=[f for f in r._frames(private)
                     if f['direction']=='worker_to_client' and f['type']==107]
            payload=bytes.fromhex(replies[-1]['payload_hex'])
            assert struct.unpack_from('!3I',payload)[1]==1,'positive detail control required'
            offset=12
            for _ in range(3):
                body,offset=ipc_client.text(payload,offset)
            assert body and offset==len(payload)
            assert all(body not in comment for comment in snapshot()['comments']),\
                'homonym explanation duplicated into Fcitx candidate annotations'
        stable_window('End display must persist after key release')
        initial_body=capture('detail-before-auto-replacement') if args.automatic else None
        call('xdotool','key','Up')
        if args.automatic:
            deadline=time.monotonic()+0.5
            updated=False
            while time.monotonic()<deadline:
                if initial_body!=capture('detail-during-auto-delay'):
                    updated=True
                    break
                time.sleep(0.025)
            assert updated,'visible detail replacement did not update promptly'
        r.wait_for(lambda:latest_detail()==(1,1,1),10,'positive-control 対象 detail')
        stable_window('candidate with detail keeps window open')
        detail_is_separate()
        target=capture('detail-target')
        assert target!=(out/'detail-window.png').read_bytes(),'対象 did not replace 対照 body'
        call('xdotool','key','Down')
        r.wait_for(lambda:latest_detail()==(1,1,2),10,'return to 対照')
        stable_window('return to previous detailed candidate')
        retained=capture('detail-before-empty')
        call('xdotool','key','Down')
        r.wait_for(lambda:snapshot() and snapshot()['ordinal']==3 and latest_detail()==(1,0,0),10,'no-detail 大正')
        stable_window('candidate without detail must retain previous window')
        assert retained==capture('detail-after-empty'),'no-detail candidate changed retained body'
        call('xdotool','key','Down')
        r.wait_for(lambda:latest_detail()==(1,1,4),10,'new detail 対称')
        stable_window('new valid detail updates in same window')
        detail_is_separate()
        assert retained!=capture('detail-replacement'),'new valid detail did not replace retained body'
        # A real LE page round-trip must not permanently disable homonyms.
        # Return to a known detailed candidate, rather than assuming that the
        # next page contains any candidate with an explanation.
        # Match the reported operation: repeated Space, not the separate
        # PageDown/Lookup path. Wait for each authoritative selection change.
        for _ in range(10):
            before=snapshot()
            assert before and before['visible'],'candidate list closed before Space pagination'
            if before['page_start']>0: break
            call('xdotool','key','space')
            r.wait_for(lambda:snapshot() and
                       (snapshot()['ordinal'],snapshot()['page_start'])!=
                       (before['ordinal'],before['page_start']),10,'Space advances candidate')
            stable_window('Space navigation retains the displayed explanation')
        r.wait_for(lambda:snapshot() and snapshot()['page_start']>0,10,'Space reaches next candidate page')
        stable_window('pagination retains the last displayed explanation')
        call('xdotool','key','Page_Up')
        r.wait_for(lambda:snapshot() and snapshot()['page_start']==0,10,'previous candidate page')
        for _ in range(9):
            state=snapshot()
            if state and state['ordinal']==1: break
            call('xdotool','key','Up')
            time.sleep(0.1)
        r.wait_for(lambda:snapshot() and snapshot()['ordinal']==1 and latest_detail()==(1,1,1),
                   10,'known detailed candidate recovers after pagination')
        stable_window('pagination does not freeze the retained explanation')
        assert target==capture('detail-after-pagination'),'pagination left an obsolete retained body'
        # End toggles the LE's homonym panel without ending the candidate
        # lifetime. Require fresh replies for both presses, not an older kind1.
        for _ in range(2):
            before_requests=[f['request'] for f in r._frames(private)
                             if f['direction']=='worker_to_client' and f['type']==107]
            call('xdotool','key','End')
            r.wait_for(lambda:len([f for f in r._frames(private)
                                  if f['direction']=='worker_to_client' and f['type']==107])>
                       len(before_requests),10,'fresh detail after End toggle')
            stable_window('End toggle retains the passive viewer while candidates remain open')
        r.wait_for(lambda:latest_detail()==(1,1,1),10,'End off/on restores known explanation after pagination')
        assert target==capture('detail-after-end-toggle'),'End toggle changed or lost the restored explanation'
        detail_is_separate()
        call('xdotool','key','Return')
        r.wait_for(lambda:not windows('ATOK.*用例'),10,'detail hidden on commit')
        r.wait_for(lambda:bool(entry_text()),10,'real entry commit')
        frames=r._frames(private);commits=[f['text'] for f in frames if f['type']==102]
        assert not any(f['direction']=='client_to_worker' and f['type']==11 for f in frames),'unexpected settings save'
        assert len(commits)==1 and commits[0]==entry_text()
        detail_requests={f['request'] for f in frames if f['direction']=='client_to_worker' and f['type']==17}
        assert not any(f['request'] in detail_requests and f['type'] in (102,103) for f in frames)
        call('xdotool','type','--clearmodifiers','--delay','80','taishou')
        call('xdotool','key',*(['space','space'] if args.automatic else ['space','space','End']))
        r.wait_for(lambda:windows('ATOK.*用例'),10,'second detail display')
        call('xdotool','key','Escape')
        r.wait_for(lambda:not windows('ATOK.*用例'),10,'detail hidden on cancel')
        assert len([f for f in r._frames(private) if f['type']==102])==1
        call('xdotool','type','--clearmodifiers','--delay','80','taishou')
        call('xdotool','key',*(['space','space'] if args.automatic else ['space','space','End']))
        r.wait_for(lambda:windows('ATOK.*用例'),10,'detail before focus loss')
        call('xdotool','windowfocus','0')
        r.wait_for(lambda:not windows('ATOK.*用例'),10,'detail hidden on real X focus loss')
        result.update({'gui_pass':True,'commit':commits[0],'focus_preserved_on_show_and_scroll':True,
            'lifetime_retention_and_replacement':True,'positive_control':'対象','empty_candidate':'大正',
            'focus_loss_hides':True,'automatic_end_free':args.automatic,
            'example_markers_verified':args.require_example_markers,
            'detail_requests':len(detail_requests),'entry_frontend':'GTK2 XIM','display_backend':'X11 Xvfb/openbox',
            'native_wayland_verified':False})
    except BaseException as error:
        result['error']=repr(error)
        try:
            r.docker_exec(name,['sh','-c','xwd -silent -screen -root | xwdtopnm 2>/dev/null | pnmtopng > /evidence/failure-screen.png'],
                env=r.desktop_env(private),check=False)
        except Exception:pass
        raise
    finally:
        (private/'stop').touch()
        try:process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            subprocess.run(['docker','stop','--time=2',name],check=False,capture_output=True)
            process.wait(timeout=15)
        (out/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
    before={str(f.relative_to(store)):f.read_bytes() for f in store.rglob('*') if f.is_file()}
    assert before,'real native worker did not leave a populated private store'
    (out/'uninstall.log').write_text(controller(['python3',str(ROOT/'tools/package/install_system.py'),
        '--root',str(controller_install),'--uninstall','--apply']))
    assert before=={str(f.relative_to(store)):f.read_bytes() for f in store.rglob('*') if f.is_file()}
    assert not (install/lib.lstrip('/')/'atokx3/atok-detail-viewer').exists()
    result.update({'pass':True,'uninstall_preserves_store':True})
    (out/'result.json').write_text(json.dumps(result,ensure_ascii=False,indent=2))
    print('PASS installed detail window: actual LE, Fcitx, Qt, focus, commit/cancel, uninstall preserves store',out)


if __name__=='__main__':main()
