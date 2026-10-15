#!/usr/bin/env python3
"""Fresh GUI-role Get compatibility; fixture remains outside the repository."""
import argparse
import json
import pathlib
import struct
import tempfile
import uuid

from check_worker import worker, aux_request, Client, CREATE, DESTROY, STOP, assets

CREATE_GUI, AUX_GET = 10, 8


def get(client, sid, values, texts=()):
    events=client.request(AUX_GET,sid,aux_request(values,texts))
    replies=[payload for kind,owner,payload in events if kind==106 and owner==sid]
    assert len(replies)==1
    data=replies[0]
    index,ni,ns=struct.unpack_from('!3I',data)
    assert index==4 and ni==7
    iv=struct.unpack_from('!'+'I'*ni,data,12)
    assert iv[:6]==(7,ns,values[2]+0x100000,values[3],1,0)
    offset=12+4*ni
    result=[]
    for _ in range(ns):
        units,=struct.unpack_from('!I',data,offset);offset+=4
        result.append(data[offset:offset+2*units].decode('utf-16-be'));offset+=2*units
    assert offset==len(data)
    return iv,result


def finish(client, ids):
    for sid in ids:
        client.request(DESTROY,sid)
    client.request(STOP)
    client.close()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary',type=pathlib.Path,required=True)
    parser.add_argument('--fixture',type=pathlib.Path,required=True)
    args=parser.parse_args()
    fixture=json.loads(args.fixture.read_text())
    keys,sections=fixture['keys_utf8'],fixture['section_utf8']
    assert len(keys)==23 and len(set(keys))==23 and len(sections)==10
    system=keys[2:12]
    assert len(system)==10
    run=uuid.uuid4().hex[:12]
    with worker('dicset-disabled-'+run,worker_binary=args.worker_binary) as path:
        client=Client(path)
        client.request(CREATE_GUI,2,expected_error=3)
        client.request(CREATE,1)
        finish(client,[1])
    with worker('dicset-compat-'+run,allow_kana_save=True,worker_binary=args.worker_binary) as path:
        client=Client(path)
        client.request(CREATE,1)
        client.request(CREATE_GUI,2)
        mode_request=[5,2,0x04200003,17,1]
        mode_texts=['入力・変換','漢字入力モード']
        _,normal_mode=get(client,1,mode_request,mode_texts)
        _,gui_mode=get(client,2,mode_request,mode_texts)
        assert gui_mode==normal_mode, 'GUI role must preserve non-dictionary property Gets'
        _,catalog=get(client,2,[4,0,0xff200007,0x14])
        assert len(catalog)%4==0
        names=set(catalog[::4])
        selected=0
        for index,section in enumerate(sections):
            request=[5,24,0x04200003,5+index,23]
            _,before=get(client,1,request,[section]+keys)
            _,gui=get(client,2,request,[section]+keys)
            _,after=get(client,1,request,[section]+keys)
            assert before==after, 'GUI compatibility must not mutate normal context'
            assert gui[0]==section and gui[1::2]==keys
            raw=dict(zip(before[1::2],before[2::2]))
            patched=dict(zip(gui[1::2],gui[2::2]))
            empty_name=raw[keys[0]] in ('','""')
            assert patched[keys[0]] not in ('','""'), 'GUI must receive a real, nonempty profile set name'
            for key in keys:
                if key==keys[0] and empty_name:
                    continue
                if key=='ユーザー辞書' and raw[key]=='1,':
                    kind,separator,name=patched[key].partition(',')
                    assert kind=='1' and separator and name
                    assert '/' not in name and '\\' not in name and ',' not in name
                    continue
                if key not in system or raw[key]:
                    assert patched[key]==raw[key], 'non-target or nonempty values must be preserved'
            for key in system:
                # Product GUI codec7 uses strtok(","): empty tokens disappear,
                # but whitespace and quotes inside tokens are not normalized.
                fields=[part for part in patched[key].split(',') if part][:7]
                if fields and fields[0].lower()=='on':
                    assert len(fields)>=3
                    name=fields[2].rstrip('/').rsplit('/',1)[-1]
                    assert name in names, 'selected dictionary must belong to real LE catalog'
                    selected+=1
        assert selected>0, 'fresh GUI role must expose real default system dictionaries'
        finish(client,[2,1])
    stores=assets()/'connector-stores'
    stores.mkdir(exist_ok=True)
    store=pathlib.Path(tempfile.mkdtemp(prefix='dicset-unattested-'+run+'-',dir=stores))
    with worker('dicset-unattested-'+run,store=store,allow_kana_save=True,worker_binary=args.worker_binary) as path:
        client=Client(path)
        client.request(CREATE_GUI,2,expected_error=3)
        client.request(CREATE,1)
        finish(client,[1])
    print('PASS GUI-role fresh-profile compatibility, catalog match, normal role isolation, unattested store rejection')


if __name__=='__main__':
    main()
