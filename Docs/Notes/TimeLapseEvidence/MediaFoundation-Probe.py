"""Probe the existing Windows H.264 MFT and the Media Foundation MP4 Sink Writer.

Use 30 fps, progressive video, a 1:1 pixel aspect ratio, H.264 Main profile,
and a 16 Mb/s target rate. The Sink Writer receives two synthetic gray samples.
Temporary MP4s are inspected for dimensions, SPS, and sample count before cleanup.
The direct MFT route negotiates media types and reads the resulting sequence header.
Run with native x64 Windows Python 3.
"""
import argparse
import ctypes as c
from pathlib import Path
from tempfile import TemporaryDirectory
import uuid

# Windows SDK mfobjects.h, mftransform.h, and mfreadwrite.h define the vtable order.
P=c.c_void_p
D=c.c_uint32
Q=c.c_uint64
L=c.c_int32
R=c.byref

def guid(s):
    return (c.c_ubyte*16).from_buffer_copy(uuid.UUID(s).bytes_le)

CLSID=guid('6ca50344-051a-4ded-9779-a43305165e35')
SINK_EX=guid('588d72ab-5bc1-496a-8714-b70617141b25')
TRANSFORM_CLSID=guid('6821c42b-65a4-4e82-99bc-9a88205ecd0c')
THROTTLE=guid('08b845d8-2b74-4afe-9d53-be16d2d5ae4f')
IID=guid('bf94c121-5b05-4e6f-8000-ba598961414d')
MAJOR=guid('48eba18e-f8c9-4687-bf11-0a74c9f96a8f')
SUB=guid('f7e34c9a-42e8-4714-b74b-cb29d72c35e5')
SIZE=guid('1652c33d-d6b2-4012-b834-72030849a37d')
FPS=guid('c459a2e8-3d2c-4e44-b132-fee5156c7bb0')
PAR=guid('c6376a1e-8d0a-4027-be45-6d9a0ad39bb6')
INTERLACE=guid('e2724bb8-e676-4806-b4b2-a8d6efb44ccd')
BITRATE=guid('20332624-fb0d-4d9e-bd0d-cbf6786c102e')
PROFILE=guid('ad76a80b-2d5c-4e0b-b375-64e520137036')
LEVEL=guid('96f66574-11c5-4015-8666-bff516436da7')
SEQ=guid('3c036de7-3ad0-4c9e-9216-ee6d6ac21cb3')
HW=guid('a634a91c-822b-41b9-a494-4de4643612b0')
VIDEO=guid('73646976-0000-0010-8000-00aa00389b71')
H264=guid('34363248-0000-0010-8000-00aa00389b71')
NV12=guid('3231564e-0000-0010-8000-00aa00389b71')
I420=guid('30323449-0000-0010-8000-00aa00389b71')
RGB32=guid('00000016-0000-0010-8000-00aa00389b71')
def fmt(hr): return f'{hr & 0xffffffff:08X}'
def ck(hr):
    if hr<0: raise OSError(fmt(hr))
    return hr
def api(dll,name,*args):
    f=getattr(dll,name)
    f.argtypes=args
    f.restype=L
    return f
def call(obj,index,types,*args):
    table=c.cast(obj,c.POINTER(c.POINTER(P)))[0]
    return c.WINFUNCTYPE(L,P,*types)(table[index])(obj,*args)
def rel(*objects):
    for p in objects:
        if p: call(p,2,())
def media(w,h,fps,sub,level=None,profile=77):
    p=P()
    ck(MFCreateMediaType(R(p)))
    for k,v in [(MAJOR,VIDEO),(SUB,sub)]:
        ck(call(p,24,(P,P),k,v))
    for k,v in [(SIZE,(w<<32)|h),(FPS,(fps<<32)|1),(PAR,(1<<32)|1)]:
        ck(call(p,22,(P,Q),k,v))
    attrs=[(INTERLACE,2)]
    if sub is H264:
        attrs.extend([(BITRATE,16000000),(PROFILE,profile)])
        if level is not None: attrs.append((LEVEL,level))
    for k,v in attrs: ck(call(p,21,(P,D),k,v))
    return p
