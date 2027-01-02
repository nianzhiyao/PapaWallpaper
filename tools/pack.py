"""Package an isolated Windows x86 or x64 build. Never package a working installation."""
from pathlib import Path
import base64, gzip, hashlib, json, struct, sys, zipfile, re
sys.dont_write_bytecode=True
import player
import payload_layout

def verify_originals(root,files):
    import csv
    with (root/'notices/asset-inventory.csv').open(encoding='utf-8-sig',newline='') as inventory:
        images=[a for a in csv.DictReader(inventory) if a['类别']=='内置原创壁纸']
    expected={a['工程内位置'].replace('ui/public/','web/',1) for a in images}
    staged={name for name in files if name.startswith('web/wallpapers/') and name.endswith('.png')}
    if not expected or len(images)!=len(expected) or staged!=expected:
        raise ValueError('Original wallpaper files do not match the inventory')
    for art in images:
        path=art['工程内位置'].replace('ui/public/','web/',1)
        if hashlib.sha256(files[path].read_bytes()).hexdigest()!=art['SHA-256']:
            raise ValueError('Altered bundled wallpaper: '+art['名称'])

def pe_target(data):
    if data[:2]!=b'MZ': raise ValueError('Missing Windows executable header')
    offset=struct.unpack_from('<I',data,60)[0]
    if data[offset:offset+4]!=b'PE\0\0': raise ValueError('Invalid Windows executable')
    machine=struct.unpack_from('<H',data,offset+4)[0]
    if machine not in (0x14c,0x8664): raise ValueError('Unsupported Windows target')
    return 'x86' if machine==0x14c else 'x64'

def file_target(path):
    with path.open("rb") as f:
        return pe_target(f.read(4096))

