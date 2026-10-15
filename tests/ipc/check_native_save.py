#!/usr/bin/env python3
"""Native bulk Save on an isolated fresh GUI-role worker, never user data."""
import argparse
import os
import pathlib
import tempfile
import uuid

from check_worker import worker,aux_request,Client,CREATE,DESTROY,STOP,assets
from check_kana_save import response
from check_dicset_compat import get

NATIVE_SAVE,CREATE_GUI=11,10
SECTION,MODE='入力・変換','漢字入力モード'


def close(client,ids):
    for sid in ids:client.request(DESTROY,sid)
    client.request(STOP)
    client.close()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary',type=pathlib.Path,required=True)
    parser.add_argument('--two-stage-finish',action='store_true',help='regress property Save followed by Style Finish and Main Finish')
    args=parser.parse_args()
    label=uuid.uuid4().hex[:12]
    save=aux_request([5,5,0x04200004,30,2],
                     [SECTION,MODE,'カナ漢','connector-native-fixture','arbitrary-value'])
    finish=aux_request([4,0,0x0420000a,0])
    with worker('native-disabled-'+label,allow_kana_save=True,worker_binary=args.worker_binary) as path:
        client=Client(path)
        client.request(CREATE_GUI,2)
        client.request(NATIVE_SAVE,2,save,expected_error=3)
        close(client,[2])
    with worker('native-bulk-'+label,allow_native_save=True,worker_binary=args.worker_binary) as path:
        client=Client(path)
        client.request(CREATE,1)
        client.request(CREATE_GUI,2)
        client.request(NATIVE_SAVE,1,save,expected_error=3)
        bad=aux_request([5,5,0x04200004,30,0xffffffff],
                        [SECTION,MODE,'カナ漢','connector-native-fixture','arbitrary-value'])
        client.request(NATIVE_SAVE,2,bad,expected_error=1)
        response(client.request(NATIVE_SAVE,2,save),2,0x04200004,30)
        if args.two_stage_finish:
            style_finish=aux_request([4,1,0x0420000b,0],['connector-native-fixture'])
            response(client.request(NATIVE_SAVE,2,style_finish),2,0x0420000b,0)
        response(client.request(NATIVE_SAVE,2,finish),2,0x0420000a,0)
        _,texts=get(client,2,[5,3,0x04200003,1,2],[SECTION,MODE,'connector-native-fixture'])
        assert texts==[SECTION,MODE,'カナ漢','connector-native-fixture','arbitrary-value']
        close(client,[2,1])
    stores=assets()/'connector-stores'
    if stores.is_dir() and os.access(stores,os.W_OK):
        with tempfile.TemporaryDirectory(prefix='native-unattested-'+label+'-',dir=stores) as scratch:
            with worker('native-unattested-'+label,store=pathlib.Path(scratch),allow_native_save=True,
                        worker_binary=args.worker_binary) as path:
                client=Client(path)
                client.request(CREATE,1)
                client.request(CREATE_GUI,2,expected_error=3)
                client.request(NATIVE_SAVE,1,save,expected_error=3)
                close(client,[1])
    else:
        print('SKIP unattested bind-store case: external connector-stores is absent/read-only; no scratch data written')
    print('PASS native bulk Save/Finish, arbitrary non-mode value preserved, explicit opt-in/GUI role/fresh store gates')


if __name__=='__main__':main()