def direct(w,h,fps,level):
    t=P()
    ck(CoCreateInstance(CLSID,None,1,IID,R(t)))
    out=media(w,h,fps,H264,level,77)
    inp=media(w,h,fps,NV12)
    test=call(t,16,(D,P,D),0,out,1)
    commit=call(t,16,(D,P,D),0,out,0)
    in_hr=call(t,15,(D,P,D),0,inp,0) if commit>=0 else None
    current=P()
    out_hr=call(t,18,(D,P),0,R(current)) if commit>=0 else -1
    seq='-'
    if out_hr>=0:
        buf=c.create_string_buffer(4096)
        length=D()
        hr=call(current,15,(P,P,D,P),SEQ,buf,len(buf),R(length))
        if hr>=0: seq=buf.raw[:length.value].hex()
    print(f'MFT {w:4d}x{h:4d}@{fps:<2d} level={str(level):4s} test={fmt(test)} set={fmt(commit)} in={fmt(in_hr) if in_hr is not None else "-"} seq={seq}',flush=True)
    rel(current,inp,out,t)

def sps_dimensions(nal):
    # H.264 7.3.2.1.1. Main profile uses 4:2:0 chroma with 2x2 crop units
    # for progressive pictures. Strip the start of the SPS before reading.
    if len(nal) < 4 or nal[0] & 0x1F != 7 or nal[1] != 77:
        raise ValueError('Expected a Main-profile SPS')
    rbsp=nal[4:].replace(b'\x00\x00\x03',b'\x00\x00')
    bits=iter(int(bit) for byte in rbsp for bit in f'{byte:08b}')

    def ue():
        zeroes=0
        while not next(bits):
            zeroes+=1
        value=1
        for _ in range(zeroes):
            value=(value<<1)|next(bits)
        return value-1

    ue()  # seq_parameter_set_id
    ue()  # log2_max_frame_num_minus4
    order=ue()
    if order==0:
        ue()  # log2_max_pic_order_cnt_lsb_minus4
    elif order==1:
        next(bits)  # delta_pic_order_always_zero_flag
        ue()        # offset_for_non_ref_pic
        ue()        # offset_for_top_to_bottom_field
        for _ in range(ue()):
            ue()    # offset_for_ref_frame
    ue()            # max_num_ref_frames
    next(bits)      # gaps_in_frame_num_value_allowed_flag
    width=(ue()+1)*16
    height_map_units=ue()+1
    frame_only=next(bits)
    field_factor=2-frame_only
    height=height_map_units*16*field_factor
    if not frame_only:
        next(bits)  # mb_adaptive_frame_field_flag
    next(bits)      # direct_8x8_inference_flag
    if next(bits):  # frame_cropping_flag
        width-=2*(ue()+ue())
        height-=2*field_factor*(ue()+ue())
    return width,height


def inspect_mp4(raw):
    # These are the small, single-track MP4s written by this probe.
    avcc=raw.find(b'avcC')
    avc1=raw.find(b'avc1',avcc-90)
    stsz=raw.find(b'stsz')
    if min(avcc,avc1,stsz)<0:
        return '-', '-', '-', '-', 0
    sps_length=int.from_bytes(raw[avcc+10:avcc+12],'big')
    sps=raw[avcc+12:avcc+12+sps_length]
    sps_w,sps_h=sps_dimensions(sps)
    size=raw[avc1+28:avc1+32].hex()
    count=int.from_bytes(raw[stsz+12:stsz+16],'big')
    return raw[avcc+5:avcc+8].hex(),size,sps[:4].hex(),f'{sps_w}x{sps_h}',count