def main():
    root=Path(__file__).resolve().parent.parent
    build=root/'out/build'
    official=sys.argv[1]=='official'
    cache=(build/'CMakeCache.txt').read_text(encoding='utf8')
    if 'PAPA_OFFICIAL_BUILD:BOOL='+('ON' if official else 'OFF')+'\n' not in cache:
        raise ValueError('Build identity does not match')
    version=(root/'ccwall/VERSION').read_text(encoding='utf8').strip()
    if not re.fullmatch(r'\d+\.\d+\.\d+',version):raise ValueError('VERSION')
    exe,stem=('爬爬壁纸.exe','PapaWallpaper-Setup-') if official else ('云窗桌面.exe','LocalCanvas-Setup-')
    if len(sys.argv)!=2:raise ValueError('Specify a single build identity')
    date,pin=player.identify(hashlib.sha256((build/'libmpv-2.dll').read_bytes()).hexdigest())
    targets={file_target(build/f) for f in ('ccwall.exe','papa_setup.exe','libmpv-2.dll','WebView2Loader.dll')}
    if len(targets)!=1: raise ValueError('Mixed x86 and x64 executables')
    suffix='-x86' if targets=={'x86'} else ''
    scenes=('aurora-clock','canvas-fx')
    loader=(root/'tools/scene_loader.html').read_text(encoding='utf8')
    files={exe:build/'ccwall.exe'}
    for file in ('app.ico','libmpv-2.dll','WebView2Loader.dll'):files[file]=build/file
    for area in ('web','scenes','licenses'):
        for file in sorted((build/area).rglob('*')):
            if not file.is_file():continue
            rel=file.relative_to(build).as_posix()
            # CMake copies into an existing stage. A rebuilt Vite bundle may
            # leave obsolete hashed assets there. Ship only the current UI.
            if area=='web':
                current=root/'ui/dist'/file.relative_to(build/area)
                if not current.is_file():
                    continue
                if current.read_bytes()!=file.read_bytes():
                    raise ValueError('UI stage out of date: '+rel)
            if not file.resolve().is_relative_to(build.resolve()) or file.suffix.lower() in ('.exe','.dll','.log','.tmp','.pdb','.map','.db','.bak'):
                raise ValueError('Unexpected staged file '+rel)
            if area=='scenes' and (file.parent.name not in scenes or file.name not in ('scene.json','index.html','thumb.jpg','thumb.svg')):
                raise ValueError('Unknown scene asset '+rel)
            if player.scope(rel,pin):files[rel]=file
    player.verify(date,pin,lambda key:files[key].read_bytes(),files)
    dist=root/'ui/dist'
    if {f.relative_to(dist).as_posix() for f in dist.rglob('*') if f.is_file()} != {f[4:] for f in files if f.startswith('web/')}:
        raise ValueError('Incomplete staged interface')
    if 'web/index.html' not in files:raise ValueError('Missing user interface')
    verify_originals(root,files)
    for name in scenes:
        for x in ('scene.json','index.html'):
            if 'scenes/'+name+'/'+x not in files:raise ValueError(name+' '+x)
    portable='PAPA_PORTABLE:BOOL=ON' in cache.splitlines()
    prefix=''
    dest=root/'out'/'payload.zip'
    if portable:
        label=('PapaWallpaper' if official else 'LocalCanvas')+'-'+version+suffix
        prefix=label+'/'
        dest=root/'out'/(label+'-portable.zip')
    with zipfile.ZipFile(dest,'w',zipfile.ZIP_DEFLATED,allowZip64=False,compresslevel=6) as z:
        for name,file in files.items():
            data=file.read_bytes()
            if name.startswith('scenes/') and name.endswith('/index.html'):
                encoded=base64.b64encode(gzip.compress(data,compresslevel=6,mtime=0)).decode('ascii')
                data=loader.replace('PAYLOAD',encoded).encode()
            z.writestr(prefix+name,data)
        if portable:
            notes=f"""{exe[:-4]} {version} 免安装版

1. 请先从托盘退出已运行的版本。把整个文件夹解压到准备长期保留的位置，另选新目录，不覆盖安装版。
2. 双击「{exe}」。首次正常打开后，桌面会自动生成「{exe[:-4]}（免安装版）」快捷方式。请保留解压目录，不要单独移动程序。
3. 已有同名快捷方式会保留。手动删除后不会自动补建。需要恢复时，右键主程序，选择「显示更多选项」→「发送到」→「桌面快捷方式」。
4. 免安装版与安装版共用当前 Windows 用户的设置、收藏和壁纸库。如果启用了开机自启，停用前请先关掉，再从托盘退出并移除免安装目录和对应的桌面快捷方式。
5. 如果 Windows 明确提示智能应用控制或应用程序控制策略阻止运行，请保留系统防护并停止运行。
"""
            z.writestr(prefix+'使用前请看.txt',notes.replace('\n','\r\n').encode('utf-8-sig'))
    if portable:
        print('Portable ZIP',dest.name,dest.stat().st_size,hashlib.sha256(dest.read_bytes()).hexdigest())
        return
    if 'PAPA_STORE:BOOL=ON' in cache.splitlines():
        print('Microsoft Store payload',dest.name,dest.stat().st_size)
        return
    with (build/'papa_setup.exe').open('rb') as f:
        image=payload_layout.read_image(f)
        if image.has_certificate or image.stub_end!=image.data_end:
            raise ValueError('Use a clean setup stub. Sign the final installer after packaging.')
        f.seek(0)
        stub=f.read()
    result=root/'out'/(stem+version+suffix+'.exe')
    with result.open('wb') as f:
        f.write(stub)
        with dest.open('rb') as blob:
            for data in iter(lambda:blob.read(1024*1024),b''): f.write(data)
        f.write(struct.pack('<QQ16s',len(stub),dest.stat().st_size,b'CCWALL_ZIP_V1'))
    print('Installer',result.name,result.stat().st_size,hashlib.sha256(result.read_bytes()).hexdigest())
if __name__=='__main__':main()

