"""Local movie assembly. Frame ranges are zero-based, end exclusive."""
from fractions import Fraction
from pathlib import Path
import av
from captions import Dialogue
import numpy as np

movie = Path("movies/data/movie/mpeg2/3039C.pss/movie.mkv")

def pcm(file):
    with av.open(str(file)) as source:
        track = source.streams.audio[0].codec_context
        if track.sample_rate != 48000 or track.channels != 2 or track.format.name != "s16":
            raise ValueError("Expected stereo 48 kHz signed 16-bit audio")
        return np.concatenate([f.to_ndarray().reshape(-1, 2) for f in source.decode(audio=0)])

def effects(us, jp):
    # Keep English dialogue and laughter. Estimate the short percussion
    # component from the Japanese mix, suppressing sustained vocal harmonics.
    start = int(215.70 * 48000)
    stop = start + 14400
    x = jp[start:stop].mean(1)
    window = np.hanning(960)
    frames = np.lib.stride_tricks.sliding_window_view(x, 960)[::240]
    spec = np.fft.rfft(frames * window)
    mag = abs(spec)
    baseline = np.median(mag, axis=0)
    local = np.median(np.lib.stride_tricks.sliding_window_view(
        np.pad(mag, ((0,0),(4,4)), mode="edge"), 9, axis=1),axis=-1)
    mask = local**2 / (local**2 + mag**2 + baseline**2 + 1)
    mask[:,3:60] *= .07
    mask[:,:3] = np.maximum(0, 1 - baseline[:3] / (mag[:,:3]+1))
    sound = np.zeros(len(x))
    for n, segment in enumerate(np.fft.irfft(spec*mask)):
        sound[n*240:n*240+960] += segment * window / 1.5
    sound *= np.interp(np.arange(len(x))/48000,[0,.04,.06,.14,.24],[0,0,1,1,0])
    mix = us[start:stop].astype(float)
    headroom = np.minimum(32767-mix.max(1),32768+mix.min(1))
    us[start:stop] = np.rint(mix+np.clip(sound,-headroom,headroom)[:,None])
    # Original non-dialogue clicks before the next English line.
    a,b = 225*48000, int(226.85*48000)
    fade = np.minimum(1,np.hanning(2*(b-a))[::2]*60)[:,None]
    us[a:b] = np.rint(us[a:b]*(1-fade)+jp[a:b]*fade)

def captioned(us, jp):
    # Preserve the US caption area in the synchronized close-up.
    graph = av.filter.Graph()
    main = graph.add_buffer(template=us)
    alt = graph.add_buffer(template=jp)
    crop = graph.add("null")
    weight = "clip(min(min(X-96,416-X),min(Y-338,404-Y))/10,0,1)"
    chroma = weight.replace("X","(2*X)").replace("Y","(2*Y)")
    overlay = graph.add("blend", ":".join(f"c{k}_expr='B+(A-B)*{w}'" for k,w in enumerate((weight,chroma,chroma))))
    sink = graph.add("buffersink")
    main.link_to(overlay)
    alt.link_to(crop)
    crop.link_to(overlay,0,1)
    overlay.link_to(sink)
    graph.configure()
    main.push(us)
    alt.push(jp)
    return sink.pull()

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
                if i == 3233:
                    dialogue = Dialogue(f,g)
                if (3233 <= i < 3421 or 3667 <= i < 4146 or 4388 <= i < 5246
                    or 7700 <= i < 7944 or 9043 <= i < 9259):
                    f = dialogue.frame(f,g)
                elif 5246 <= i < 5318:
                    f = captioned(f,g)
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



