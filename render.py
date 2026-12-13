"""Local movie assembly. Frame ranges are zero-based, end exclusive."""
from fractions import Fraction
from pathlib import Path
import av
from captions import restore
import numpy as np

movie = Path("movies/data/movie/mpeg2/3039C.pss/movie.mkv")

def pcm(file):
    with av.open(str(file)) as source:
        track = source.streams.audio[0].codec_context
        if track.sample_rate != 48000 or track.channels != 2 or track.format.name != "s16":
            raise ValueError("Expected stereo 48 kHz signed 16-bit audio")
        return np.concatenate([f.to_ndarray().reshape(-1, 2) for f in source.decode(audio=0)])

def effects(us, jp):
    # Estimate the brief Japanese impact with one stereo-linked mask.
    # Reject pitched laughter, the common score and sustained room sound.
    a=round(215.55*48000)
    b=a+24000
    win=np.hanning(960)
    def spectrum(x):
        frames=np.lib.stride_tricks.sliding_window_view(x[a:b],960,axis=0)[::240]
        return np.fft.rfft(frames*win)
    spec=spectrum(jp)
    level=np.abs(spec).mean(axis=1)
    floor=np.median(level,axis=0)
    common=abs(spectrum(us)).mean(axis=1)
    broad=np.median(np.lib.stride_tricks.sliding_window_view(
        np.pad(level,((0,0),(5,5)),mode='edge'),11,axis=1),axis=-1)
    weight=np.clip(1-(floor+0.38*common)/(level+1),0,1)
    weight*=np.clip(1.35*broad/(level+1),0,1)
    weight[:,3:52]*=0.025
    weight[:,:3]=np.clip(1-1.3*floor[:3]/(level[:,:3]+1),0,1)
    sound=np.zeros((b-a,2))
    for n,chunk in enumerate(np.fft.irfft(spec*weight[:,None,:])):
        sound[n*240:n*240+960]+=chunk.T*win[:,None]/1.5
    sound*=np.interp(np.arange(b-a)/48000,[0,.194,.218,.268,.355],[0,0,1,1,0])[:,None]
    dry=us[a:b].astype(float)
    headroom=32760-np.abs(dry)
    active=abs(sound)>1
    gain=min(1.,np.min(np.maximum(headroom[active],0)/abs(sound[active])))
    us[a:b]=np.rint(dry+sound*gain)
    # Replace only the changed clicks, leaving the US music between them.
    for t0,t1 in [(225.045,225.31),(225.47,225.57),(225.65,225.845),
                  (226.01,226.14),(226.31,226.47)]:
        a,b=round(t0*48000),round(t1*48000)
        fade=np.ones((b-a,1))
        fade[:960,0]=np.sin(np.linspace(0,np.pi/2,960))**2
        fade[-960:,0]=fade[:960,0][::-1]
        us[a:b]=np.rint(us[a:b]*(1-fade)+jp[a:b]*fade)

def assemble(root, original_audio=False):
    usfile, jpfile, dest = [root/d/movie for d in ("us","jp","mod")]
    dest.parent.mkdir(parents=True,exist_ok=True)
    audio = pcm(usfile)
    if not original_audio:
        effects(audio, pcm(jpfile))
    with av.open(str(usfile)) as us, av.open(str(jpfile)) as jp, av.open(str(dest),"w") as out:
        v = us.streams.video[0]
        rate = v.average_rate
        vo = out.add_stream("mpeg2video",rate=rate)
        enc = vo.codec_context
        enc.width,enc.height = 512,448
        enc.pix_fmt = "yuv420p"
        enc.bit_rate = 9500000
        enc.max_b_frames = 0
        enc.sample_aspect_ratio = v.sample_aspect_ratio or Fraction(7,6)
        ao = out.add_stream("flac",rate=48000)
        ao.codec_context.layout = "stereo"
        frames = jp.decode(video=0)
        pos = 0
        for i,f in enumerate(us.decode(video=0)):
            if i < 9259:
                g = next(frames)
                if f.pts != g.pts:
                    raise ValueError("Movie timing mismatch")
                if (3233 <= i < 3421 or 3667 <= i < 4146 or 4388 <= i < 5338
                    or 7700 <= i < 7944 or 8949 <= i < 9259):
                    f = restore(f,g)
                elif 2657 <= i < 2805 or 3421 <= i < 3667 or 5338 <= i < 5677 or 5698 <= i < 6800:
                    f = g
            f.pts, f.time_base, f.pict_type = i, 1/rate, 0
            out.mux(vo.encode(f))
            while pos<len(audio) and (pos*rate <= i*48000 or i==9771):
                block = audio[pos:pos+4608].reshape(1,-1)
                af = av.AudioFrame.from_ndarray(block,format="s16",layout="stereo")
                af.sample_rate,af.time_base,af.pts = 48000,Fraction(1,48000),pos
                out.mux(ao.encode(af))
                pos += af.samples
        out.mux(vo.encode())
        out.mux(ao.encode())
    if not np.array_equal(audio,pcm(dest)):
        raise ValueError("Audio verification failed")
    with av.open(str(dest)) as check:
        if sum(1 for _ in check.decode(video=0)) != 9772:
            raise ValueError("Frame count mismatch")
    print("Verified 9,772 video frames and full lossless audio track.")



