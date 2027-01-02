"""Review the clean source and optionally one installer, without executing it."""
from pathlib import Path, PurePosixPath
import base64, gzip, hashlib, io, json, re, struct, sys, zipfile
sys.dont_write_bytecode=True
import player
import payload_layout


root=Path(__file__).resolve().parent.parent
client=root/'ccwall'
def require(v,msg):
    if not v:raise ValueError(msg)
def digest(b):return hashlib.sha256(b).hexdigest()
def review(name,data):
    if name=='libmpv-2.dll':
        player.identify(digest(data))
        # This exact upstream binary contains two NUL-terminated parser labels.
        label=b'-----BEGIN OPENSSH PRIVATE KEY-----\0'
        require(data.count(label)==2,'Unexpected player format markers')
        data=data.replace(label,b'')
    if name=='setup':
        # The Windows installer includes the shared all-users directory constant.
        data=data.replace('C:\\Users\\Public\\\0'.encode('utf-16le'),b'')
    for forbidden in (b':\\Users\\',b':/Users/',b':\\Codex\\',b':/Codex/',b'-----BEGIN '+b'PRIVATE KEY-----',b'-----BEGIN '+b'OPENSSH PRIVATE KEY-----',b'hao'+b'wallpaper.com',b'sing-'+b'box.exe'):
        for marker in (forbidden,forbidden.decode().encode('utf-16le')):
            require(marker not in data,'Review local/private reference in '+name)
    require(not re.search(rb'\b(?:AKID[A-Za-z0-9]{30,44}|gh[pousr]_[A-Za-z0-9]{35,})\b',data),'Review possible credential in '+name)

def check_materials():
    import csv
    def table(name):
        with (root/'notices'/name).open(encoding='utf-8-sig',newline='') as f:
            return list(csv.DictReader(f))
    inventory=table('asset-inventory.csv')
    # Keep the offline gallery, actual files and artwork credits in sync.
    gallery=(client/'src/app.cpp').read_text(encoding='utf8').split('std::vector<Original> all{',1)[1].split('};',1)[0]
    listed=[('ui/public/wallpapers/'+key+'.png',title)
            for key,title in re.findall(r'\{\s*"([^"]+)",\s*"([^"]+)"',gallery)]
    credits=[(r['工程内位置'],r['名称']) for r in inventory if r['类别']=='内置原创壁纸']
    originals={p.relative_to(root).as_posix() for p in (root/'ui/public/wallpapers').glob('*.png')}
    require(listed and listed==credits and {p for p,_ in listed}==originals,'Review original wallpaper list, images and credits')
    modal=(root/'ui/src/components/SourcesModal.vue').read_text(encoding='utf8')
    require(re.findall(r'(\d+) 张内置原画',modal)==[str(len(listed))],'Review original wallpaper count')
    embedded={}
    src=(client/'installer/installer_assets.hpp').read_text(encoding='utf8')
    for part in src.split('inline const std::string& ')[1:]:
        key=part.split('(',1)[0]
        embedded['ccwall/installer/installer_assets.hpp#'+key]=base64.b64decode(''.join(re.findall(r'std::string\("([a-zA-Z0-9+/=]+)"\)',part)),validate=True)
    known=set()
    for row in inventory:
        name=row['工程内位置']
        require(name not in known,'Repeated material '+name)
        known.add(name)
        if '#' in name:data=embedded.pop(name)
        else:
            path=(root/name).resolve()
            require(path.is_relative_to(root),'Bad material path')
            data=path.read_bytes()
        require(digest(data)==row['SHA-256'] and len(data)==int(row['字节']),'Review material '+name)
    require(not embedded,'New embedded asset not in notices')
    for scene in (client/'scenes').glob('*/index.html'):
        require(scene.relative_to(root).as_posix() in known,'Missing scene credit')
    pkgs=json.loads((root/'ui/package-lock.json').read_text(encoding='utf8'))['packages']
    deps=table('npm-inventory.csv')
    require({'node_modules/'+r['包'] for r in deps}==set(pkgs)-{''},'Review npm dependency list')
    for item in deps:
        pkg=pkgs['node_modules/'+item['包']]
        require([pkg[k] for k in ('version','resolved','integrity')]==[item[k] for k in ('版本','npm 地址','完整性校验值')],item['包'])
        if item['x64 实装']=='已装':
            for link in item['本次声明'].split(' + '):
                require((root/'notices'/link).is_file(),'Missing notice '+link)
        else:require(pkg.get('optional'),'Expected optional dependency')
    print('Material entries:',len(known),'Dependency records:',len(deps))

