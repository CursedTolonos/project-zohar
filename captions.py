"""Remove burned-in Japanese glyphs and composite timed US lettering."""
import cv2 as cv
import av
import numpy as np

def restore(us,jp):
    # Work in native YUV. Limit reconstruction to the two Japanese text rows.
    base = jp.to_ndarray(format="yuv420p")
    y = base[328:432]
    src = us.to_ndarray(format="yuv420p")[328:432]
    high = cv.morphologyEx(y,cv.MORPH_TOPHAT,cv.getStructuringElement(cv.MORPH_ELLIPSE,(7,7)))
    spots = ((high>49)&(y>103)).astype(np.uint8)
    mask = np.zeros_like(y)
    for a,b in [(24,53),(57,88)]:
        row=spots[a:b]
        # Single highlights such as a candle are not subtitles.
        if row.sum()<60 or row[:,170:342].sum()<30:continue
        region=cv.dilate(row,np.ones((5,11),np.uint8))
        count,labels,stats,_=cv.connectedComponentsWithStats(region)
        for label in range(1,count):
            x,t,w,h,area=stats[label]
            if w>=14 and h>=10 and area>115:
                mask[a:b][labels==label]=row[labels==label]
    mask=cv.dilate(mask,cv.getStructuringElement(cv.MORPH_ELLIPSE,(7,7)))
    if mask.any():
        y[:]=cv.inpaint(y,mask,3,cv.INPAINT_NS)
    # Each US subtitle has white lettering with a dark outline. Retain the
    # antialiasing and leave the picture between words visible.
    ink=np.zeros_like(y)
    for a,b in [(19,39),(45,67)]:
        row=src[a:b]
        core=(row>178).astype(np.uint8)
        if core.sum()<60 or core[:,130:382].sum()<15:continue
        ink[a:b]=np.where(cv.dilate(core,np.ones((3,3),np.uint8)),row,0)
    alpha=np.clip((ink.astype('f')-48)/186,0,1)
    outline=cv.GaussianBlur(cv.dilate(alpha,cv.getStructuringElement(cv.MORPH_ELLIPSE,(5,5))),(5,5),.85)
    y[:]=np.rint((16+(y.astype('f')-16)*(1-.86*outline))*(1-alpha)+235*alpha)
    for plane in base[448:].reshape(2,224,256):
        c=plane[164:216]
        cm=cv.resize(mask,(256,52),interpolation=cv.INTER_AREA)
        if cm.any():c[:]=cv.inpaint(c,cm,2,cv.INPAINT_NS)
        opacity=cv.resize(np.maximum(alpha,outline*.8),(256,52),interpolation=cv.INTER_AREA)
        c[:]=np.rint(c*(1-opacity)+128*opacity)
    return av.VideoFrame.from_ndarray(base,format="yuv420p")