def write_sample(writer,index,w,h,fps,format,i):
    p=P(); buf=P()
    ck(MFCreateSample(R(p)))
    size=w*h*4 if format is RGB32 else (w*h*3//2)
    ck(MFCreateMemoryBuffer(size,R(buf)))
    at=P()
    ck(call(buf,3,(P,P,P),R(at),None,None))
    c.memset(at,128,size)
    ck(call(buf,4,()))
    ck(call(buf,6,(D,),size))
    ck(call(p,42,(P,),buf))
    ck(call(p,36,(c.c_int64,),10_000_000*i//fps))
    ck(call(p,38,(c.c_int64,),10_000_000//fps))
    hr=call(writer,6,(D,P),index,p)
    rel(buf,p)
    return hr

def modules(writer,index):
    out=[]
    ext=P()
    if call(writer,0,(P,P),SINK_EX,R(ext))<0: return ['unavailable']
    for i in range(8):
        t=P()
        category=(c.c_ubyte*16)()
        if call(ext,14,(D,D,P,P),index,i,category,R(t))<0: break
        a=P()
        key=(c.c_ubyte*16)()
        clsid=''
        if call(t,8,(P,),R(a))>=0:
            if call(a,10,(P,P),TRANSFORM_CLSID,key)>=0:
                clsid=str(uuid.UUID(bytes_le=bytes(key)))
            rel(a)
        # SetOutputType is an IMFTransform implementation address in the codec module.
        addr=c.cast(t,c.POINTER(c.POINTER(P)))[0][16]
        hmod=P()
        path=c.create_unicode_buffer(1024)
        if GetModuleHandleExW(6,addr,R(hmod)):
            GetModuleFileNameW(hmod,path,len(path))
        out.append(Path(path.value).name+(':'+clsid if clsid else ''))
        rel(t)
    rel(ext)
    return out
def sink(dest,w,h,fps,level,hardware,inp_format=NV12,profile=77):
    attrs=P()
    ck(MFCreateAttributes(R(attrs),2))
    ck(call(attrs,21,(P,D),THROTTLE,1))
    if hardware is not None:
        ck(call(attrs,21,(P,D),HW,hardware))
    writer=P()
    ck(MFCreateSinkWriterFromURL(str(dest),None,attrs,R(writer)))
    out=media(w,h,fps,H264,level,profile)
    inp=media(w,h,fps,inp_format)
    index=D()
    add=call(writer,3,(P,P),out,R(index))
    set_=call(writer,4,(D,P,P),index.value,inp,None) if add>=0 else None
    begin=call(writer,5,()) if set_ is not None and set_>=0 else None
    mfts=modules(writer,index.value) if begin==0 else []
    writes=[]
    final=None
    if begin is not None and begin>=0:
        for i in range(2):
            hr=write_sample(writer,index.value,w,h,fps,inp_format,i)
            writes.append(hr)
            if hr<0: break
        final=call(writer,11,())
    rel(inp,out,writer,attrs)
    raw=dest.read_bytes() if dest.exists() else b''
    dest.unlink(missing_ok=True)
    codec,size,sps,visible,count=inspect_mp4(raw)
    result=[fmt(k) if k is not None else '-' for k in (add,set_,begin,final)]
    print(f'Sink {w:4d}x{h:4d}@{fps:<2d} level={str(level):4s} hw={str(hardware):4s} profile={profile} in={"I420" if inp_format is I420 else "NV12"} add/set/begin/final={"/".join(result)} writes={",".join(map(fmt,writes))} mp4={len(raw)} avcC={codec} size={size} sps={sps} sps_size={visible} samples={count} mfts={",".join(mfts)}',flush=True)

k32=c.WinDLL('kernel32')
GetModuleHandleExW=api(k32,'GetModuleHandleExW',D,P,P)
GetModuleFileNameW=api(k32,'GetModuleFileNameW',P,P,D)
ole=c.OleDLL('ole32')
mf=c.WinDLL('mfplat')
rw=c.WinDLL('mfreadwrite')
CoCreateInstance=api(ole,'CoCreateInstance',P,P,D,P,P)
MFCreateMediaType=api(mf,'MFCreateMediaType',P)
MFCreateAttributes=api(mf,'MFCreateAttributes',P,D)
MFCreateSample=api(mf,'MFCreateSample',P)
MFCreateMemoryBuffer=api(mf,'MFCreateMemoryBuffer',D,P)
f=rw.MFCreateSinkWriterFromURL
f.argtypes=(c.c_wchar_p,P,P,P)
f.restype=L
MFCreateSinkWriterFromURL=f
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    modes=parser.add_subparsers(dest='mode',required=True)
    modes.add_parser('direct',help='negotiate the Windows software MFT directly')
    writer=modes.add_parser('sink',help='encode two frames to MP4 with Sink Writer')
    writer.add_argument('hardware',type=int,choices=(0,1))
    writer.add_argument('input_format',choices=('I420','NV12'))
    args=parser.parse_args()

    ck(api(ole,'CoInitializeEx',P,D)(None,0))
    try:
        ck(api(mf,'MFStartup',D,D)(0x20070,0))
        try:
            if args.mode=='direct':
                for width,height in ((1920,1080),(4096,2160),(3072,3072),(3074,3072),(4608,2048),(4608,2064),(7680,4320)):
                    for level in (None,51,52,60,61,62):
                        direct(width,height,30,level)
            else:
                input_format=I420 if args.input_format=='I420' else NV12
                with TemporaryDirectory(prefix='cspmod-mf-probe-') as tmp:
                    dest=Path(tmp)/'probe.mp4'
                    for width,height in ((1920,1080),(3072,3072),(3074,3072),(7680,4320)):
                        for level in (None,52,60,62):
                            sink(dest,width,height,30,level,args.hardware,input_format)
        finally:
            mf.MFShutdown()
    finally:
        ole.CoUninitialize()


if __name__=='__main__':
    main()

