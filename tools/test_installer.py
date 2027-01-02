"""Run after build.ps1 in the matching VS developer shell. Isolated, no installation."""
from pathlib import Path
import io,os,struct,subprocess,sys,tempfile,zipfile
sys.dont_write_bytecode=True
import payload_layout as layout

root=Path(__file__).resolve().parent.parent
build=root/'out/build'
arch=os.environ.get('VSCMD_ARG_TGT_ARCH')
if arch not in ('x86','x64') or not __debug__:
    raise RuntimeError('Use matching VS developer shell and run without -O')

def rejected(fn,*args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError('Invalid input accepted')

def compile_probe(tmp):
    objects=list((build/'CMakeFiles/papa_setup.dir').rglob('*.c.obj'))
    if len(objects)!=6:raise RuntimeError('Build the installer with Ninja first')
    exe=tmp/'parser-tests.exe'
    deps=root/'out/deps'
    flags=['/std:c++20','/utf-8','/MT','/EHsc','/O1','/Gy','/permissive-','/DNOMINMAX','/DUNICODE',
           '/D_UNICODE','/DWIN32_LEAN_AND_MEAN','/D_CRT_SECURE_NO_WARNINGS']
    if 'PAPA_OFFICIAL_BUILD:BOOL=ON' in (build/'CMakeCache.txt').read_text(encoding='utf8'):
        flags.append('/DPAPA_OFFICIAL_BUILD=1')
    libs='gdiplus dwmapi shell32 ole32 oleaut32 uuid user32 gdi32 comctl32 shlwapi advapi32'.split()
    subprocess.run(['cl.exe','/nologo',*flags,'/I'+str(root/'ccwall/src'),'/I'+str(deps/'zlib'),
                    '/I'+str(deps/'webview2'),str(root/'tools/test_installer.cpp'),*map(str,objects),
                    '/Fe'+str(exe),'/link','/OPT:REF','/SUBSYSTEM:CONSOLE',*(x+'.lib' for x in libs)],
                   check=True,cwd=tmp)
    return exe

def tests(tmp):
    probe=compile_probe(tmp)
    copy=tmp/'copy.bin'
    def run(mode,path,ok=True):
        p=subprocess.run([probe,mode,path,copy],cwd=tmp,capture_output=True)
        assert p.returncode in ((0,) if ok else (1,2)),(mode,path,p.returncode,p.stderr)
        return p.stdout
    run('padding','-')
    for pad in range(8):
        end=128
        raw=bytes(96-pad)+struct.pack('<QQ16s',32,64-pad,b'CCWALL_ZIP_V1')+bytes(pad)
        image=layout.Image(32,end,True)
        assert layout.read_footer(io.BytesIO(raw),image)==(32,64-pad)
        if pad:
            rejected(layout.read_footer,io.BytesIO(raw[:-1]+b'x'),image)
            rejected(layout.read_footer,io.BytesIO(raw),layout.Image(32,end,False))
    loader=build/'WebView2Loader.dll'
    run('loader',loader)
    raw=loader.read_bytes()
    assert copy.read_bytes()==raw
    image=layout.read_image(io.BytesIO(raw))
    assert image.has_certificate and image.data_end==image.stub_end
    for damaged in [raw[:63],raw[:-1],raw+b'x',raw[:image.data_end],
                    raw[:image.data_end]+bytes(8)+raw[image.data_end+8:]]:
        rejected(layout.read_image,io.BytesIO(damaged))
    print(arch,'zero padding 0..7, signed SDK loader bounds and byte-for-byte copy passed')
    stub=(build/'papa_setup.exe').read_bytes()
    for path in (Path(p).resolve() for p in sys.argv[1:]):
        with path.open('rb') as f:
            image=layout.read_image(f)
            start,size=layout.read_footer(f,image)
            if image.has_certificate:layout.verify_signed_file(path)
            f.seek(start)
            blob=io.BytesIO(f.read(size))
            layout.validate_zip(blob)
            with zipfile.ZipFile(blob) as z:
                count,total=len(z.infolist()),sum(entry.file_size for entry in z.infolist())
        assert run('package',path).split()==[str(count).encode(),str(total).encode()]
        assert copy.read_bytes()==(path.read_bytes() if image.has_certificate else stub)
        print(arch,path.name,'native extraction, CRC32, uninstaller copy:',count,'files,',total,'bytes')
    tiny=io.BytesIO()
    with zipfile.ZipFile(tiny,'w',zipfile.ZIP_DEFLATED) as z:
        z.writestr('example.txt',b'example data')
        z.writestr('empty.txt',b'')
    body=tiny.getvalue()
    footer=struct.pack('<QQ16s',len(stub),len(body),b'CCWALL_ZIP_V1')
    sample=tmp/'unsigned-envelope.bin'
    sample.write_bytes(stub+body+footer)
    assert run('package',sample).split()==[b'2',b'12']
    assert copy.read_bytes()==stub
    bad_footers=[footer[:-1],footer+b'\0',footer[:-1]+b'x',footer+b'x',footer+b'\0'*8,
                 struct.pack('<QQ',len(stub)+1,len(body)-1)+footer[16:],
                 struct.pack('<QQ',len(stub),2**64-1)+footer[16:]]
    for data in bad_footers:
        sample.write_bytes(stub+body+data)
        run('package',sample,False)
        with sample.open('rb') as f:
            rejected(layout.read_footer,f,layout.read_image(f))
    for idx in [0,14,30,body.index(b'PK\1\2'),len(body)-12,len(body)-2]:
        bad=bytearray(body)
        bad[idx]^=1
        rejected(layout.validate_zip,io.BytesIO(bad))
        sample.write_bytes(stub+bad+footer)
        run('package',sample,False)
    bad=bytearray(body)
    bad[42]^=1
    sample.write_bytes(stub+bad+footer)
    run('package',sample,False)
    print(arch,'unsigned envelope, 7 footer errors, 6 structural ZIP errors and damaged compression passed')

if __name__=='__main__':
    with tempfile.TemporaryDirectory(dir=root/'out') as tmp:
        tests(Path(tmp))
