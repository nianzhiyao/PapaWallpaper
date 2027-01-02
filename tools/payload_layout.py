"""Strict two-architecture package framing. Structural validation is not a trust decision."""
import struct
import subprocess
from typing import NamedTuple

class Image(NamedTuple):
    stub_end:int
    data_end:int
    has_certificate:bool

def _require(ok,message):
    if not ok:
        raise ValueError(message)

def _read(f,offset,size):
    f.seek(offset)
    data=f.read(size)
    _require(len(data)==size,'Truncated installer')
    return data

def _unpack(f,offset,fmt):
    fmt='<'+fmt
    return struct.unpack(fmt,_read(f,offset,struct.calcsize(fmt)))

def read_image(f):
    length=f.seek(0,2)
    mz,pe=_unpack(f,0,'2s58xI')
    _require(mz==b'MZ' and 64<=pe<=0x7fffffff,'Bad DOS header')
    signature,machine,count,optional=_unpack(f,pe,'4sHH12xH')
    _require(signature==b'PE\0\0' and 0<count<=96,'Bad PE header')
    start=pe+24
    magic,headers=_unpack(f,start,'H58xI')
    _require((machine,magic,optional) in [(0x14c,0x10b,224),(0x8664,0x20b,240)],'Wrong PE architecture')
    fields=start+optional-16*8
    dirs,table,size=_unpack(f,fields-4,'I32xII')
    sections=start+optional
    _require(5<=dirs<=16 and sections+40*count<=headers<=length,'Bad PE directories')
    end=headers
    for i in range(count):
        raw,pos=_unpack(f,sections+i*40+16,'II')
        if raw:
            _require(headers<=pos and pos+raw<=length,'Invalid PE section')
            end=max(end,pos+raw)
    if not table and not size:
        return Image(end,length,False)
    _require(end<=table and size and not table%8 and not size%8 and table+size==length,
             'Bad certificate directory')
    pos=table
    while pos<length:
        n,revision,kind=_unpack(f,pos,'IHH')
        aligned=(n+7)&~7
        _require(n>8 and revision==0x200 and kind==2 and pos+aligned<=length,
                 'Bad WIN_CERTIFICATE')
        _require(not any(_read(f,pos+n,aligned-n)),'Bad certificate padding')
        pos+=aligned
    return Image(end,table,True)

def read_footer(f,image):
    _require(image.data_end>=54 and image.stub_end,'Missing payload')
    for pad in range(8 if image.has_certificate else 1):
        pos=image.data_end-32-pad
        offset,size,magic=_unpack(f,pos,'QQ16s')
        if (magic==b'CCWALL_ZIP_V1\0\0\0' and offset==image.stub_end and
                size>=22 and offset+size==pos and not any(_read(f,pos+32,pad))):
            return offset,size
    raise ValueError('Bad payload footer')

def verify_signed_file(path):
    # The SDK tool verifies all embedded signatures under Authenticode policy.
    try:
        subprocess.run(['signtool.exe','verify','/pa','/all',str(path.resolve())],check=True)
    except (OSError,subprocess.CalledProcessError) as exc:
        raise ValueError('Signed installer needs successful Windows SDK signtool verification') from exc

def validate_zip(f):
    """The packer produces single-disk ZIP32, with no trailing records or data descriptors."""
    length=f.seek(0,2)
    _require(length>=22,'Missing ZIP directory')
    tag,disk,cd_disk,n,count,cd_size,cd_pos,comment=_unpack(f,length-22,'4s4HIIH')
    _require(tag==b'PK\5\6' and disk==cd_disk==comment==0 and n==count>0 and
             cd_pos+cd_size==length-22 and cd_size>=46*count,'Bad ZIP directory')
    pos=cd_pos
    expected=0
    for _ in range(count):
        header=_read(f,pos,46)
        flags=struct.unpack_from('<H',header,8)[0]
        compressed=struct.unpack_from('<I',header,20)[0]
        name_len,extra,comment=struct.unpack_from('<HHH',header,28)
        local=struct.unpack_from('<I',header,42)[0]
        _require(header[:4]==b'PK\1\2' and name_len and not flags&~0x800 and local==expected and
                 struct.unpack_from('<H',header,10)[0] in (0,8),
                 'Bad ZIP entry')
        name=_read(f,pos+46,name_len)
        pos+=46+name_len+extra+comment
        lh=_read(f,local,30)
        local_name,local_extra=struct.unpack_from('<HH',lh,26)
        expected=local+30+local_name+local_extra+compressed
        _require(lh[:4]==b'PK\3\4' and lh[6:10]==header[8:12] and lh[14:26]==header[16:28] and
                 local_name==name_len and _read(f,local+30,name_len)==name and expected<=cd_pos,
                 'ZIP local header mismatch')
    _require(pos==length-22 and expected==cd_pos,'Unexpected ZIP data')
    f.seek(0)
