"""Describe the pinned player that goes with each set of notices."""
import hashlib, json
from pathlib import Path

PINS=json.loads(Path(__file__).with_name('player-lock.json').read_text(encoding='utf8'))
if set(PINS)!={'20261204','20261210'}:
    raise ValueError('Unexpected player list')

def identify(digest):
    matches=[]
    for date,pin in PINS.items():
        if pin['dll']==digest:
            matches.append((date,pin))
        if pin.get('x86',{}).get('dll')==digest:
            # The i686 build shares notice files, but cannot claim the x64 build record.
            matches.append((date,dict(pin['x86'],notices=pin['notices'],files=pin['files'])))
    if len(matches)!=1:
        raise ValueError('Player checksum changed')
    return matches[0]

def scope(path,pin):
    parts=path.split('/')
    return len(parts)<2 or parts[0]!='licenses' or parts[1] not in ('player','player-1204') or parts[1]==pin['notices']

def verify(date,pin,get,names):
    prefix='licenses/'+pin['notices']+'/'
    if any(not scope(k,pin) for k in names):
        raise ValueError('Mixed player notices')
    if {k for k in names if k.startswith(prefix)}!={prefix+k for k in pin['files']}:
        raise ValueError('Incomplete or unexpected player notices')
    for name,want in pin['files'].items():
        if hashlib.sha256(get(prefix+name)).hexdigest()!=want:
            raise ValueError('Player notice mismatch: '+name)
    mark=get('licenses/PLAYER.txt').decode('ascii').splitlines()
    expected={pin.get('source','unconfirmed')}
    if 'reconstruction' in pin:
        expected.add(pin['reconstruction'])
    if len(mark)!=4 or mark[:3]!=[date,pin['dll'],pin['notices']] or mark[3] not in expected:
        raise ValueError('Player source and staged player mismatch')