def inspect_source():
    check_materials()
    n=0
    for f in root.rglob('*'):
        name=f.relative_to(root)
        if name.parts[0] in ('.git','out') or name.parts[:2] in (('ui','dist'),('ui','node_modules')):continue
        if not f.is_file() or '__pycache__' in name.parts:continue
        require(not f.is_symlink() and f.resolve().is_relative_to(root),'Unexpected link')
        require(f.suffix.lower() not in ('.mp3','.glb','.wav','.zip','.7z'),'Unexpected media or nested archive '+str(name))
        if name.parts[:2]==('ccwall','scenes'):
            require(len(name.parts)==4 and name.parts[2] in ('aurora-clock','canvas-fx'),'Unexpected scene file '+str(name))
        require(name.parts[0]!='resources' and name.parts[:2]!=('ccwall','tools'),'Unexpected asset '+str(name))
        require(f.suffix.lower() not in ('.dll','.exe','.pdb','.log','.db','.pem','.pfx','.key','.bak') and not f.name.startswith('.env'),'Private file type '+str(name))
        if f.resolve()!=Path(__file__).resolve():review(str(name),f.read_bytes())
        n+=1
    names=list((client/'scenes').glob('*/scene.json'))
    require({f.parent.name for f in names}=={'aurora-clock','canvas-fx'},'Unexpected sample scenes')
    for file in names:
        data=json.loads(file.read_text(encoding='utf-8-sig'))
        require(data['id']==file.parent.name and all((file.parent/data.get(k,'thumb.svg' if k=='thumb' else '')).is_file() for k in ('entry','thumb')),str(file))
    for d in ('huaya','huaya-cards'):
        require(len(list((root/'ui/src/assets'/d).glob('*.png')))==11,d)
    icon=(client/'installer/community_icon.hpp').read_text(encoding='utf8')
    raw=base64.b64decode(''.join(re.findall(r'"([A-Za-z0-9+/=]+)"',icon)),validate=True)
    require(raw==(root/'ui/src/assets/community.png').read_bytes(),'Community identity mismatch')
    for date,pin in player.PINS.items():
        for name,want in pin['files'].items():
            require(digest((root/'notices'/pin['notices']/name).read_bytes())==want,'Wrong player notice '+name)
    print('Source files checked:',n,'Scenes:',len(names))
def inspect_installer(path):
    with path.open('rb') as f:
        image=payload_layout.read_image(f)
        offset,length=payload_layout.read_footer(f,image)
        if image.has_certificate:
            payload_layout.verify_signed_file(path)
        f.seek(0)
        review('setup',f.read(offset))
        stream=io.BytesIO(f.read(length))
        payload_layout.validate_zip(stream)
    with zipfile.ZipFile(stream) as z:
        names=z.namelist()
        require(len(names)==len(set(n.casefold() for n in names)),'Repeated path')
        require(bool('爬爬壁纸.exe' in names)^bool('云窗桌面.exe' in names),'Build identity')
        require({'libmpv-2.dll','WebView2Loader.dll','app.ico','web/index.html','licenses/GPL-3.0.txt','licenses/ASSETS.md','licenses/THIRD-PARTY.md'}<=set(names),'Required payload missing')
        require(len([x for x in names if x.endswith('.exe')])==1,'Unexpected application')
        require(not z.testzip(),'ZIP integrity error')
        artworks={p.name:digest(p.read_bytes()) for p in (root/'ui/public/wallpapers').glob('*.png')}
        require({k.removeprefix('web/wallpapers/'):digest(z.read(k)) for k in names if k.startswith('web/wallpapers/')}==artworks,'Installed wallpaper set differs from source')
        date,pin=player.identify(digest(z.read('libmpv-2.dll')))
        if 'licenses/PLAYER.txt' in names:
            player.verify(date,pin,z.read,names)
        else:
            require(date=='20261210' and 'licenses/READINGS.txt' not in names and not any(x.startswith('licenses/player-1204/') for x in names),'Missing current player identity')
            print('Earlier build without PLAYER.txt. Do not infer release readiness.')
        require(not set(names).intersection({'licenses/READINGS.txt','licenses/VOICE-LOCAL.txt'}),'Unexpected recording bundle')
        for key in names:
            rel=PurePosixPath(key)
            require(not rel.is_absolute() and '..' not in rel.parts and ':' not in key and '\\' not in key,'Bad archive path')
            data=z.read(key)
            review(key,data)
            if key.startswith('scenes/'):
                original=(client/key).read_bytes()
                if key.endswith('/index.html'):
                    data=gzip.decompress(base64.b64decode(data.split(b"const payload='",1)[1].split(b"'",1)[0],validate=True))
                    review(key,data)
                require(data==original,'Changed scene '+key)
        for f in (client/'scenes').glob('*/*'):
            if f.is_file():require(f.relative_to(client).as_posix() in names,'Missing scene asset')
    print(path.name,'files',len(names),'player',date,digest(path.read_bytes()))
if __name__=='__main__':
    inspect_source()
    for name in sys.argv[1:]:inspect_installer(Path(name))



